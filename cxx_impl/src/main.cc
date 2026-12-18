// ISC License
//
// Copyright (c) 2025-2026 Stephen Seo
//
// Permission to use, copy, modify, and/or distribute this software for any
// purpose with or without fee is hereby granted, provided that the above
// copyright notice and this permission notice appear in all copies.
//
// THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES WITH
// REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF MERCHANTABILITY
// AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY SPECIAL, DIRECT,
// INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES WHATSOEVER RESULTING FROM
// LOSS OF USE, DATA OR PROFITS, WHETHER IN AN ACTION OF CONTRACT, NEGLIGENCE OR
// OTHER TORTIOUS ACTION, ARISING OUT OF OR IN CONNECTION WITH THE USE OR
// PERFORMANCE OF THIS SOFTWARE.

// Standard library includes
#include <bitset>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <iostream>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <thread>
#include <tuple>
#include <unordered_map>

// Unix includes
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <signal.h>
#include <sys/socket.h>
#include <unistd.h>

// Third party includes
#include <blake3.h>
#ifndef COM_SEODISPARATE_DISABLE_LIBCURL
#include <curl/curl.h>
#endif

// Local includes.
#include "args.h"
#include "constants.h"
#ifndef COM_SEODISPARATE_DISABLE_SQLITE
#include "db.h"
#endif
#ifndef COM_SEODISPARATE_DISABLE_MSQL
#include "db_msql.h"
#endif
#include "helpers.h"
#include "http.h"
#include "i_work.h"
#include "poor_mans_print.h"
#include "raylib_test.h"
#include "shutdown_handler.h"
#include "thread_limit.h"
#include "thread_pool.h"

volatile int interrupt_received = 0;
volatile int usr1_received = 0;

void receive_signal(int sig) {
  if (sig == SIGHUP || sig == SIGINT || sig == SIGTERM) {
    PMA_Println("Interupt received...");
    interrupt_received = 1;
  } else if (sig == SIGUSR1) {
    PMA_Println("USR1 received...");
    usr1_received = 1;
  }
}

void ignore_sigpipe(__attribute__((unused)) int sig) {}

struct AddrPortInfo {
  std::optional<std::string> remaining_buffer;
  std::string host_addr;
  std::string client_addr;
  std::string immediate_client_addr;
  // 0 - is ipv4
  std::bitset<16> flags;
  uint16_t remote_port;
  uint16_t local_port;
  uint16_t ticks;
};

struct ThreadData {
  AddrPortInfo addr_port_info;
  const PMA_ARGS::Args *args;
#ifndef COM_SEODISPARATE_DISABLE_MSQL
  const std::optional<PMA_MSQL::Conf> *msql_conf_opt;
#endif
  std::shared_mutex *cached_allowed_mutex;
  std::unordered_map<std::string,
                     std::chrono::time_point<std::chrono::steady_clock> >
      *cached_allowed;
  ShutdownHandler *shutdown_handler;
  int conn_fd;
  int dest_conn_fd;

  // These three functions assume that cached_allowed and cached_allowed_mutex
  // are not NULL.
  void add_cached_allowed(std::string ip_port);
  bool is_cached_allowed(std::string ip_port);
  void clear_cached_allowed();
};

void ThreadData::add_cached_allowed(std::string ip_port) {
  std::unique_lock lock(*this->cached_allowed_mutex);
  if (auto iter = cached_allowed->find(ip_port);
      iter != cached_allowed->end()) {
    iter->second =
        std::chrono::steady_clock::now() + args->cached_allow_entry_expire_time;
  } else {
    this->cached_allowed->insert(
        std::make_pair(ip_port, std::chrono::steady_clock::now() +
                                    args->cached_allow_entry_expire_time));
  }
}

bool ThreadData::is_cached_allowed(std::string ip_port) {
  std::shared_lock lock(*this->cached_allowed_mutex);
  if (auto iter = this->cached_allowed->find(ip_port);
      iter != this->cached_allowed->end()) {
    if (std::chrono::steady_clock::now() < iter->second) {
      return true;
    }
  }

  return false;
}

AddrPortInfo conv_addr_port(const PMA_ARGS::AddrPort &addr_port, bool is_ipv4) {
  AddrPortInfo info = {std::nullopt,           std::get<0>(addr_port),
                       std::string{},          std::string{},
                       std::bitset<16>{},      0,
                       std::get<1>(addr_port), 0};

  info.flags.set(0, is_ipv4);

  return info;
}

std::vector<uint8_t> internal_blake3_hash_fn(void *data, size_t size) {
  std::vector<uint8_t> hash;

  blake3_hasher hasher;
  std::memset(&hasher, 0, sizeof(blake3_hasher));
  blake3_hasher_init(&hasher);

  blake3_hasher_update(&hasher, data, size);

  hash.resize(BLAKE3_OUT_LEN);

  blake3_hasher_finalize(&hasher, hash.data(), BLAKE3_OUT_LEN);

  return hash;
}

#ifndef COM_SEODISPARATE_DISABLE_LIBCURL
size_t pma_curl_data_callback(char *buf, size_t size, size_t nmemb, void *ud) {
  ThreadData *data = reinterpret_cast<ThreadData *>(ud);

  if (data->shutdown_handler->is_shutdown()) {
    return CURL_WRITEFUNC_ERROR;
  }

  size_t bytes = size * nmemb;

  std::array<char, 32> count_buf;
  int ret = std::snprintf(count_buf.data(), count_buf.size(), "%zx\r\n", bytes);
  if (ret < 0) {
    PMA_EPrintln("ERROR: Failed to set up count_buf during CURL write fn!");
    return 0;
  }
  size_t offset = 0;
CURL_DATA_CALLBACK_WRITE_FUNCTION_COUNT:
  ssize_t write_ret = write(data->conn_fd, count_buf.data() + offset,
                            static_cast<size_t>(ret) - offset);
  if (write_ret < 0) {
    if (errno == EAGAIN || errno == EWOULDBLOCK) {
      // Non-blocking IO, destination unable to write to temporarily
      std::this_thread::sleep_for(SLEEP_MILLISECONDS_CHRONO);
      goto CURL_DATA_CALLBACK_WRITE_FUNCTION_COUNT;
    } else {
      if (errno != EPIPE) {
        PMA_EPrintln(
            "ERROR: Failed to write chunked-encoding count during CURL write "
            "fn (errno {})!",
            errno);
      }
      return 0;
    }
  } else if (write_ret == 0) {
    PMA_EPrintln(
        "ERROR: Failed to write chunked-encoding count during CURL write fn "
        "(EOF)!");
    return 0;
  } else if (static_cast<size_t>(write_ret) !=
             static_cast<size_t>(ret) - offset) {
    offset += static_cast<size_t>(write_ret);
    goto CURL_DATA_CALLBACK_WRITE_FUNCTION_COUNT;
  }

  offset = 0;
CURL_DATA_CALLBACK_WRITE_FUNCTION_DATA:
  write_ret = write(data->conn_fd, buf + offset, bytes - offset);
  if (write_ret < 0) {
    if (errno == EAGAIN || errno == EWOULDBLOCK) {
      // Non-blocking IO, destination unable to write to temporarily
      std::this_thread::sleep_for(SLEEP_MILLISECONDS_CHRONO);
      goto CURL_DATA_CALLBACK_WRITE_FUNCTION_DATA;
    } else {
      if (errno != EPIPE) {
        PMA_EPrintln(
            "ERROR: Failed to write chunked-encoding data during CURL write fn "
            "(errno {})!",
            errno);
      }
      return 0;
    }
  } else if (write_ret == 0) {
    PMA_EPrintln(
        "ERROR: Failed to write chunked-encoding data during CURL write fn "
        "(EOF)!");
    return 0;
  } else if (static_cast<size_t>(write_ret) !=
             static_cast<size_t>(bytes) - offset) {
    offset += static_cast<size_t>(write_ret);
    goto CURL_DATA_CALLBACK_WRITE_FUNCTION_DATA;
  }

  offset = 0;
CURL_DATA_CALLBACK_WRITE_FUNCTION_DATA_END:
  write_ret =
      write(data->conn_fd, reinterpret_cast<const char *>("\r\n") + offset,
            2 - offset);
  if (write_ret < 0) {
    if (errno == EAGAIN || errno == EWOULDBLOCK) {
      // Non-blocking IO, destination unable to write to temporarily
      std::this_thread::sleep_for(SLEEP_MILLISECONDS_CHRONO);
      goto CURL_DATA_CALLBACK_WRITE_FUNCTION_DATA_END;
    } else {
      PMA_EPrintln(
          "ERROR: Failed to write chunked-encoding data during CURL write fn "
          "(errno {})!",
          errno);
      return 0;
    }
  } else if (write_ret == 0) {
    PMA_EPrintln(
        "ERROR: Failed to write chunked-encoding data during CURL write fn "
        "(EOF)!");
    return 0;
  } else if (static_cast<size_t>(write_ret) != 2 - offset) {
    offset += static_cast<size_t>(write_ret);
    goto CURL_DATA_CALLBACK_WRITE_FUNCTION_DATA_END;
  }

  return size * nmemb;
}
#endif

#ifndef COM_SEODISPARATE_DISABLE_LIBCURL
size_t pma_curl_header_callback(char *buf, size_t size, size_t nitems,
                                void *ud) {
  ThreadData *data = reinterpret_cast<ThreadData *>(ud);

  if (buf[0] == '\r' && buf[1] == '\n') {
    // End of headers.
    const std::string header("transfer-encoding: chunked\r\n\r\n");

    size_t offset = 0;
  CURL_HEADER_CALLBACK_WRITE_TRANSFER_ENCODING:
    ssize_t write_ret =
        write(data->conn_fd, header.data() + offset, header.size() - offset);
    if (write_ret < 0) {
      if (errno == EAGAIN || errno == EWOULDBLOCK) {
        // Non-blocking IO, client did not accept write data.
        std::this_thread::sleep_for(SLEEP_MILLISECONDS_CHRONO);
        goto CURL_HEADER_CALLBACK_WRITE_TRANSFER_ENCODING;
      } else {
        PMA_EPrintln("ERROR: Failed to write last header to client (errno {})!",
                     errno);
        return 0;
      }
    } else if (write_ret == 0) {
      PMA_EPrintln("ERROR: Failed to write last header to client (EOF)!");
      return 0;
    } else if (static_cast<size_t>(write_ret) != header.size() - offset) {
      offset += static_cast<size_t>(write_ret);
      goto CURL_HEADER_CALLBACK_WRITE_TRANSFER_ENCODING;
    }

    return size * nitems;
  }

  size_t bytes = size * nitems;

  std::string buf_str(buf, size * nitems);
  buf_str =
      PMA_HELPER::ascii_str_to_lower(PMA_HELPER::trim_whitespace(buf_str));
  if (buf_str.starts_with("content-length") ||
      buf_str.starts_with("connection") ||
      buf_str.starts_with("accept-ranges") ||
      buf_str.starts_with("transfer-encoding")) {
    return bytes;
  }

  size_t offset = 0;
CURL_HEADER_CALLBACK_WRITE_HEADER_LINE:
  ssize_t write_ret = write(data->conn_fd, buf + offset, bytes - offset);
  if (write_ret < 0) {
    if (errno == EAGAIN || errno == EWOULDBLOCK) {
      // Non-blocking IO, client did not accept written data
      std::this_thread::sleep_for(SLEEP_MILLISECONDS_CHRONO);
      goto CURL_HEADER_CALLBACK_WRITE_HEADER_LINE;
    } else {
      PMA_EPrintln(
          "ERROR: Failed to write header line to client (errno {}): {:.{}s}",
          errno, buf, bytes);
      return 0;
    }
  } else if (write_ret == 0) {
    PMA_EPrintln("ERROR: Failed to write header line to client (EOF): {:.{}s}",
                 buf, bytes);
    return 0;
  } else if (static_cast<size_t>(write_ret) != bytes - offset) {
    offset += static_cast<size_t>(write_ret);
    goto CURL_HEADER_CALLBACK_WRITE_HEADER_LINE;
  }

  return size * nitems;
}
#endif

#ifndef COM_SEODISPARATE_DISABLE_LIBCURL
size_t pma_curl_body_send_callback(char *buf, size_t size, size_t nitems,
                                   void *ud) {
  void **ptrs = reinterpret_cast<void **>(ud);
  std::string *body = reinterpret_cast<std::string *>(ptrs[0]);
  size_t *count = reinterpret_cast<size_t *>(ptrs[1]);
  ShutdownHandler *shutdown_handler =
      reinterpret_cast<ShutdownHandler *>(ptrs[2]);

  if (shutdown_handler->is_shutdown()) {
    return CURL_READFUNC_ABORT;
  }

  size_t min = (size * nitems) < body->size() ? size * nitems : body->size();
  std::memcpy(buf, body->data() + *count, min);
  *count += min;

  return min;
}
#endif

#ifndef COM_SEODISPARATE_DISABLE_LIBCURL
void do_curl_forwarding(ThreadData *data, const PMA_HTTP::Request &req,
                        std::bitset<32> &forward_flags) {
  forward_flags.set(2);

  CURLcode pma_curl_ret;
  CURL *curl_handle = curl_easy_init();
  GenericCleanup<CURL *> pma_curl_cleanup(
      curl_handle, [](CURL **handle) { curl_easy_cleanup(*handle); });

#ifndef NDEBUG
  pma_curl_ret = curl_easy_setopt(curl_handle, CURLOPT_VERBOSE, 1);
  if (pma_curl_ret != CURLE_OK) {
    PMA_EPrintln(
        "ERROR: Failed to set curl verbose (client {}, port "
        "{})!",
        data->addr_port_info.client_addr, data->addr_port_info.local_port);
    return;
  }
#endif

  // Disable signal in libcurl
  pma_curl_ret = curl_easy_setopt(curl_handle, CURLOPT_NOSIGNAL, 1);
  if (pma_curl_ret != CURLE_OK) {
    PMA_EPrintln(
        "ERROR: Failed to set curl NOSIGNAL (client {}, port "
        "{})!",
        data->addr_port_info.client_addr, data->addr_port_info.local_port);
    return;
  }

  // Set curl connection timeout
  pma_curl_ret = curl_easy_setopt(curl_handle, CURLOPT_CONNECTTIMEOUT_MS,
                                  data->args->req_timeout_milliseconds);
  if (pma_curl_ret != CURLE_OK) {
    PMA_EPrintln(
        "ERROR: Failed to set curl timeout (client {}, port "
        "{})!",
        data->addr_port_info.client_addr, data->addr_port_info.local_port);
    return;
  }

  // Set curl destination
  if (auto header_iter = req.headers.find("override-dest-url");
      header_iter != req.headers.end() && data->args->flags.test(1)) {
    std::string req_url = header_iter->second;
    while (req_url.ends_with('/')) {
      req_url.pop_back();
    }
    req_url.append(req.full_url);
    pma_curl_ret = curl_easy_setopt(curl_handle, CURLOPT_URL, req_url.c_str());
    if (pma_curl_ret != CURLE_OK) {
      PMA_EPrintln(
          "ERROR: Failed to set curl destination (client {}, "
          "port "
          "{})!",
          data->addr_port_info.client_addr, data->addr_port_info.local_port);
      return;
    }
  } else if (auto url_iter = data->args->port_to_dest_urls.find(
                 data->addr_port_info.local_port);
             url_iter != data->args->port_to_dest_urls.end()) {
    std::string req_url = url_iter->second;
    while (req_url.ends_with('/')) {
      req_url.pop_back();
    }
    req_url.append(req.full_url);
    pma_curl_ret = curl_easy_setopt(curl_handle, CURLOPT_URL, req_url.c_str());
    if (pma_curl_ret != CURLE_OK) {
      PMA_EPrintln(
          "ERROR: Failed to set curl destination (client {}, "
          "port "
          "{})!",
          data->addr_port_info.client_addr, data->addr_port_info.local_port);
      return;
    }
  } else {
    std::string req_url = data->args->default_dest_url;
    while (req_url.ends_with('/')) {
      req_url.pop_back();
    }
    req_url.append(req.full_url);
    pma_curl_ret = curl_easy_setopt(curl_handle, CURLOPT_URL, req_url.c_str());
    if (pma_curl_ret != CURLE_OK) {
      PMA_EPrintln(
          "ERROR: Failed to set curl destination (client {}, "
          "port "
          "{})!",
          data->addr_port_info.client_addr, data->addr_port_info.local_port);
      return;
    }
  }

  // Set curl http headers
  struct curl_slist *headers_list = nullptr;
  GenericCleanup<struct curl_slist **> headers_cleanup(
      &headers_list,
      [](struct curl_slist ***list) { curl_slist_free_all(**list); });
  headers_list = curl_slist_append(
      headers_list, "accept: text/html,application/xhtml+xml,*/*");
  headers_list =
      curl_slist_append(headers_list, "user-agent: PoorMansAnubis libcurl");
  headers_list = curl_slist_append(
      headers_list,
      std::format("x-real-ip: {}", data->addr_port_info.client_addr).c_str());
  for (const auto &pair : req.headers) {
    if (pair.first == "x-forwarded-for") {
      std::string forwarded_for("x-forwarded-for: ");
      forwarded_for.append(pair.second);
      forwarded_for.append(", ");
      forwarded_for.append(data->addr_port_info.immediate_client_addr);
      headers_list = curl_slist_append(headers_list, forwarded_for.c_str());
    } else if (pair.first == "host" || pair.first == "override-dest-url" ||
               pair.first == "accept" || pair.first == "user-agent" ||
               pair.first == "connection" || pair.first == "x-real-ip") {
      continue;
    }
    headers_list = curl_slist_append(
        headers_list, std::format("{}: {}", pair.first, pair.second).c_str());
  }
  pma_curl_ret =
      curl_easy_setopt(curl_handle, CURLOPT_HTTPHEADER, headers_list);
  if (pma_curl_ret != CURLE_OK) {
    PMA_EPrintln("ERROR: Failed to set curl headers (client {}, port {})!",
                 data->addr_port_info.client_addr,
                 data->addr_port_info.local_port);
    return;
  }

  // Set callback for fetched data
  pma_curl_ret = curl_easy_setopt(curl_handle, CURLOPT_WRITEFUNCTION,
                                  pma_curl_data_callback);
  if (pma_curl_ret != CURLE_OK) {
    PMA_EPrintln(
        "ERROR: Failed to set curl write callback (client {}, "
        "port "
        "{})!",
        data->addr_port_info.client_addr, data->addr_port_info.local_port);
    return;
  }
  pma_curl_ret = curl_easy_setopt(curl_handle, CURLOPT_WRITEDATA, data);
  if (pma_curl_ret != CURLE_OK) {
    PMA_EPrintln(
        "ERROR: Failed to set curl write callback user-data "
        "(client {}, port {})!",
        data->addr_port_info.client_addr, data->addr_port_info.local_port);
    return;
  }

  // Set callback for fetched headers
  pma_curl_ret = curl_easy_setopt(curl_handle, CURLOPT_HEADERFUNCTION,
                                  pma_curl_header_callback);
  if (pma_curl_ret != CURLE_OK) {
    PMA_EPrintln(
        "ERROR: Failed to set header callback (client {}, port "
        "{})!",
        data->addr_port_info.client_addr, data->addr_port_info.local_port);
    return;
  }

  pma_curl_ret = curl_easy_setopt(curl_handle, CURLOPT_HEADERDATA, data);
  if (pma_curl_ret != CURLE_OK) {
    PMA_EPrintln(
        "ERROR: Failed to set header callback user-data (client "
        "{}, port {})!",
        data->addr_port_info.client_addr, data->addr_port_info.local_port);
    return;
  }

  // Set callback for sending data
  void **ptrs = reinterpret_cast<void **>(std::malloc(sizeof(void *) * 3));
  GenericCleanup<void ***> ptrs_cleanup(
      &ptrs, [](void ****ptrs) { std::free(**ptrs); });
  size_t count = 0;
  ptrs[0] = const_cast<std::string *>(&req.body);
  ptrs[1] = &count;
  ptrs[2] = data->shutdown_handler;
  if (req.method == "GET") {
#ifndef NDEBUG
    PMA_Println("NOTICE: Sending client {} GET request...",
                data->addr_port_info.client_addr);
#endif
  } else if (req.method == "POST") {
#ifndef NDEBUG
    PMA_Println("NOTICE: Sending client {} POST request body...",
                data->addr_port_info.client_addr);
#endif
    pma_curl_ret = curl_easy_setopt(curl_handle, CURLOPT_POST, 1);
    if (pma_curl_ret != CURLE_OK) {
      PMA_EPrintln("ERROR: Failed to set curl POST (client {}, port {})!",
                   data->addr_port_info.client_addr,
                   data->addr_port_info.local_port);
      return;
    }

    pma_curl_ret = curl_easy_setopt(curl_handle, CURLOPT_POSTFIELDS, nullptr);
    if (pma_curl_ret != CURLE_OK) {
      PMA_EPrintln(
          "ERROR: Failed to set curl upload as POST (fields; "
          "client {}, "
          "port {})!",
          data->addr_port_info.client_addr, data->addr_port_info.local_port);
      return;
    }

    pma_curl_ret = curl_easy_setopt(curl_handle, CURLOPT_READFUNCTION,
                                    pma_curl_body_send_callback);
    if (pma_curl_ret != CURLE_OK) {
      PMA_EPrintln(
          "ERROR: Failed to set curl POST READFUNCTION (client {}, "
          "port {})!",
          data->addr_port_info.client_addr, data->addr_port_info.local_port);
      return;
    }

    pma_curl_ret = curl_easy_setopt(curl_handle, CURLOPT_READDATA, ptrs);
    if (pma_curl_ret != CURLE_OK) {
      PMA_EPrintln(
          "ERROR: Failed to set curl POST READDATA (client {}, port {})!",
          data->addr_port_info.client_addr, data->addr_port_info.local_port);
      return;
    }

    pma_curl_ret = curl_easy_setopt(curl_handle, CURLOPT_POSTFIELDSIZE_LARGE,
                                    req.body.size());
    if (pma_curl_ret != CURLE_OK) {
      PMA_EPrintln(
          "ERROR: Failed to set curl POST size (client {}, port "
          "{})!",
          data->addr_port_info.client_addr, data->addr_port_info.local_port);
      return;
    }
  } else if (req.method == "PUT") {
#ifndef NDEBUG
    PMA_Println("NOTICE: Sending client {} PUT request...",
                data->addr_port_info.client_addr);
#endif
    pma_curl_ret = curl_easy_setopt(curl_handle, CURLOPT_UPLOAD, 1);
    if (pma_curl_ret != CURLE_OK) {
      PMA_EPrintln("ERROR: Failed to set curl PUT (client {}, port {})!",
                   data->addr_port_info.client_addr,
                   data->addr_port_info.local_port);
      return;
    }

    pma_curl_ret = curl_easy_setopt(curl_handle, CURLOPT_READFUNCTION,
                                    pma_curl_body_send_callback);
    if (pma_curl_ret != CURLE_OK) {
      PMA_EPrintln(
          "ERROR: Failed to set curl PUT READFUNCTION (client {}, port {})!",
          data->addr_port_info.client_addr, data->addr_port_info.local_port);
      return;
    }

    pma_curl_ret = curl_easy_setopt(curl_handle, CURLOPT_READDATA, ptrs);
    if (pma_curl_ret != CURLE_OK) {
      PMA_EPrintln(
          "ERROR: Failed to set curl PUT READDATA (client {}, port {})!",
          data->addr_port_info.client_addr, data->addr_port_info.local_port);
      return;
    }

    pma_curl_ret = curl_easy_setopt(curl_handle, CURLOPT_INFILESIZE_LARGE,
                                    req.body.size());
    if (pma_curl_ret != CURLE_OK) {
      PMA_EPrintln(
          "ERROR: Failed to set curl PUT INFILESIZE_LARGE (client {}, port "
          "{})!",
          data->addr_port_info.client_addr, data->addr_port_info.local_port);
      return;
    }
  } else if (req.method == "HEAD") {
#ifndef NDEBUG
    PMA_Println("NOTICE: Sending client {} HEAD request...",
                data->addr_port_info.client_addr);
#endif
    pma_curl_ret = curl_easy_setopt(curl_handle, CURLOPT_CUSTOMREQUEST, "HEAD");
    if (pma_curl_ret != CURLE_OK) {
      PMA_EPrintln("ERROR: Failed to set curl HEAD (client {}, port {})!",
                   data->addr_port_info.client_addr,
                   data->addr_port_info.local_port);
      return;
    }
  } else if (req.method == "DELETE") {
#ifndef NDEBUG
    PMA_Println("NOTICE: Sending client {} DELETE request...",
                data->addr_port_info.client_addr);
#endif
    pma_curl_ret =
        curl_easy_setopt(curl_handle, CURLOPT_CUSTOMREQUEST, "DELETE");
    if (pma_curl_ret != CURLE_OK) {
      PMA_EPrintln("ERROR: Failed to set curl DELETE (client {}, port {})!",
                   data->addr_port_info.client_addr,
                   data->addr_port_info.local_port);
      return;
    }
  } else if (req.method == "OPTIONS") {
#ifndef NDEBUG
    PMA_Println("NOTICE: Sending client {} OPTIONS request...",
                data->addr_port_info.client_addr);
#endif
    pma_curl_ret =
        curl_easy_setopt(curl_handle, CURLOPT_CUSTOMREQUEST, "OPTIONS");
    if (pma_curl_ret != CURLE_OK) {
      PMA_EPrintln("ERROR: Failed to set curl OPTIONS (client {}, port {})!",
                   data->addr_port_info.client_addr,
                   data->addr_port_info.local_port);
      return;
    }
  } else if (req.method == "TRACE") {
#ifndef NDEBUG
    PMA_Println("NOTICE: Sending client {} TRACE request...",
                data->addr_port_info.client_addr);
#endif
    pma_curl_ret =
        curl_easy_setopt(curl_handle, CURLOPT_CUSTOMREQUEST, "TRACE");
    if (pma_curl_ret != CURLE_OK) {
      PMA_EPrintln("ERROR: Failed to set curl TRACE (client {}, port {})!",
                   data->addr_port_info.client_addr,
                   data->addr_port_info.local_port);
      return;
    }
  } else if (req.method == "PATCH") {
#ifndef NDEBUG
    PMA_Println("NOTICE: Sending client {} PATCH request...",
                data->addr_port_info.client_addr);
#endif
    pma_curl_ret = curl_easy_setopt(curl_handle, CURLOPT_UPLOAD, 1);
    if (pma_curl_ret != CURLE_OK) {
      PMA_EPrintln("ERROR: Failed to set curl PATCH (client {}, port {})!",
                   data->addr_port_info.client_addr,
                   data->addr_port_info.local_port);
      return;
    }

    pma_curl_ret =
        curl_easy_setopt(curl_handle, CURLOPT_CUSTOMREQUEST, "PATCH");

    pma_curl_ret = curl_easy_setopt(curl_handle, CURLOPT_READFUNCTION,
                                    pma_curl_body_send_callback);
    if (pma_curl_ret != CURLE_OK) {
      PMA_EPrintln(
          "ERROR: Failed to set curl PATCH READFUNCTION (client {}, port "
          "{})!",
          data->addr_port_info.client_addr, data->addr_port_info.local_port);
      return;
    }

    pma_curl_ret = curl_easy_setopt(curl_handle, CURLOPT_READDATA, ptrs);
    if (pma_curl_ret != CURLE_OK) {
      PMA_EPrintln(
          "ERROR: Failed to set curl PATCH READDATA (client {}, port {})!",
          data->addr_port_info.client_addr, data->addr_port_info.local_port);
      return;
    }

    pma_curl_ret = curl_easy_setopt(curl_handle, CURLOPT_INFILESIZE_LARGE,
                                    req.body.size());
    if (pma_curl_ret != CURLE_OK) {
      PMA_EPrintln(
          "ERROR: Failed to set curl PATCH INFILESIZE_LARGE (client {}, port "
          "{})!",
          data->addr_port_info.client_addr, data->addr_port_info.local_port);
      return;
    }
  } else {
    PMA_EPrintln("ERROR: Invalid request method {}!", req.method);
    return;
  }

  // Fetch
  pma_curl_ret = curl_easy_perform(curl_handle);
  if (pma_curl_ret != CURLE_OK) {
    PMA_EPrintln("ERROR: Failed to fetch with curl (client {}, port {})!",
                 data->addr_port_info.client_addr,
                 data->addr_port_info.local_port);
    long error = 0;
    pma_curl_ret = curl_easy_getinfo(curl_handle, CURLINFO_OS_ERRNO, &error);
    if (pma_curl_ret == CURLE_OK) {
      PMA_EPrintln("Errno: {}", error);
    }
    return;
  }

  std::string ch_enc_end("0\r\n\r\n");
  size_t offset = 0;
END_OF_LIBCURL_SEND_CHUNKED_ENC_END:
  ssize_t write_ret = write(data->conn_fd, ch_enc_end.data() + offset,
                            ch_enc_end.size() - offset);
  if (write_ret < 0) {
    if (errno == EAGAIN || errno == EWOULDBLOCK) {
      // Non-blocking IO, client did not accept written data.
      std::this_thread::sleep_for(SLEEP_MILLISECONDS_CHRONO);
      goto END_OF_LIBCURL_SEND_CHUNKED_ENC_END;
    } else {
      PMA_EPrintln(
          "ERROR: Failed to send end of chunked-encoding (libcurl; errno {})",
          errno);
      return;
    }
  } else if (write_ret == 0) {
    PMA_EPrintln("ERROR: Failed to send end of chunked-encoding (libcurl; EOF)",
                 errno);
    return;
  } else if (static_cast<size_t>(write_ret) != ch_enc_end.size() - offset) {
    offset += static_cast<size_t>(write_ret);
    goto END_OF_LIBCURL_SEND_CHUNKED_ENC_END;
  }
}
#endif

void do_ipv4_socket_forwarding(ThreadData *data, std::bitset<32> &forward_flags,
                               const PMA_HTTP::Request &req) {
  forward_flags.set(2);

  std::string addr;
  uint32_t port = 80;

  {
    std::string full_addr;
    if (auto h_iter = req.headers.find("override-dest-url");
        h_iter != req.headers.end() && data->args->flags.test(1)) {
      full_addr = h_iter->second;
    } else if (auto iter = data->args->port_to_dest_urls.find(
                   data->addr_port_info.local_port);
               iter != data->args->port_to_dest_urls.end()) {
      full_addr = iter->second;
    } else {
      full_addr = data->args->default_dest_url;
    }
    std::optional<size_t> http_idx;
    for (size_t idx = 0; idx + 7 < full_addr.size(); ++idx) {
      if (std::strncmp("http://", full_addr.data() + idx, 7) == 0) {
        http_idx = idx;
        break;
      }
    }

    if (http_idx.has_value()) {
      size_t end_idx = http_idx.value() + 7;
      size_t decimal_count = 0;
      int_fast8_t has_number = 0;
      for (; end_idx < full_addr.size(); ++end_idx) {
        if (full_addr.at(end_idx) >= '0' && full_addr.at(end_idx) <= '9') {
          has_number = 1;
        } else if (full_addr.at(end_idx) == '.') {
          if (has_number == 0) {
            PMA_EPrintln(
                "ERROR: Failed to parse ip addr from url (invalid ipv4)!");
            return;
          }
          ++decimal_count;
          has_number = 0;
          if (decimal_count > 3) {
            PMA_EPrintln(
                "ERROR: Failed to parse ip addr from url (invalid ipv4, more "
                "than 3 decimals)!");
            return;
          }
        } else if (decimal_count == 3) {
          if (full_addr.at(end_idx) < '0' || full_addr.at(end_idx) > '9') {
            break;
          }
        }
      }

      if (has_number && decimal_count == 3) {
        addr = full_addr.substr(http_idx.value() + 7,
                                end_idx - (http_idx.value() + 7));
      } else {
        PMA_EPrintln(
            "ERROR: Failed to parse ip addr from url (failed to parse ipv4)!");
        return;
      }

      if (end_idx < full_addr.size() && full_addr.at(end_idx) == ':') {
        // Port is specified
        port = 0;
        for (size_t idx = end_idx + 1; idx < full_addr.size(); ++idx) {
          if (full_addr.at(idx) >= '0' && full_addr.at(idx) <= '9') {
            uint32_t digit = static_cast<uint16_t>(full_addr.at(idx) - '0');
            port = static_cast<uint32_t>(port * 10 + digit);
            if (port > 0xFFFF) {
              PMA_EPrintln(
                  "ERROR: Failed to parse ip addr from url (port is too "
                  "large)!");
              return;
            }
          } else {
            PMA_EPrintln(
                "ERROR: Failed to parse ip addr from url (invalid char while "
                "parsing port)!");
            return;
          }
        }
      }
    } else {
      PMA_EPrintln(
          "ERROR: Failed to parse ip addr from url (no \"http://\")! (For "
          "https:// and/or ipv6 addresses, use \"--enable-libcurl\")");
      return;
    }
  }

  if (addr.empty()) {
    PMA_EPrintln("ERROR: Failed to parse ip addr from url (failed to parse)!");
    return;
  }

  // PMA_EPrintln("DEBUG: Got addr: {}, port {}", addr, port);

  PMA_HTTP::ErrorT err = PMA_HTTP::ErrorT::SUCCESS;
  std::string err_msg{};
  int socket_fd = data->dest_conn_fd;
  int_fast8_t using_dest_conn_fd = 1;

  GenericCleanup<int *> cleanup_socket(&socket_fd, [](int **fd) {
    if (fd && *fd && **fd > 0) {
      close(**fd);
      **fd = -1;
    }
  });

  {
    // write method
    std::string to_write = req.method;
    to_write.push_back(' ');
    size_t remaining = 0;

    // Write path
    to_write.append(req.full_url);
    to_write.append(" HTTP/1.1\r\n");

    // Write headers
    to_write.append(std::format("Host: {}:{}\r\n", addr, port));
    to_write.append(
        "Accept: text/html,application/xhtml+xml,application/xml,*/*\r\n");
    to_write.append("User-Agent: PoorMansAnubis\r\n");
    to_write.append("Connection: keep-alive\r\n");
    to_write.append("x-real-ip: ");
    to_write.append(data->addr_port_info.client_addr);
    to_write.append("\r\n");

    for (auto iter = req.headers.cbegin(); iter != req.headers.cend(); ++iter) {
      if (iter->first == "x-forwarded-for") {
        to_write.append("x-forwarded-for: ");
        to_write.append(iter->second);
        to_write.append(", ");
        to_write.append(data->addr_port_info.immediate_client_addr);
        to_write.append("\r\n");
      } else if (iter->first != "user-agent" && iter->first != "connection" &&
                 iter->first != "host" && iter->first != "accept" &&
                 iter->first != "x-real-ip") {
        to_write.append(iter->first);
        to_write.append(": ");
        to_write.append(iter->second);
        to_write.append("\r\n");
        // PMA_EPrintln("  DEBUG Sending headers: {} -> {}", iter->first,
        // iter->second);
      }
    }

    // End of headers
    to_write.append("\r\n");

    if (!req.body.empty()) {
      // Request content data
      to_write.append(req.body);
    }

    // PMA_EPrintln("DEBUG: to_write: {} END_to_write", to_write);

    remaining = to_write.size();

    size_t wait_ticks = 0;

    while (!data->shutdown_handler->is_shutdown()) {
      ssize_t write_ret = -1;
      if (socket_fd < 0 && using_dest_conn_fd) {
        goto USING_DEST_CONN_FD;
      }
      write_ret =
          write(socket_fd, to_write.data() + (to_write.size() - remaining),
                remaining);
      if (write_ret == -1) {
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
          std::this_thread::sleep_for(SLEEP_MILLISECONDS_CHRONO);
          // PMA_EPrintln("DEGUG: write forwarding req: EAGAIN/EWOULDBLOCK");
          if (++wait_ticks > data->args->req_timeout_ticks) {
            PMA_EPrintln("ERROR: Failed to write to destination, errno {}",
                         errno);
            return;
          }
          continue;
        } else if (using_dest_conn_fd) {
        USING_DEST_CONN_FD:
          using_dest_conn_fd = 0;
          if (socket_fd > 0) {
            close(socket_fd);
          }
          std::tie(err, err_msg, socket_fd) =
              PMA_HTTP::connect_ipv4_socket_client(addr, "0.0.0.0",
                                                   static_cast<uint16_t>(port));
          if (err != PMA_HTTP::ErrorT::SUCCESS) {
            PMA_EPrintln("ERROR: Failed to get socket (invalid addr/port?): {}",
                         err_msg);
            return;
          }
          continue;
        } else {
          PMA_EPrintln("ERROR: Failed to write to destination, errno {}",
                       errno);
          return;
        }
      } else {
        remaining -= static_cast<size_t>(write_ret);
        if (remaining == 0) {
          // PMA_EPrintln("Wrote {} for url {}", to_write.size(), req.full_url);
          break;
        }
        wait_ticks = 0;
      }
    }
  }

  if (data->shutdown_handler->is_shutdown()) {
    return;
  }

  // Must be REQ_READ_BUF_SIZE + 2, because up to 2 bytes are appended later.
  std::array<char, REQ_READ_BUF_SIZE + 2> buf;
  int_fast8_t before_first_line = 1;
  int_fast8_t before_content = 1;
  int_fast8_t force_break = 0;
  std::string temp;
  std::string header_name;
  std::string header_value;
  size_t skip_before_idx = 0;
  size_t wait_ticks = 0;
  std::optional<size_t> recv_content_size;
  std::unordered_multimap<std::string, std::string> headers;
  std::string status;

  headers.insert(std::make_pair("transfer-encoding", "chunked"));

  const auto verify_header_fn = [&header_name, &header_value,
                                 &recv_content_size, &forward_flags,
                                 &headers]() {
    std::string header_name_lower = PMA_HELPER::ascii_str_to_lower(header_name);
    if (header_name_lower == "transfer-encoding" &&
        PMA_HELPER::ascii_str_to_lower(
            PMA_HELPER::trim_whitespace(header_value)) == "chunked") {
      // PMA_EPrintln("DEBUG: remote is using chunked encoding");
      forward_flags.set(0);
    } else if (header_name_lower != "content-length" &&
               header_name_lower != "connection" &&
               header_name_lower != "accept-ranges" &&
               header_name_lower != "transfer-encoding") {
      // PMA_EPrintln("  DEBUG recv header: {}: {}", header_name, header_value);
      headers.insert(std::make_pair(header_name_lower, header_value));
    } else if (header_name_lower == "content-length") {
      try {
        size_t content_size = std::stoull(header_value);
        if (content_size > 0) {
          recv_content_size = content_size;
          // PMA_EPrintln("DEBUG: content_size: {}", content_size);
        }
      } catch (const std::exception &e) {
      }
    }
    header_name.clear();
    header_value.clear();
  };

  // PMA_EPrintln("DEBUG: start response loop");
  while (wait_ticks < data->args->req_timeout_ticks && !force_break &&
         !data->shutdown_handler->is_shutdown()) {
    skip_before_idx = 0;
    ssize_t read_ret = -1;
    if (forward_flags.test(1) && !before_content) {
      goto DO_IPV4_FORWARDING_END_OF_STREAM;
    }
    // Must be REQ_READ_BUF_SIZE not buf.size(), because buf is actually larger.
    read_ret = read(socket_fd, buf.data(), REQ_READ_BUF_SIZE);
    if (read_ret == -1) {
      if (errno == EAGAIN || errno == EWOULDBLOCK) {
        if (recv_content_size.has_value() && recv_content_size.value() == 0) {
          // PMA_EPrintln("DEBUG: at non-blocking IO");
          goto DO_IPV4_FORWARDING_END_OF_STREAM;
        }
        std::this_thread::sleep_for(SLEEP_MILLISECONDS_CHRONO);
        ++wait_ticks;
        continue;
      } else {
        PMA_EPrintln("ERROR: Failed to read response, errno {}", errno);
        return;
      }
    } else if (read_ret == 0) {
      // EOF.
    DO_IPV4_FORWARDING_END_OF_STREAM:
      // PMA_EPrintln("DEBUG: end");
      ssize_t write_ret = write(data->conn_fd, "0\r\n\r\n", 5);
      if (write_ret != 5) {
        PMA_EPrintln(
            "ERROR: Failed to write end of chunked encoding to client!");
        return;
      }
      break;
    } else {
      wait_ticks = 0;
      size_t read_size = static_cast<size_t>(read_ret);
      if (before_content) {
        // PMA_EPrintln("DEBUG: Before content {}", read_size);
        for (size_t idx = 0; idx < read_size; ++idx) {
          if (before_first_line) {
            if (buf.at(idx) != '\r') {
              status.push_back(buf.at(idx));
            } else if (read_size > idx + 1 && buf.at(idx + 1) == '\n') {
              before_first_line = 0;
              skip_before_idx = idx + 2;
            } else {
              PMA_EPrintln("ERROR: Invalid forwarded status line");
              return;
            }

            if (status.ends_with("301") || status.ends_with("302") ||
                status.ends_with("303") || status.ends_with("304")) {
              // PMA_EPrintln("DEBUG: 301 or 302 or 303 or 304");
              forward_flags.set(1);
            }
          } else if (idx < skip_before_idx) {
            continue;
          } else {
            if (idx < skip_before_idx) {
              continue;
            } else {
              skip_before_idx = 0;
            }

            if (buf.at(idx) != '\r') {
              if (buf.at(idx) == ':' && header_name.empty()) {
                header_name = std::move(temp);
                temp.clear();
              } else {
                temp.push_back(buf.at(idx));
              }
            } else if (read_size > idx + 3 && buf.at(idx + 1) == '\n' &&
                       buf.at(idx + 2) == '\r' && buf.at(idx + 3) == '\n') {
              if (!temp.empty() && !header_name.empty() &&
                  header_value.empty()) {
                header_value = PMA_HELPER::trim_whitespace(temp);
                temp.clear();
                verify_header_fn();
              } else if (!temp.empty()) {
                PMA_EPrintln(
                    "ERROR: Invalid forwarded last header internal state");
                return;
              }
              // PMA_EPrintln("DEBUG: now not before_content");
              before_content = 0;
              skip_before_idx = idx + 4;
              goto PREP_READ_DATA_AFTER_HEADERS;
            } else if (read_size > idx + 1 && buf.at(idx + 1) == '\n') {
              if (!temp.empty() && !header_name.empty() &&
                  header_value.empty()) {
                header_value = PMA_HELPER::trim_whitespace(temp);
                temp.clear();
                verify_header_fn();
                skip_before_idx = idx + 2;
              } else if (!temp.empty()) {
                PMA_EPrintln("ERROR: Invalid forwarded headers internal state");
                return;
              }
            } else {
              PMA_EPrintln("ERROR: Invalid forwarded headers");
              return;
            }
          }
        }  // for idx < read_size
      } else {
        // after "before_content"
      PREP_READ_DATA_AFTER_HEADERS:
        // PMA_EPrintln("DEBUG: After before content {}", read_size);
        if (skip_before_idx > 0 && skip_before_idx < read_size) {
          decltype(buf) temp_buf;
          std::memcpy(temp_buf.data(), buf.data() + skip_before_idx,
                      read_size - skip_before_idx);
          buf = std::move(temp_buf);
          read_size -= skip_before_idx;
          skip_before_idx = 0;
        } else if (skip_before_idx == read_size) {
          // PMA_EPrintln("DEBUG: skip_before_idx continue");
          read_size = 0;
        }
        if (!headers.empty()) {
          // writing status and headers
          // PMA_EPrintln("DEBUG: Writing headers");
          status.push_back('\r');
          status.push_back('\n');
          size_t offset = 0;
        DO_SOCKET_FORWARDING_STATUS:
          ssize_t write_ret = write(data->conn_fd, status.data() + offset,
                                    status.size() - offset);
          if (write_ret < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
              // Non-blocking IO, client did not accept data
              std::this_thread::sleep_for(SLEEP_MILLISECONDS_CHRONO);
              goto DO_SOCKET_FORWARDING_STATUS;
            } else {
              PMA_EPrintln(
                  "ERROR: Failed to write status to client (write error; errno "
                  "{})!",
                  errno);
              return;
            }
          } else if (write_ret == 0) {
            PMA_EPrintln(
                "ERROR: Failed to write status to client (client closed "
                "connection)!");
            return;
          } else if (static_cast<size_t>(write_ret) != status.size() - offset) {
            offset += static_cast<size_t>(write_ret);
            goto DO_SOCKET_FORWARDING_STATUS;
          }
          for (auto header_iter = headers.cbegin();
               header_iter != headers.cend(); ++header_iter) {
            std::string header_entry = std::format(
                "{}: {}\r\n", header_iter->first, header_iter->second);
            offset = 0;
          DO_SOCKET_FORWARDING_HEADER:
            write_ret = write(data->conn_fd, header_entry.data() + offset,
                              header_entry.size() - offset);
            if (write_ret < 0) {
              if (errno == EAGAIN || errno == EWOULDBLOCK) {
                // Non-blocking IO, client did not accept data
                std::this_thread::sleep_for(SLEEP_MILLISECONDS_CHRONO);
                goto DO_SOCKET_FORWARDING_HEADER;
              } else {
                PMA_EPrintln(
                    "ERROR: Failed to write header to client (write error; "
                    "errno {})!",
                    errno);
                return;
              }
            } else if (write_ret == 0) {
              PMA_EPrintln(
                  "ERROR: Failed to write header to client (client closed "
                  "connection)!");
              return;
            } else if (static_cast<size_t>(write_ret) !=
                       header_entry.size() - offset) {
              offset += static_cast<size_t>(write_ret);
              goto DO_SOCKET_FORWARDING_HEADER;
            }
          }
          headers.clear();
          offset = 0;
        DO_SOCKET_FORWARDING_AFTER_HEADERS_WRITE:
          write_ret = write(data->conn_fd,
                            reinterpret_cast<const char *>("\r\n") + offset,
                            2 - offset);
          if (write_ret < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
              // Non-blocking IO, client did not accept data
              std::this_thread::sleep_for(SLEEP_MILLISECONDS_CHRONO);
              goto DO_SOCKET_FORWARDING_AFTER_HEADERS_WRITE;
            } else {
              PMA_EPrintln(
                  "ERROR: Failed to write ending newline after headers (write "
                  "error; errno {})!",
                  errno);
              return;
            }
          } else if (write_ret == 0) {
            PMA_EPrintln(
                "ERROR: Failed to write header end to client (client closed "
                "connection)!");
            return;
          } else if (static_cast<size_t>(write_ret) != 2 - offset) {
            offset += static_cast<size_t>(write_ret);
            goto DO_SOCKET_FORWARDING_AFTER_HEADERS_WRITE;
          }
        }

        if (read_size == 0) {
          continue;
        } else if (forward_flags.test(0)) {
          // receiving chunked encoding
          size_t offset = 0;
        DO_SOCKET_FORWARDING_FORWARD_CHUNKED_ENCODED:
          ssize_t write_ret =
              write(data->conn_fd, buf.data() + offset, read_size - offset);
          if (write_ret < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
              // Non-blocking IO, client did not accept data
              std::this_thread::sleep_for(SLEEP_MILLISECONDS_CHRONO);
              goto DO_SOCKET_FORWARDING_FORWARD_CHUNKED_ENCODED;
            } else {
              if (errno != EPIPE) {
                PMA_EPrintln(
                    "ERROR: Failed to write response to client (write error; "
                    "errno {})!",
                    errno);
              }
              return;
            }
          } else if (write_ret == 0) {
            PMA_EPrintln(
                "ERROR: Failed to write response to client (client closed "
                "connection)!");
            return;
          } else if (static_cast<size_t>(write_ret) != read_size - offset) {
            offset += static_cast<size_t>(write_ret);
            goto DO_SOCKET_FORWARDING_FORWARD_CHUNKED_ENCODED;
          }
        } else {
          // receiving data without chunked encoding
          std::array<char, 24> chunk_size_buf;
          int snprintf_ret =
              std::snprintf(chunk_size_buf.data(), 24, "%zx\r\n", read_size);
          if (snprintf_ret <= 0) {
            PMA_EPrintln("ERROR: Failed to prepare chunk size buf!");
            return;
          }
          // PMA_EPrintln("DEBUG: Writing chunk of size 0x{:x} ({})", read_size,
          //              read_size);
          size_t offset = 0;
        DO_SOCKET_FORWARDING_CHUNK_SIZE_WRITE:
          ssize_t write_ret =
              write(data->conn_fd, chunk_size_buf.data() + offset,
                    static_cast<size_t>(snprintf_ret) - offset);
          if (write_ret < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
              // Non-blocking IO, client did not accept data
              std::this_thread::sleep_for(SLEEP_MILLISECONDS_CHRONO);
              goto DO_SOCKET_FORWARDING_CHUNK_SIZE_WRITE;
            } else {
              PMA_EPrintln(
                  "ERROR: Failed to write chunk size to client (write error; "
                  "errno {})!",
                  errno);
              return;
            }
          } else if (write_ret == 0) {
            PMA_EPrintln(
                "ERROR: Failed to write chunk size to client (client closed "
                "connection)!");
            return;
          } else if (static_cast<size_t>(write_ret) !=
                     static_cast<size_t>(snprintf_ret) - offset) {
            offset += static_cast<size_t>(write_ret);
            goto DO_SOCKET_FORWARDING_CHUNK_SIZE_WRITE;
          }

          buf.at(read_size++) = '\r';
          buf.at(read_size++) = '\n';
          offset = 0;
        DO_SOCKET_FORWARDING_CHUNK_WRITE:
          write_ret =
              write(data->conn_fd, buf.data() + offset, read_size - offset);
          if (write_ret < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
              // Non-blocking IO, client did not accept data
              std::this_thread::sleep_for(SLEEP_MILLISECONDS_CHRONO);
              goto DO_SOCKET_FORWARDING_CHUNK_WRITE;
            } else {
              if (errno != EPIPE) {
                PMA_EPrintln(
                    "ERROR: Failed to write content to client (write error; "
                    "errno {})!",
                    errno);
              }
              return;
            }
          } else if (write_ret == 0) {
            PMA_EPrintln(
                "ERROR: Failed to write content to client (client closed "
                "connection)!");
            return;
          } else if (static_cast<size_t>(write_ret) != read_size - offset) {
            offset += static_cast<size_t>(write_ret);
            goto DO_SOCKET_FORWARDING_CHUNK_WRITE;
          }

          if (recv_content_size.has_value()) {
            if (recv_content_size.value() >= (read_size - 2)) {
              recv_content_size.value() -= (read_size - 2);
            } else {
              PMA_EPrintln(
                  "ERROR: Internal error handling recv_content_size (recv_size "
                  "is {}, read_size is {})!",
                  recv_content_size.value(), read_size);
              return;
            }
            // PMA_EPrintln("DEBUG: recv_content_size: {}",
            // recv_content_size.value());
          }
        }
      }
    }  // read_ret == -1  else
  }  // while

  // if (wait_ticks >= args.req_timeout_ticks) {
  //   PMA_EPrintln("TIMED OUT read from dest for url {}", req.full_url);
  // }

  data->dest_conn_fd = socket_fd;
  socket_fd = -1;
}

void thread_handle_connection_fn(void *ud) {
  ThreadData *data = reinterpret_cast<ThreadData *>(ud);
  std::array<char, REQ_READ_BUF_SIZE> buf;

#ifndef COM_SEODISPARATE_DISABLE_MSQL
  // Lazy load the connection to msql.
  std::optional<PMA_MSQL::Connection> msql_conn_opt;
#endif

  while (data->addr_port_info.ticks < THREAD_TIMEOUT_TICKS &&
         !data->shutdown_handler->is_shutdown()) {
    std::this_thread::sleep_for(SLEEP_MILLISECONDS_CHRONO);
    data->addr_port_info.ticks += 1;

    if (data->addr_port_info.remaining_buffer.has_value()) {
      ssize_t write_ret = write(
          data->conn_fd, data->addr_port_info.remaining_buffer.value().data(),
          data->addr_port_info.remaining_buffer.value().size());
      if (write_ret == -1) {
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
          // Nonblocking-IO indicating to write later, intentionally left
          // blank.
        } else {
          PMA_EPrintln(
              "ERROR: Failed to send partial response to client {} "
              "(write_ret {}, errno {})!",
              data->addr_port_info.client_addr, write_ret, errno);
          break;
        }
      } else if (write_ret !=
                 static_cast<ssize_t>(
                     data->addr_port_info.remaining_buffer.value().size())) {
        if (write_ret > 0) {
          data->addr_port_info.remaining_buffer =
              data->addr_port_info.remaining_buffer.value().substr(
                  static_cast<size_t>(write_ret));
        } else {
          PMA_EPrintln(
              "ERROR: Failed to send partial response to client {} "
              "(write_ret {}, errno {})!",
              data->addr_port_info.client_addr, write_ret, errno);
          break;
        }
      } else {
        data->addr_port_info.remaining_buffer = std::nullopt;
        data->addr_port_info.ticks = 0;
      }
      continue;
    }

    ssize_t read_ret = read(data->conn_fd, buf.data(), buf.size() - 1);
    if (read_ret == -1) {
      if (errno == EAGAIN || errno == EWOULDBLOCK) {
        // Nonblocking-IO indicating no bytes to read
        continue;
      } else {
        if (errno != ECONNRESET) {
          PMA_Println("Failed to read from client {} (errno {})",
                      data->addr_port_info.client_addr, errno);
        }
        break;
      }
    }
    if (read_ret > 0) {
      data->addr_port_info.ticks = 0;
      buf.at(static_cast<size_t>(read_ret)) = 0;
      PMA_HTTP::Request req = PMA_HTTP::handle_request_parse(
          std::string(buf.data(), static_cast<size_t>(read_ret)));
      if (req.error_enum == PMA_HTTP::ErrorT::SUCCESS) {
#ifndef NDEBUG
        PMA_Println("URL: {}, FULL URL: {}, Params:", req.url_or_err_msg,
                    req.full_url);
        for (auto qiter = req.queries.begin(); qiter != req.queries.end();
             ++qiter) {
          PMA_Println("  {}={}", qiter->first, qiter->second);
        }
        PMA_Println("Headers:");
        for (auto hiter = req.headers.begin(); hiter != req.headers.end();
             ++hiter) {
          PMA_Println("  {}: {}", hiter->first, hiter->second);
        }
#endif
        if (data->args->flags.test(0)) {
          if (auto fiter = req.headers.find("x-real-ip");
              fiter != req.headers.end()) {
#ifndef NDEBUG
            PMA_Println("x-real-ip header found, changing client addr: {}",
                        fiter->second);
#endif
            data->addr_port_info.client_addr = fiter->second;
          }
        }

        std::string status = "HTTP/1.0 200 OK";
        std::string content_type = "Content-type: text/html; charset=utf-8";
        std::string body;
#ifndef COM_SEODISPARATE_DISABLE_SQLITE
        PMA_SQL::SQLITECtx sqliteCtx;
        PMA_SQL::ErrorT err = PMA_SQL::ErrorT::SUCCESS;
        std::string msg;
        if (!data->args->flags.test(4)) {
          std::tie(sqliteCtx, err, msg) =
              PMA_SQL::init_sqlite(data->args->sqlite_path);
        }
#endif

        // 0 - remote content-type: chunked
        // 1 - 301/302/303/304 response
        // 2 - using forwarding
        // 3 - using 302 for REST API interactive success
        std::bitset<32> forward_flags;

#ifndef COM_SEODISPARATE_DISABLE_SQLITE
        if (err != PMA_SQL::ErrorT::SUCCESS) {
          PMA_EPrintln("ERROR: Failed to initialize sqlite: {}, {}",
                       PMA_SQL::error_t_to_string(err), msg);
          status = "HTTP/1.0 500 Internal Server Error";
          body =
              "<html><p>500 Internal Server Error</p><p>Failed to init "
              "db</p></html>";
          goto PMA_RESPONSE_AFTER_SENDING;
        }
#endif

        if (req.url_or_err_msg == data->args->rest_api_url &&
            data->args->flags.test(12)) {
          const auto form_fields = PMA_HTTP::parse_form_fields(req.body);

          if (form_fields.find("answer") == form_fields.end() ||
              form_fields.find("id") == form_fields.end()) {
            content_type = "Content-Type: text/plain";
            status = "HTTP/1.0 400 Bad Request";
            body = "400 Bad Request";
            goto PMA_RESPONSE_AFTER_SENDING;
          }

          if (data->args->flags.test(4)) {
#ifndef COM_SEODISPARATE_DISABLE_MSQL
            if (!msql_conn_opt.has_value() || !msql_conn_opt->is_valid()) {
              msql_conn_opt = PMA_MSQL::Connection::connect_msql(
                  (*data->msql_conf_opt)->addr, (*data->msql_conf_opt)->port,
                  (*data->msql_conf_opt)->user, (*data->msql_conf_opt)->pass,
                  (*data->msql_conf_opt)->db);
              if (!msql_conn_opt.has_value() || !msql_conn_opt->ping_check()) {
                PMA_EPrintln(
                    "ERROR: Thread failed to connect with MSQL server!");
                status = "HTTP/1.0 500 Internal Server Error";
                body =
                    "<html><p>500 Internal Server Error</p><p>Problem with "
                    "DB</p></html>";
                goto PMA_RESPONSE_AFTER_SENDING;
              }
            }

            // Check if timed out.
            {
              const auto [err, is_timeout] = PMA_MSQL::has_timeout(
                  msql_conn_opt.value(), data->addr_port_info.client_addr,
                  data->args->timeout_time);
              if (err != PMA_MSQL::Error::SUCCESS) {
                PMA_EPrintln("ERROR: Failed to check timeout msql: {}",
                             PMA_MSQL::error_to_str(err));
                status = "HTTP/1.0 500 Internal Server Error";
                body =
                    "<html><p>500 Internal Server Error</p><p>Problem with "
                    "DB</p></html>";
                goto PMA_RESPONSE_AFTER_SENDING;
              } else if (is_timeout) {
                status = "HTTP/1.0 403 Forbidden";
                body = "<html><p>403 Forbidden</p><p>Timed out</p></html>";
                goto PMA_RESPONSE_AFTER_SENDING;
              }
            }

            const auto [err, port, url] = PMA_MSQL::validate_interactive_client(
                msql_conn_opt.value(),
                data->args->interactive_challenge_timeout,
                form_fields.find("id")->second,
                form_fields.find("answer")->second,
                data->addr_port_info.client_addr, internal_blake3_hash_fn);
            if (err == PMA_MSQL::Error::SUCCESS) {
              PMA_Println("Challenge success from {}:{} port {}",
                          data->addr_port_info.client_addr,
                          data->addr_port_info.remote_port, port);
              PMA_MSQL::remove_fails(msql_conn_opt.value(),
                                     data->addr_port_info.client_addr);
              body = url;
              forward_flags.set(3);
              data->add_cached_allowed(
                  std::format("{}:{}", data->addr_port_info.client_addr,
                              data->addr_port_info.local_port));
            } else {
              PMA_EPrintln(
                  "Warning: Client {}:{} -> {} failed challenge due to {}",
                  data->addr_port_info.client_addr,
                  data->addr_port_info.remote_port,
                  data->addr_port_info.local_port, PMA_MSQL::error_to_str(err));
              if (PMA_MSQL::error_is_client_err(err)) {
                status = "HTTP/1.0 400 Bad Request";
                content_type = "Content-type: text/plain";
                body = "Incorrect";
              } else {
                status = "HTTP/1.0 500 Internal Server Error";
                body =
                    "<html><p>500 Internal Server Error</p><p>Failed to "
                    "validate req</p></html>";
              }
              const auto [err, is_timeout] = PMA_MSQL::increment_fail(
                  msql_conn_opt.value(), data->addr_port_info.client_addr,
                  data->args->fails_max);
              if (is_timeout) {
                PMA_EPrintln("{} timed out", data->addr_port_info.client_addr);
              }
            }
#else
            status = "HTTP/1.0 500 Internal Server Error";
            body =
                "<html><p>500 Internal Server Error</p><p>DB Error</p></html>";
            PMA_EPrintln("ERROR: MSQL disabled but MSQL usage attempted!");
            goto PMA_RESPONSE_AFTER_SENDING;
#endif
          } else {
#ifndef COM_SEODISPARATE_DISABLE_SQLITE
            // Check if timed out.
            {
              const auto [err, is_timeout] = PMA_SQL::has_timeout(
                  sqliteCtx, data->addr_port_info.client_addr);
              if (err != PMA_SQL::ErrorT::SUCCESS) {
                PMA_EPrintln("ERROR: Failed to check timeout sqlite: {}",
                             PMA_SQL::error_t_to_string(err));
                status = "HTTP/1.0 500 Internal Server Error";
                body =
                    "<html><p>500 Internal Server Error</p><p>Problem with "
                    "DB</p></html>";
                goto PMA_RESPONSE_AFTER_SENDING;
              } else if (is_timeout) {
                status = "HTTP/1.0 403 Forbidden";
                body = "<html><p>403 Forbidden</p><p>Timed out</p></html>";
                goto PMA_RESPONSE_AFTER_SENDING;
              }
            }

            const auto [err, msg, port, url] =
                PMA_SQL::verify_interactive_answer(
                    sqliteCtx, form_fields.find("answer")->second,
                    data->addr_port_info.client_addr,
                    form_fields.find("id")->second, internal_blake3_hash_fn,
                    data->args->sqlite_i_challenge_timeout_string);
            if (err != PMA_SQL::ErrorT::SUCCESS) {
              PMA_EPrintln(
                  "Warning: Client {}:{} -> {} failed challenge due to {}, "
                  "{}",
                  data->addr_port_info.client_addr,
                  data->addr_port_info.remote_port,
                  data->addr_port_info.local_port,
                  PMA_SQL::error_t_to_string(err), msg);
              status = "HTTP/1.0 400 Bad Request";
              content_type = "Content-type: text/plain";
              body = "Incorrect";
              const auto [err, is_timeout] = PMA_SQL::increment_fail(
                  sqliteCtx, data->addr_port_info.client_addr,
                  data->args->fails_max);
              if (is_timeout) {
                PMA_EPrintln("{} timed out", data->addr_port_info.client_addr);
              }
            } else {
              PMA_Println("Challenge success from {}:{} port {}",
                          data->addr_port_info.client_addr,
                          data->addr_port_info.remote_port, port);
              body = url;
              // PMA_EPrintln("redirect url is: {}", body);
              forward_flags.set(3);
              PMA_SQL::remove_fails(sqliteCtx,
                                    data->addr_port_info.client_addr);
              data->add_cached_allowed(
                  std::format("{}:{}", data->addr_port_info.client_addr,
                              data->addr_port_info.local_port));
            }
#else
            status = "HTTP/1.0 500 Internal Server Error";
            body =
                "<html><p>500 Internal Server Error</p><p>DB Error</p></html>";
            PMA_EPrintln("ERROR: SQLITE disabled but SQLITE usage attempted!");
            goto PMA_RESPONSE_AFTER_SENDING;
#endif
          }
        } else if (req.url_or_err_msg == data->args->api_url) {
          const auto [err, json_keyvals] =
              PMA_HTTP::parse_simple_json(req.body);
          if (err != PMA_HTTP::ErrorT::SUCCESS) {
            PMA_EPrintln("ERROR: Failed to parse json from client {}!",
                         data->addr_port_info.client_addr);
            status = "HTTP/1.0 500 Internal Server Error";
            body =
                "<html><p>500 Internal Server Error</p><p>Failed to parse "
                "json</p></html>";
          } else if (json_keyvals.find("type") == json_keyvals.end() ||
                     json_keyvals.find("id") == json_keyvals.end() ||
                     (json_keyvals.find("factors") == json_keyvals.end() &&
                      json_keyvals.find("answer") == json_keyvals.end())) {
            PMA_EPrintln("ERROR: Client {} omitted necessary info!",
                         data->addr_port_info.client_addr);
            status = "HTTP/1.0 400 Bad Request";
            body = "<html><p>400 Bad Request</p><p>Missing info</p></html>";
          } else if (data->args->flags.test(4)) {
#ifndef COM_SEODISPARATE_DISABLE_MSQL
            bool ping_ok = false;
            if (!msql_conn_opt.has_value() || !msql_conn_opt->is_valid()) {
              msql_conn_opt = PMA_MSQL::Connection::connect_msql(
                  (*data->msql_conf_opt)->addr, (*data->msql_conf_opt)->port,
                  (*data->msql_conf_opt)->user, (*data->msql_conf_opt)->pass,
                  (*data->msql_conf_opt)->db);
              if (!msql_conn_opt.has_value() || !msql_conn_opt->ping_check()) {
                PMA_EPrintln(
                    "ERROR: Thread failed to connect with MSQL server!");
                status = "HTTP/1.0 500 Internal Server Error";
                body =
                    "<html><p>500 Internal Server Error</p><p>Problem with "
                    "DB</p></html>";
              } else {
                ping_ok = true;
              }
            } else {
              ping_ok = true;
            }
            if (ping_ok) {
              // Check if timed out.
              {
                const auto [err, is_timeout] = PMA_MSQL::has_timeout(
                    msql_conn_opt.value(), data->addr_port_info.client_addr,
                    data->args->timeout_time);
                if (err != PMA_MSQL::Error::SUCCESS) {
                  PMA_EPrintln("ERROR: Failed to check timeout msql: {}",
                               PMA_MSQL::error_to_str(err));
                  status = "HTTP/1.0 500 Internal Server Error";
                  body =
                      "<html><p>500 Internal Server Error</p><p>Problem with "
                      "DB</p></html>";
                  goto PMA_RESPONSE_AFTER_SENDING;
                } else if (is_timeout) {
                  status = "HTTP/1.0 403 Forbidden";
                  body = "<html><p>403 Forbidden</p><p>Timed out</p></html>";
                  goto PMA_RESPONSE_AFTER_SENDING;
                }
              }

              if (json_keyvals.find("type")->second == "factors" &&
                  json_keyvals.find("factors") != json_keyvals.end()) {
                const auto [err, port] = PMA_MSQL::validate_factors_client(
                    msql_conn_opt.value(),
                    data->args->challenge_factors_timeout,
                    json_keyvals.find("id")->second,
                    json_keyvals.find("factors")->second,
                    data->addr_port_info.client_addr, internal_blake3_hash_fn);
                if (err == PMA_MSQL::Error::SUCCESS) {
                  PMA_Println("Challenge success from {}:{} port {}",
                              data->addr_port_info.client_addr,
                              data->addr_port_info.remote_port, port);
                  content_type = "Content-type: text/plain";
                  body = "Correct";
                  PMA_MSQL::remove_fails(msql_conn_opt.value(),
                                         data->addr_port_info.client_addr);
                  data->add_cached_allowed(
                      std::format("{}:{}", data->addr_port_info.client_addr,
                                  data->addr_port_info.local_port));
                } else {
                  PMA_EPrintln(
                      "Warning: Client {}:{} -> {} failed challenge due to {}",
                      data->addr_port_info.client_addr,
                      data->addr_port_info.remote_port,
                      data->addr_port_info.local_port,
                      PMA_MSQL::error_to_str(err));
                  if (PMA_MSQL::error_is_client_err(err)) {
                    status = "HTTP/1.0 400 Bad Request";
                    content_type = "Content-type: text/plain";
                    body = "Incorrect";
                  } else {
                    status = "HTTP/1.0 500 Internal Server Error";
                    body =
                        "<html><p>500 Internal Server Error</p><p>Failed to "
                        "validate req</p></html>";
                  }
                  const auto [err, is_timeout] = PMA_MSQL::increment_fail(
                      msql_conn_opt.value(), data->addr_port_info.client_addr,
                      data->args->fails_max);
                  if (is_timeout) {
                    PMA_EPrintln("{} timed out",
                                 data->addr_port_info.client_addr);
                  }
                }
              } else if (json_keyvals.find("type")->second == "interactive" &&
                         json_keyvals.find("answer") != json_keyvals.end() &&
                         !data->args->flags.test(12)) {
                const auto [err, port, url] =
                    PMA_MSQL::validate_interactive_client(
                        msql_conn_opt.value(),
                        data->args->interactive_challenge_timeout,
                        json_keyvals.find("id")->second,
                        json_keyvals.find("answer")->second,
                        data->addr_port_info.client_addr,
                        internal_blake3_hash_fn);
                if (err == PMA_MSQL::Error::SUCCESS) {
                  PMA_Println("Challenge success from {}:{} port {}",
                              data->addr_port_info.client_addr,
                              data->addr_port_info.remote_port, port);
                  content_type = "Content-type: text/plain";
                  body = "Correct";
                  PMA_MSQL::remove_fails(msql_conn_opt.value(),
                                         data->addr_port_info.client_addr);
                  data->add_cached_allowed(
                      std::format("{}:{}", data->addr_port_info.client_addr,
                                  data->addr_port_info.local_port));
                } else {
                  PMA_EPrintln(
                      "Warning: Client {}:{} -> {} failed challenge due to {}",
                      data->addr_port_info.client_addr,
                      data->addr_port_info.remote_port,
                      data->addr_port_info.local_port,
                      PMA_MSQL::error_to_str(err));
                  if (PMA_MSQL::error_is_client_err(err)) {
                    status = "HTTP/1.0 400 Bad Request";
                    content_type = "Content-type: text/plain";
                    body = "Incorrect";
                  } else {
                    status = "HTTP/1.0 500 Internal Server Error";
                    body =
                        "<html><p>500 Internal Server Error</p><p>Failed to "
                        "validate req</p></html>";
                  }
                  const auto [err, is_timeout] = PMA_MSQL::increment_fail(
                      msql_conn_opt.value(), data->addr_port_info.client_addr,
                      data->args->fails_max);
                  if (is_timeout) {
                    PMA_EPrintln("{} timed out",
                                 data->addr_port_info.client_addr);
                  }
                }
              } else {
                status = "HTTP/1.0 400 Bad Request";
                content_type = "Content-type: text/plain";
                body = "Incorrect";
              }
            }
#else
            status = "HTTP/1.0 500 Internal Server Error";
            body =
                "<html><p>500 Internal Server Error</p><p>DB Error</p></html>";
            PMA_EPrintln("ERROR: MSQL disabled but MSQL usage attempted!");
            goto PMA_RESPONSE_AFTER_SENDING;
#endif
          } else {
#ifndef COM_SEODISPARATE_DISABLE_SQLITE
            // Check if timed out.
            {
              const auto [err, is_timeout] = PMA_SQL::has_timeout(
                  sqliteCtx, data->addr_port_info.client_addr);
              if (err != PMA_SQL::ErrorT::SUCCESS) {
                PMA_EPrintln("ERROR: Failed to check timeout sqlite: {}",
                             PMA_SQL::error_t_to_string(err));
                status = "HTTP/1.0 500 Internal Server Error";
                body =
                    "<html><p>500 Internal Server Error</p><p>Problem with "
                    "DB</p></html>";
                goto PMA_RESPONSE_AFTER_SENDING;
              } else if (is_timeout) {
                status = "HTTP/1.0 403 Forbidden";
                body = "<html><p>403 Forbidden</p><p>Timed out</p></html>";
                goto PMA_RESPONSE_AFTER_SENDING;
              }
            }

            if (json_keyvals.find("type")->second == "factors" &&
                json_keyvals.find("factors") != json_keyvals.end()) {
              const auto [err, msg, port] = PMA_SQL::verify_factors_answer(
                  sqliteCtx, json_keyvals.find("factors")->second,
                  data->addr_port_info.client_addr,
                  json_keyvals.find("id")->second, internal_blake3_hash_fn,
                  data->args->sqlite_challenge_timeout_string);
              if (err != PMA_SQL::ErrorT::SUCCESS) {
                PMA_EPrintln(
                    "Warning: Client {}:{} -> {} failed challenge due to {}, "
                    "{}",
                    data->addr_port_info.client_addr,
                    data->addr_port_info.remote_port,
                    data->addr_port_info.local_port,
                    PMA_SQL::error_t_to_string(err), msg);
                status = "HTTP/1.0 400 Bad Request";
                content_type = "Content-type: text/plain";
                body = "Incorrect";
                const auto [err, is_timeout] = PMA_SQL::increment_fail(
                    sqliteCtx, data->addr_port_info.client_addr,
                    data->args->fails_max);
                if (is_timeout) {
                  PMA_EPrintln("{} timed out",
                               data->addr_port_info.client_addr);
                }
              } else {
                PMA_Println("Challenge success from {}:{} port {}",
                            data->addr_port_info.client_addr,
                            data->addr_port_info.remote_port, port);
                content_type = "Content-type: text/plain";
                body = "Correct";
                PMA_SQL::remove_fails(sqliteCtx,
                                      data->addr_port_info.client_addr);
                data->add_cached_allowed(
                    std::format("{}:{}", data->addr_port_info.client_addr,
                                data->addr_port_info.local_port));
              }
            } else if (json_keyvals.find("type")->second == "interactive" &&
                       json_keyvals.find("answer") != json_keyvals.end()) {
              const auto [err, msg, port, url] =
                  PMA_SQL::verify_interactive_answer(
                      sqliteCtx, json_keyvals.find("answer")->second,
                      data->addr_port_info.client_addr,
                      json_keyvals.find("id")->second, internal_blake3_hash_fn,
                      data->args->sqlite_i_challenge_timeout_string);
              if (err != PMA_SQL::ErrorT::SUCCESS) {
                PMA_EPrintln(
                    "Warning: Client {}:{} -> {} failed challenge due to {}, "
                    "{}",
                    data->addr_port_info.client_addr,
                    data->addr_port_info.remote_port,
                    data->addr_port_info.local_port,
                    PMA_SQL::error_t_to_string(err), msg);
                status = "HTTP/1.0 400 Bad Request";
                content_type = "Content-type: text/plain";
                body = "Incorrect";
                const auto [err, is_timeout] = PMA_SQL::increment_fail(
                    sqliteCtx, data->addr_port_info.client_addr,
                    data->args->fails_max);
                if (is_timeout) {
                  PMA_EPrintln("{} timed out",
                               data->addr_port_info.client_addr);
                }
              } else {
                PMA_Println("Challenge success from {}:{} port {}",
                            data->addr_port_info.client_addr,
                            data->addr_port_info.remote_port, port);
                content_type = "Content-type: text/plain";
                body = "Correct";
                PMA_SQL::remove_fails(sqliteCtx,
                                      data->addr_port_info.client_addr);
                data->add_cached_allowed(
                    std::format("{}:{}", data->addr_port_info.client_addr,
                                data->addr_port_info.local_port));
              }
            } else {
              status = "HTTP/1.0 400 Bad Request";
              content_type = "Content-type: text/plain";
              body = "Incorrect";
            }
#else
            status = "HTTP/1.0 500 Internal Server Error";
            body =
                "<html><p>500 Internal Server Error</p><p>DB Error</p></html>";
            PMA_EPrintln("ERROR: SQLITE disabled but SQLITE usage attempted!");
            goto PMA_RESPONSE_AFTER_SENDING;
#endif
          }
        } else if (req.url_or_err_msg == data->args->js_factors_url) {
          if (auto id_iter = req.queries.find("id");
              id_iter != req.queries.end()) {
            if (data->args->flags.test(4)) {
#ifndef COM_SEODISPARATE_DISABLE_MSQL
              bool ping_ok = false;
              if (!msql_conn_opt.has_value() || !msql_conn_opt->is_valid()) {
                msql_conn_opt = PMA_MSQL::Connection::connect_msql(
                    (*data->msql_conf_opt)->addr, (*data->msql_conf_opt)->port,
                    (*data->msql_conf_opt)->user, (*data->msql_conf_opt)->pass,
                    (*data->msql_conf_opt)->db);
                if (!msql_conn_opt.has_value() ||
                    !msql_conn_opt->ping_check()) {
                  PMA_EPrintln(
                      "ERROR: Thread failed to connect with MSQL server!");
                  status = "HTTP/1.0 500 Internal Server Error";
                  body =
                      "<html><p>500 Internal Server Error</p><p>Problem with "
                      "DB</p></html>";
                } else {
                  ping_ok = true;
                }
              } else {
                ping_ok = true;
              }
              if (ping_ok) {
                // Check if timed out.
                {
                  const auto [err, is_timeout] = PMA_MSQL::has_timeout(
                      msql_conn_opt.value(), data->addr_port_info.client_addr,
                      data->args->timeout_time);
                  if (err != PMA_MSQL::Error::SUCCESS) {
                    PMA_EPrintln("ERROR: Failed to check timeout msql: {}",
                                 PMA_MSQL::error_to_str(err));
                    status = "HTTP/1.0 500 Internal Server Error";
                    body =
                        "<html><p>500 Internal Server Error</p><p>Problem with "
                        "DB</p></html>";
                    goto PMA_RESPONSE_AFTER_SENDING;
                  } else if (is_timeout) {
                    status = "HTTP/1.0 403 Forbidden";
                    body = "<html><p>403 Forbidden</p><p>Timed out</p></html>";
                    goto PMA_RESPONSE_AFTER_SENDING;
                  }
                }

                const auto [itp_err, port] = PMA_MSQL::get_id_to_port_port(
                    msql_conn_opt.value(), id_iter->second,
                    ID_TO_PORT_TIMEOUT_MINS);
                if (itp_err == PMA_MSQL::Error::SUCCESS) {
                  const auto [cf_err, chall, hashed_id] =
                      PMA_MSQL::set_challenge_factor(
                          msql_conn_opt.value(),
                          data->addr_port_info.client_addr, port,
                          data->args->factors,
                          data->args->challenge_factors_timeout,
                          internal_blake3_hash_fn);
                  if (cf_err == PMA_MSQL::Error::SUCCESS) {
                    PMA_Println("Requested challenge from {}:{} -> {}",
                                data->addr_port_info.client_addr,
                                data->addr_port_info.remote_port,
                                data->addr_port_info.local_port);
                    body = JS_FACTORS_WORKER;
                    PMA_HELPER::str_replace_all(body, "{API_URL}",
                                                data->args->api_url);
                    PMA_HELPER::str_replace_all(body, "{LARGE_NUMBER}", chall);
                    PMA_HELPER::str_replace_all(body, "{UUID}", hashed_id);
                    content_type = "Content-type: text/javascript";
                  } else {
                    if (PMA_MSQL::error_is_client_err(cf_err)) {
                      status = "HTTP/1.0 400 Bad Request";
                      body =
                          "<html><p>400 Bad Request</p><p>(Failed setup "
                          "challenge)</p></html>";
                    } else {
                      status = "HTTP/1.0 500 Internal Server Error";
                      body =
                          "<html><p>500 Internal Server Error</p><p>Failed "
                          "to set up challenge</p></html>";
                    }
                  }
                } else {
                  if (PMA_MSQL::error_is_client_err(itp_err)) {
                    PMA_EPrintln(
                        "WARNING: Bad request from client {}:{} -> {} due to "
                        "{}",
                        data->addr_port_info.client_addr,
                        data->addr_port_info.remote_port,
                        data->addr_port_info.local_port,
                        PMA_MSQL::error_to_str(itp_err));
                    status = "HTTP/1.0 400 Bad Request";
                    body = "<html><p>400 Bad Request</p><p>(No id)</p></html>";
                  } else {
                    PMA_EPrintln(
                        "WARNING: handling client {}:{} -> {} due to {}",
                        data->addr_port_info.client_addr,
                        data->addr_port_info.remote_port,
                        data->addr_port_info.local_port,
                        PMA_MSQL::error_to_str(itp_err));
                    status = "HTTP/1.0 500 Internal Server Error";
                    body =
                        "<html><p>500 Internal Server Error</p><p>Failed to "
                        "set up challenge</p></html>";
                  }
                }
              }
#else
              status = "HTTP/1.0 500 Internal Server Error";
              body =
                  "<html><p>500 Internal Server Error</p><p>DB "
                  "Error</p></html>";
              PMA_EPrintln("ERROR: MSQL disabled but MSQL usage attempted!");
              goto PMA_RESPONSE_AFTER_SENDING;
#endif
            } else {
#ifndef COM_SEODISPARATE_DISABLE_SQLITE
              // Check if timed out.
              {
                const auto [err, is_timeout] = PMA_SQL::has_timeout(
                    sqliteCtx, data->addr_port_info.client_addr);
                if (err != PMA_SQL::ErrorT::SUCCESS) {
                  PMA_EPrintln("ERROR: Failed to check timeout sqlite: {}",
                               PMA_SQL::error_t_to_string(err));
                  status = "HTTP/1.0 500 Internal Server Error";
                  body =
                      "<html><p>500 Internal Server Error</p><p>Problem with "
                      "DB</p></html>";
                  goto PMA_RESPONSE_AFTER_SENDING;
                } else if (is_timeout) {
                  status = "HTTP/1.0 403 Forbidden";
                  body = "<html><p>403 Forbidden</p><p>Timed out</p></html>";
                  goto PMA_RESPONSE_AFTER_SENDING;
                }
              }

              const auto [err, msg_or_chal, answ, id] =
                  PMA_SQL::generate_challenge(
                      sqliteCtx, data->args->factors,
                      data->addr_port_info.client_addr, id_iter->second,
                      internal_blake3_hash_fn,
                      data->args->sqlite_challenge_timeout_string);
              if (err != PMA_SQL::ErrorT::SUCCESS) {
                PMA_EPrintln(
                    "ERROR: Failed to prepare challenge for client {}: {}, "
                    "{}",
                    data->addr_port_info.client_addr,
                    PMA_SQL::error_t_to_string(err), msg_or_chal);
                status = "HTTP/1.0 500 Internal Server Error";
                body =
                    "<html><p>500 Internal Server Error</p><p>Failed to "
                    "prepare challenge</p></html>";
              } else {
                PMA_Println("Requested challenge from {}:{} -> {}",
                            data->addr_port_info.client_addr,
                            data->addr_port_info.remote_port,
                            data->addr_port_info.local_port);
                body = JS_FACTORS_WORKER;
                PMA_HELPER::str_replace_all(body, "{API_URL}",
                                            data->args->api_url);
                PMA_HELPER::str_replace_all(body, "{LARGE_NUMBER}",
                                            msg_or_chal);
                PMA_HELPER::str_replace_all(body, "{UUID}", id);
                content_type = "Content-type: text/javascript";
              }
#else
              status = "HTTP/1.0 500 Internal Server Error";
              body =
                  "<html><p>500 Internal Server Error</p><p>DB "
                  "Error</p></html>";
              PMA_EPrintln(
                  "ERROR: SQLITE disabled but SQLITE usage attempted!");
              goto PMA_RESPONSE_AFTER_SENDING;
#endif
            }
          } else {
            status = "HTTP/1.0 400 Bad Request";
            body = "<html><p>400 Bad Request</p><p>(No id)</p></html>";
          }
        } else if (data->args->flags.test(4)) {
#ifndef COM_SEODISPARATE_DISABLE_MSQL
          if (data->is_cached_allowed(
                  std::format("{}:{}", data->addr_port_info.client_addr,
                              data->addr_port_info.local_port))) {
            if (data->args->flags.test(5)) {
#ifndef COM_SEODISPARATE_DISABLE_LIBCURL
              do_curl_forwarding(data, req, forward_flags);
#else
              status = "HTTP/1.0 500 Internal Server Error";
              body =
                  "<html><p>500 Internal Server Error</p><p>libcurl "
                  "disabled</p></html>";
#endif
            } else {
              do_ipv4_socket_forwarding(data, forward_flags, req);
            }
            goto PMA_RESPONSE_AFTER_SENDING;
          }

          bool ping_ok = false;
          if (!msql_conn_opt.has_value() || !msql_conn_opt->is_valid()) {
            msql_conn_opt = PMA_MSQL::Connection::connect_msql(
                (*data->msql_conf_opt)->addr, (*data->msql_conf_opt)->port,
                (*data->msql_conf_opt)->user, (*data->msql_conf_opt)->pass,
                (*data->msql_conf_opt)->db);
            if (!msql_conn_opt.has_value() || !msql_conn_opt->ping_check()) {
              PMA_EPrintln("ERROR: Thread failed to connect with MSQL server!");
              status = "HTTP/1.0 500 Internal Server Error";
              body =
                  "<html><p>500 Internal Server Error</p><p>Problem with "
                  "DB</p></html>";
            } else {
              ping_ok = true;
            }
          } else {
            ping_ok = true;
          }

          if (ping_ok) {
            // Check first if timed out.
            {
              const auto [err, is_timeout] = PMA_MSQL::has_timeout(
                  msql_conn_opt.value(), data->addr_port_info.client_addr,
                  data->args->timeout_time);
              if (err != PMA_MSQL::Error::SUCCESS) {
                PMA_EPrintln("ERROR: Failed to check timeout msql: {}",
                             PMA_MSQL::error_to_str(err));
                status = "HTTP/1.0 500 Internal Server Error";
                body =
                    "<html><p>500 Internal Server Error</p><p>Problem with "
                    "DB</p></html>";
                goto PMA_RESPONSE_AFTER_SENDING;
              } else if (is_timeout) {
                status = "HTTP/1.0 403 Forbidden";
                body = "<html><p>403 Forbidden</p><p>Timed out</p></html>";
                goto PMA_RESPONSE_AFTER_SENDING;
              }
            }

            // Check db if already allowed.
            PMA_MSQL::Error is_allowed_e = PMA_MSQL::client_is_allowed(
                msql_conn_opt.value(), data->addr_port_info.client_addr,
                data->addr_port_info.local_port, data->args->allowed_timeout);
            if (is_allowed_e == PMA_MSQL::Error::SUCCESS) {
              data->add_cached_allowed(
                  std::format("{}:{}", data->addr_port_info.client_addr,
                              data->addr_port_info.local_port));
              if (data->args->flags.test(5)) {
#ifndef COM_SEODISPARATE_DISABLE_LIBCURL
                do_curl_forwarding(data, req, forward_flags);
#else
                status = "HTTP/1.0 500 Internal Server Error";
                body =
                    "<html><p>500 Internal Server Error</p><p>libcurl "
                    "disabled</p></html>";
#endif
              } else {
                do_ipv4_socket_forwarding(data, forward_flags, req);
              }
              goto PMA_RESPONSE_AFTER_SENDING;
            } else if (is_allowed_e == PMA_MSQL::Error::EMPTY_QUERY_RESULT) {
              if (req.full_url == "/favicon.ico") {
                status = "HTTP/1.0 404 Not Found";
                body = "<html><p>404 Not Found</p></html>";
                goto PMA_RESPONSE_AFTER_SENDING;
              }
              uint64_t challenge_type = 0;
              if (!data->args->flags.test(10) && !data->args->flags.test(11)) {
                challenge_type = PMA_HELPER::rand_uint64_t() % 2;
              }
              const auto [err_t, i_count] = PMA_MSQL::has_interactive_challenge(
                  msql_conn_opt.value(), data->addr_port_info.client_addr,
                  data->addr_port_info.local_port,
                  data->args->interactive_challenge_timeout);
              if (err_t == PMA_MSQL::Error::SUCCESS) {
                if (i_count >= data->args->max_interactive_challenges) {
                  status = "HTTP/1.0 400 Bad Request";
                  body =
                      "<html><p>400 Bad Request: Too Many Challenges For "
                      "Client, Try Again Later</p></html>";
                  goto PMA_RESPONSE_AFTER_SENDING;
                } else if (i_count != 0) {
                  // PMA_EPrintln("DEBUG has interactive challenge");
                  challenge_type = 1;
                }
              }

              if (data->args->flags.test(10)) {
                // Only factors challenge
                challenge_type = 0;
              } else if (data->args->flags.test(11)) {
                // Only interactive challenge
                challenge_type = 1;
              }

              if (challenge_type == 0) {
                const auto [err, id] = PMA_MSQL::init_id_to_port(
                    msql_conn_opt.value(), data->addr_port_info.local_port,
                    ID_TO_PORT_TIMEOUT_MINS, internal_blake3_hash_fn);
                if (err == PMA_MSQL::Error::SUCCESS) {
                  body = HTML_BODY_FACTORS;
                  PMA_HELPER::str_replace_all(
                      body, "{JS_FACTORS_URL}",
                      std::format("{}?id={}", data->args->js_factors_url, id));
                } else {
                  PMA_EPrintln(
                      "ERROR: Failed to init id-to-port for client {}! {}",
                      data->addr_port_info.client_addr,
                      PMA_MSQL::error_to_str(err));
                  if (PMA_MSQL::error_is_client_err(err)) {
                    status = "HTTP/1.0 400 Bad Request";
                    body = "<html><p>400 Bad Request</p></html>";
                  } else {
                    status = "HTTP/1.0 500 Internal Server Error";
                    body =
                        "<html><p>500 Internal Server Error</p><p>Failed "
                        "prepare for client</p></html>";
                  }
                }
              } else if (challenge_type == 1) {
                std::bitset<32> interactive_challenge_flags;
                if (data->args->flags.test(12)) {
                  interactive_challenge_flags.set(0);
                }
                if (data->args->flags.test(14)) {
                  interactive_challenge_flags.set(1);
                }
                if (data->args->flags.test(15)) {
                  interactive_challenge_flags.set(2);
                }
                auto [err, html, id] = PMA_MSQL::set_interactive_challenge(
                    msql_conn_opt.value(), data->addr_port_info.client_addr,
                    data->addr_port_info.local_port,
                    data->args->interactive_challenge_timeout,
                    interactive_challenge_flags.test(0) ? req.full_url
                                                        : std::string{},
                    interactive_challenge_flags, internal_blake3_hash_fn);

                if (err == PMA_MSQL::Error::SUCCESS) {
                  body = std::move(html);
                  PMA_HELPER::str_replace_all(body, "{REST_API_URL}",
                                              data->args->rest_api_url);
                  PMA_HELPER::str_replace_all(body, "{API_URL}",
                                              data->args->api_url);
                } else {
                  PMA_EPrintln(
                      "ERROR: Failed to set up interactive challenge for "
                      "client {}! {}",
                      data->addr_port_info.client_addr,
                      PMA_MSQL::error_to_str(err));
                  if (PMA_MSQL::error_is_client_err(err)) {
                    status = "HTTP/1.0 400 Bad Request";
                    body = "<html><p>400 Bad Request</p></html>";
                  } else {
                    status = "HTTP/1.0 500 Internal Server Error";
                    body =
                        "<html><p>500 Internal Server Error</p><p>Failed "
                        "prepare for client</p></html>";
                  }
                }
              } else {
                status = "HTTP/1.0 500 Internal Server Error";
                body =
                    "<html><p>500 Internal Server Error</p><p>Failed "
                    "prepare for client challenge type</p></html>";
              }
            } else {
              PMA_EPrintln("ERROR: Failed to check if client {} is allowed: {}",
                           data->addr_port_info.client_addr,
                           PMA_MSQL::error_to_str(is_allowed_e));
              if (PMA_MSQL::error_is_client_err(is_allowed_e)) {
                status = "HTTP/1.0 400 Bad Request";
                body = "<html><p>400 Bad Request</p></html>";
              } else {
                status = "HTTP/1.0 500 Internal Server Error";
                body =
                    "<html><p>500 Internal Server Error</p><p>Failed to "
                    "check client</p></html>";
              }
            }
          }
#else
          status = "HTTP/1.0 500 Internal Server Error";
          body = "<html><p>500 Internal Server Error</p><p>DB Error</p></html>";
          PMA_EPrintln("ERROR: MSQL disabled but MSQL usage attempted!");
          goto PMA_RESPONSE_AFTER_SENDING;
#endif
        } else {
#ifndef COM_SEODISPARATE_DISABLE_SQLITE
          if (data->is_cached_allowed(
                  std::format("{}:{}", data->addr_port_info.client_addr,
                              data->addr_port_info.local_port))) {
            if (data->args->flags.test(5)) {
#ifndef COM_SEODISPARATE_DISABLE_LIBCURL
              do_curl_forwarding(data, req, forward_flags);
#else
              status = "HTTP/1.0 500 Internal Server Error";
              body =
                  "<html><p>500 Internal Server Error</p><p>libcurl "
                  "disabled</p></html>";
#endif
            } else {
              do_ipv4_socket_forwarding(data, forward_flags, req);
            }
            goto PMA_RESPONSE_AFTER_SENDING;
          }

          // Check first if timed out.
          {
            const auto [err, is_timeout] = PMA_SQL::has_timeout(
                sqliteCtx, data->addr_port_info.client_addr);
            if (err != PMA_SQL::ErrorT::SUCCESS) {
              PMA_EPrintln("ERROR: Failed to check timeout sqlite: {}",
                           PMA_SQL::error_t_to_string(err));
              status = "HTTP/1.0 500 Internal Server Error";
              body =
                  "<html><p>500 Internal Server Error</p><p>Problem with "
                  "DB</p></html>";
              goto PMA_RESPONSE_AFTER_SENDING;
            } else if (is_timeout) {
              status = "HTTP/1.0 403 Forbidden";
              body = "<html><p>403 Forbidden</p><p>Timed out</p></html>";
              goto PMA_RESPONSE_AFTER_SENDING;
            }
          }

          // Check db if already allowed.
          const auto [err, msg, is_allowed] = PMA_SQL::is_allowed_ip_port(
              sqliteCtx, data->addr_port_info.client_addr,
              data->addr_port_info.local_port,
              data->args->sqlite_allowed_timeout_string);
          if (err != PMA_SQL::ErrorT::SUCCESS || !is_allowed) {
            if (req.full_url == "/favicon.ico") {
              status = "HTTP/1.0 404 Not Found";
              body = "<html><p>404 Not Found</p></html>";
              goto PMA_RESPONSE_AFTER_SENDING;
            }
            uint64_t challenge_type = 0;
            if (!data->args->flags.test(10) && !data->args->flags.test(11)) {
              challenge_type = PMA_HELPER::rand_uint64_t() % 2;
            }
            const auto [err, i_count] = PMA_SQL::has_interactive_challenge(
                sqliteCtx, data->addr_port_info.client_addr,
                data->addr_port_info.local_port,
                data->args->sqlite_i_challenge_timeout_string);
            if (err == PMA_SQL::ErrorT::SUCCESS) {
              if (i_count >= data->args->max_interactive_challenges) {
                status = "HTTP/1.0 400 Bad Request";
                body =
                    "<html><p>400 Bad Request: Too Many Challenges For Client, "
                    "Try Again Later</p></html>";
                goto PMA_RESPONSE_AFTER_SENDING;
              } else if (i_count != 0) {
                // PMA_EPrintln("DEBUG has interactive challenge");
                challenge_type = 1;
              }
            }

            if (data->args->flags.test(10)) {
              // Only factors challenge
              challenge_type = 0;
            } else if (data->args->flags.test(11)) {
              // Only interactive challenge
              challenge_type = 1;
            }

            if (challenge_type == 0) {
              const auto [err, msg, id] = PMA_SQL::init_id_to_port(
                  sqliteCtx, data->addr_port_info.local_port,
                  internal_blake3_hash_fn);
              body = HTML_BODY_FACTORS;
              PMA_HELPER::str_replace_all(
                  body, "{JS_FACTORS_URL}",
                  std::format("{}?id={}", data->args->js_factors_url, id));
            } else if (challenge_type == 1) {
              std::bitset<32> interactive_challenge_flags;
              if (data->args->flags.test(12)) {
                interactive_challenge_flags.set(0);
              }
              if (data->args->flags.test(14)) {
                interactive_challenge_flags.set(1);
              }
              if (data->args->flags.test(15)) {
                interactive_challenge_flags.set(2);
              }
              auto [err, html, id] = PMA_SQL::generate_interactive_challenge(
                  sqliteCtx, data->addr_port_info.client_addr,
                  data->addr_port_info.local_port,
                  interactive_challenge_flags.test(0) ? req.full_url
                                                      : std::string{},
                  interactive_challenge_flags, internal_blake3_hash_fn);

              if (err == PMA_SQL::ErrorT::SUCCESS) {
                body = std::move(html);
                PMA_HELPER::str_replace_all(body, "{REST_API_URL}",
                                            data->args->rest_api_url);
                PMA_HELPER::str_replace_all(body, "{API_URL}",
                                            data->args->api_url);
              } else {
                PMA_EPrintln(
                    "ERROR: Failed to set up interactive challenge for "
                    "client {}! {}",
                    data->addr_port_info.client_addr,
                    PMA_SQL::error_t_to_string(err));
                status = "HTTP/1.0 500 Internal Server Error";
                body =
                    "<html><p>500 Internal Server Error</p><p>Failed "
                    "prepare for client</p></html>";
              }
            } else {
              status = "HTTP/1.0 500 Internal Server Error";
              body =
                  "<html><p>500 Internal Server Error</p><p>Failed "
                  "prepare for client challenge type</p></html>";
            }
          } else {
            data->add_cached_allowed(
                std::format("{}:{}", data->addr_port_info.client_addr,
                            data->addr_port_info.local_port));

            if (data->args->flags.test(5)) {
#ifndef COM_SEODISPARATE_DISABLE_LIBCURL
              do_curl_forwarding(data, req, forward_flags);
#else
              status = "HTTP/1.0 500 Internal Server Error";
              body =
                  "<html><p>500 Internal Server Error</p><p>libcurl "
                  "disabled</p></html>";
#endif
            } else {
              do_ipv4_socket_forwarding(data, forward_flags, req);
            }
            goto PMA_RESPONSE_AFTER_SENDING;
          }
#else
          status = "HTTP/1.0 500 Internal Server Error";
          body = "<html><p>500 Internal Server Error</p><p>DB Error</p></html>";
          PMA_EPrintln("ERROR: SQLITE disabled but SQLITE usage attempted!");
          goto PMA_RESPONSE_AFTER_SENDING;
#endif
        }

      PMA_RESPONSE_AFTER_SENDING:
        if (forward_flags.test(3)) {
          std::string full = "HTTP/1.1 302 Found\r\n";
          full.append(std::format("Location: {}\r\n", body));
          full.append("Content-Type: text/html; charset=UTF-8\r\n");
          full.append("Content-Length: 0\r\n\r\n");

          ssize_t write_ret = write(data->conn_fd, full.data(), full.size());
          if (write_ret != static_cast<ssize_t>(full.size())) {
            if (write_ret > 0) {
              data->addr_port_info.remaining_buffer =
                  full.substr(static_cast<size_t>(write_ret));
            } else {
              PMA_EPrintln(
                  "ERROR: Failed to send response to client {} (write_ret {})!",
                  data->addr_port_info.client_addr, write_ret);
              break;
            }
          } else if (write_ret == -1) {
            PMA_EPrintln("ERROR: Failed to write to client {}, errno {}!",
                         data->addr_port_info.client_addr, errno);
            break;
          } else {
            // Success
            // PMA_EPrintln("NOTICE: Connection closed due to success! {}: {}",
            //             data->dest_conn_fd, req.full_url);
          }
        } else if (!forward_flags.test(2)) {
          std::string full;
          if (forward_flags.test(0) && !data->args->flags.test(5)) {
            std::string ending;
            if (!body.ends_with("0\r\n\r\n")) {
              ending = "0\r\n\r\n";
            }
            full = std::format("{}\r\n{}\r\n\r\n{}{}", status, content_type,
                               body, ending);
          } else {
            full = std::format("{}\r\n{}\r\nContent-Length: {}\r\n\r\n{}",
                               status, content_type, body.size(), body);
          }
          ssize_t write_ret = write(data->conn_fd, full.data(), full.size());
          if (write_ret != static_cast<ssize_t>(full.size())) {
            if (write_ret > 0) {
              data->addr_port_info.remaining_buffer =
                  full.substr(static_cast<size_t>(write_ret));
            } else {
              PMA_EPrintln(
                  "ERROR: Failed to send response to client {} (write_ret {})!",
                  data->addr_port_info.client_addr, write_ret);
              break;
            }
          } else if (write_ret == -1) {
            PMA_EPrintln("ERROR: Failed to write to client {}, errno {}!",
                         data->addr_port_info.client_addr, errno);
            break;
          } else {
            // Success
            // PMA_EPrintln("NOTICE: Connection closed due to success! {}: {}",
            //             data->dest_conn_fd, req.full_url);
          }
        }
      } else {
        PMA_EPrintln("ERROR {}: {}", PMA_HTTP::error_t_to_str(req.error_enum),
                     req.url_or_err_msg);
        break;
      }
    } else if (read_ret == 0) {
#ifndef NDEBUG
      PMA_Println("EOF From client {}:{} -> {}, closing...",
                  data->addr_port_info.client_addr,
                  data->addr_port_info.remote_port,
                  data->addr_port_info.local_port);
#endif
      break;
    }
  }  // while ticks < timeout ticks

  if (data->addr_port_info.ticks >= THREAD_TIMEOUT_TICKS) {
#ifndef NDEBUG
    PMA_Println("Timed out connection from {}:{} on port {}",
                data->addr_port_info.client_addr,
                data->addr_port_info.remote_port,
                data->addr_port_info.local_port);
#endif
  }
}

void thread_cleanup_fn(void *ud) {
  ThreadData *data = reinterpret_cast<ThreadData *>(ud);
  if (data->conn_fd > 0) {
    close(data->conn_fd);
  }
  if (data->dest_conn_fd > 0) {
    close(data->dest_conn_fd);
  }
  delete data;
}

void periodic_db_cleanup_fn(const PMA_ARGS::Args *args,
                            std::condition_variable *cv, std::mutex *m) {
  const auto cleanup_interval =
      std::chrono::minutes(args->periodic_cleanup_interval);
  while (!interrupt_received) {
#ifndef NDEBUG
    PMA_EPrintln("Cleanup db iteration, sleep...");
#endif
    std::unique_lock lock(*m);
    cv->wait_for(lock, cleanup_interval);
#ifndef NDEBUG
    PMA_EPrintln("Cleanup db thread woke up...");
#endif

    // Don't need the mutex for anything other than using the
    // condition_variable.
    lock.unlock();

    if (args->flags.test(4)) {
#ifndef COM_SEODISPARATE_DISABLE_MSQL
      auto msql_conf_opt = PMA_MSQL::parse_conf_file(args->mysql_conf_path);
      if (!msql_conf_opt.has_value()) {
        PMA_EPrintln("ERROR: Cleanup db failed to get MSQL config!");
        continue;
      }
      auto msql_conn_opt = PMA_MSQL::Connection::connect_msql(
          msql_conf_opt->addr, msql_conf_opt->port, msql_conf_opt->user,
          msql_conf_opt->pass, msql_conf_opt->db);
      if (!msql_conn_opt.has_value()) {
        PMA_EPrintln("ERROR: Cleanup db failed to get MSQL Connection!");
        continue;
      }

      auto ret = PMA_MSQL::cleanup_db(
          msql_conn_opt.value(), args->challenge_factors_timeout,
          args->interactive_challenge_timeout, args->allowed_timeout,
          ID_TO_PORT_TIMEOUT_MINS, args->timeout_time);
      if (ret != PMA_MSQL::Error::SUCCESS) {
        PMA_EPrintln("ERROR: Cleanup db failed: {}",
                     PMA_MSQL::error_to_str(ret));
      }
#else
      PMA_EPrintln("ERROR: MSQL disabled but MSQL usage attempted!");
#endif
    } else {
#ifndef COM_SEODISPARATE_DISABLE_SQLITE
      auto [sqliteCtx, err, msg] = PMA_SQL::init_sqlite(args->sqlite_path);
      if (err != PMA_SQL::ErrorT::SUCCESS) {
        PMA_EPrintln("ERROR: Cleanup db failed to get sqlite ctx: {}: {}",
                     PMA_SQL::error_t_to_string(err), msg);
        continue;
      }

      auto ret = PMA_SQL::cleanup_db(sqliteCtx, ID_TO_PORT_TIMEOUT_MINS,
                                     args->challenge_factors_timeout,
                                     args->interactive_challenge_timeout,
                                     args->timeout_time, args->allowed_timeout);
      if (ret != PMA_SQL::ErrorT::SUCCESS) {
        PMA_EPrintln("ERROR: Cleanup db sqlite failed: {}",
                     PMA_SQL::error_t_to_string(ret));
      }
#else
      PMA_EPrintln("ERROR: SQLITE disabled but SQLITE usage attempted!");
#endif
    }
  }

#ifndef NDEBUG
  PMA_EPrintln("End of cleanup db thread fn.");
#endif
}

void periodic_cache_allow_cleanup_fn(
    const PMA_ARGS::Args *args, std::condition_variable *cv, std::mutex *m,
    std::shared_mutex *sm,
    std::unordered_map<std::string,
                       std::chrono::time_point<std::chrono::steady_clock> >
        *cached_allow) {
  while (!interrupt_received) {
#ifndef NDEBUG
    PMA_EPrintln("Cleanup cache-allow iteration, sleep...");
#endif
    std::unique_lock lock(*m);
    cv->wait_for(lock, args->cached_allow_cleanup_interval);
#ifndef NDEBUG
    PMA_EPrintln("Cleanup cache-allow thread woke up...");
#endif

    // Don't need the mutex for anything other than using the
    // condition_variable.
    lock.unlock();

    // Get a unique_lock for the "cached_allow" map to clear it safely.
    std::unique_lock cache_allow_lock(*sm);
    cached_allow->clear();
  }

#ifndef NDEBUG
  PMA_EPrintln("End of cleanup cache-allow thread fn.");
#endif
}

int main(int argc, char **argv) {
  const PMA_ARGS::Args args(argc, argv);

  if (args.flags.test(2)) {
    PMA_EPrintln("ERROR: Failed to parse args!");
    return 3;
  } else if (args.flags.test(13)) {
    return 0;
  } else if (args.flags.test(8)) {
    test_raylib();
    return 0;
  } else if (args.flags.test(9)) {
    global_initialize_i_challenge();
    i_challenge_debug_quick_print();
    global_cleanup_i_challenge();
    return 0;
  }

#ifndef COM_SEODISPARATE_DISABLE_MSQL
  std::optional<PMA_MSQL::Conf> msql_conf_opt;
  std::optional<PMA_MSQL::Connection> msql_conn_opt;
#endif
  if (args.flags.test(4)) {
#ifndef COM_SEODISPARATE_DISABLE_MSQL
    msql_conf_opt = PMA_MSQL::parse_conf_file(args.mysql_conf_path);
    if (!msql_conf_opt.has_value()) {
      PMA_EPrintln("ERROR: Failed to get MSQL opts for connection!");
      return 5;
    }
    msql_conn_opt = PMA_MSQL::Connection::connect_msql(
        msql_conf_opt->addr, msql_conf_opt->port, msql_conf_opt->user,
        msql_conf_opt->pass, msql_conf_opt->db);
    if (!msql_conn_opt.has_value() || !msql_conn_opt->ping_check()) {
      PMA_EPrintln("ERROR: Failed to connect to MSQL!");
      return 6;
    }

    PMA_MSQL::init_db(msql_conn_opt.value());
#else
    PMA_EPrintln("ERROR: MSQL disabled but MSQL usage attempted!");
    return 8;
#endif
  } else {
#ifndef COM_SEODISPARATE_DISABLE_SQLITE
    auto [ctx, err, errmsg] = PMA_SQL::init_sqlite(args.sqlite_path);
    if (err != PMA_SQL::ErrorT::SUCCESS) {
      PMA_EPrintln("ERROR: Failed to init sqlite: {}: {}",
                   PMA_SQL::error_t_to_string(err), errmsg);
      return 7;
    }
#else
    PMA_EPrintln("ERROR: SQLITE disabled but SQLITE usage attempted!");
    return 9;
#endif
  }

#ifndef COM_SEODISPARATE_DISABLE_LIBCURL
  curl_global_init(CURL_GLOBAL_SSL);

  GenericCleanup<void *> generic_cleanup_curl(
      nullptr, [](void *) { curl_global_cleanup(); });
#endif

  global_initialize_i_challenge();
  GenericCleanup<void *> generic_cleanup_i_challenge(
      nullptr, [](void *) { global_cleanup_i_challenge(); });

  PMA_HELPER::MimeTypes mime_types{};

  // Mapping is a socket-fd to AddrPortInfo
  std::unordered_map<int, AddrPortInfo> sockets;
  GenericCleanup<std::unordered_map<int, AddrPortInfo> *> cleanup_sockets(
      &sockets, [](std::unordered_map<int, AddrPortInfo> **s) {
        PMA_Println("Cleaning up sockets...");
        for (auto iter = (*s)->begin(); iter != (*s)->end(); ++iter) {
          if (iter->first >= 0) {
            close(iter->first);
          }
        }
      });

  for (const PMA_ARGS::AddrPort &a : args.addr_ports) {
    std::optional<int> socket_fd_opt;
    bool is_ipv4;
    const auto [err, msg_v6, socket_fd] =
        PMA_HTTP::get_ipv6_socket_server(std::get<0>(a), std::get<1>(a));
    if (err == PMA_HTTP::ErrorT::SUCCESS) {
      socket_fd_opt = socket_fd;
      is_ipv4 = false;
    } else {
      const auto [err, msg, socket_fd] =
          PMA_HTTP::get_ipv4_socket_server(std::get<0>(a), std::get<1>(a));
      if (err == PMA_HTTP::ErrorT::SUCCESS) {
        socket_fd_opt = socket_fd;
        is_ipv4 = true;
      } else {
        PMA_EPrintln(
            "ERROR: Failed to get listening socket for addr \"{}\" on port "
            "\"{}\" (ipv6: {}, ipv4: {})!",
            std::get<0>(a), std::get<1>(a), msg_v6, msg);
        return 1;
      }
    }

    if (socket_fd_opt.has_value() && socket_fd_opt.value() >= 0) {
      sockets.emplace(socket_fd_opt.value(), conv_addr_port(a, is_ipv4));
      PMA_Println("Listening on {}:{}", std::get<0>(a), std::get<1>(a));
    } else {
      PMA_EPrintln(
          "ERROR: Invalid internal state with addr \"{}\" and port \"{}\"!",
          std::get<0>(a), std::get<1>(a));
      return 2;
    }
  }

  if (sockets.empty()) {
    PMA_EPrintln("ERROR: Not listening to any sockets!");
    return 4;
  }

  std::optional<ThreadPool> thread_pool;
  std::optional<ThreadLimit> thread_limit;

  if (args.flags.test(6)) {
    if (args.thread_count.has_value()) {
      thread_limit = ThreadLimit(args.thread_count.value());
      PMA_Println("NOTE: Set thread limit to {}", args.thread_count.value());
    } else {
      thread_limit = ThreadLimit(DEFAULT_THREAD_COUNT);
      PMA_Println("NOTE: Set thread limit to default {}", DEFAULT_THREAD_COUNT);
    }
  } else {
    thread_pool = ThreadPool();
    if (args.thread_count.has_value()) {
      thread_pool->set_thread_count(args.thread_count.value());
      PMA_Println("NOTE: Set thread count to {}", args.thread_count.value());
    } else {
      thread_pool->set_thread_count(DEFAULT_THREAD_COUNT);
      PMA_Println("NOTE: Set thread count to default {}", DEFAULT_THREAD_COUNT);
    }
  }

  PMA_HELPER::set_signal_handler(SIGINT, receive_signal);
  PMA_HELPER::set_signal_handler(SIGHUP, receive_signal);
  PMA_HELPER::set_signal_handler(SIGTERM, receive_signal);

  PMA_HELPER::set_signal_handler(SIGUSR1, receive_signal);

  PMA_HELPER::set_signal_handler(SIGPIPE, ignore_sigpipe);

  struct sockaddr_in sain4;
  std::memset(&sain4, 0, sizeof(struct sockaddr_in));
  struct sockaddr_in6 sain6;
  std::memset(&sain6, 0, sizeof(struct sockaddr_in6));
  socklen_t sain_len;

  // std::deque<int> to_remove_connections;
  // std::array<char, REQ_READ_BUF_SIZE> buf;

  std::condition_variable cleanup_thread_cv{};
  std::mutex cleanup_thread_mutex{};

  std::thread cleanup_thread_handle(periodic_db_cleanup_fn, &args,
                                    &cleanup_thread_cv, &cleanup_thread_mutex);

  std::shared_mutex cached_allowed_mutex;
  std::unordered_map<std::string,
                     std::chrono::time_point<std::chrono::steady_clock> >
      cached_allowed;

  std::thread cache_allow_cleanup_thread_handle(
      periodic_cache_allow_cleanup_fn, &args, &cleanup_thread_cv,
      &cleanup_thread_mutex, &cached_allowed_mutex, &cached_allowed);

  ShutdownHandler shutdown_handler{};

  int ret;
  while (!interrupt_received) {
    std::this_thread::sleep_for(SLEEP_MILLISECONDS_CHRONO);
    if (usr1_received) {
      std::unique_lock cached_allowed_lock(cached_allowed_mutex);
      cached_allowed.clear();
      usr1_received = 0;
    }

    // Fetch new connections
    for (auto iter = sockets.begin(); iter != sockets.end(); ++iter) {
      ret = 0;
      while (ret >= 0) {
        if (iter->second.flags.test(0)) {
          // IPV4
          sain_len = sizeof(struct sockaddr_in);
          ret = accept(iter->first, reinterpret_cast<sockaddr *>(&sain4),
                       &sain_len);

          if (sain_len != sizeof(struct sockaddr_in)) {
            PMA_EPrintln("WARNING: sockaddr return length {}, but should be {}",
                         sain_len, sizeof(struct sockaddr_in));
          }
        } else {
          // IPV6
          sain_len = sizeof(struct sockaddr_in6);
          ret = accept(iter->first, reinterpret_cast<sockaddr *>(&sain6),
                       &sain_len);

          if (sain_len != sizeof(struct sockaddr_in6)) {
            PMA_EPrintln("WARNING: sockaddr return length {}, but should be {}",
                         sain_len, sizeof(struct sockaddr_in6));
          }
        }

        if (ret == -1) {
          if (errno == EAGAIN || errno == EWOULDBLOCK) {
            // Nonblocking-IO indicating no connection to accept
          } else {
            PMA_EPrintln(
                "WARNING: Failed to accept connection from socket {} (errno "
                "{})",
                iter->first, errno);
          }
        } else if (iter->second.flags.test(0)) {
          // IPV4 new connection
          std::string client_ipv4 =
              PMA_HTTP::ipv4_addr_to_str(sain4.sin_addr.s_addr);
#ifndef NDEBUG
          PMA_Println("New connection from {}:{} on port {}", client_ipv4,
                      PMA_HELPER::be_swap_u16(sain4.sin_port),
                      iter->second.local_port);
#endif

          // Set nonblocking-IO on received connection fd
          int fcntl_ret = fcntl(ret, F_SETFL, O_NONBLOCK);
          if (fcntl_ret < 0) {
            PMA_EPrintln(
                "WARNING: Failed to set NONBLOCK on new connection (errno {}), "
                "closing connection...",
                errno);
            close(ret);
            continue;
          }

          ThreadData *new_data = new ThreadData;
          new_data->addr_port_info = iter->second;
          new_data->addr_port_info.client_addr = client_ipv4;
          new_data->addr_port_info.immediate_client_addr =
              std::move(client_ipv4);
          new_data->addr_port_info.remote_port =
              PMA_HELPER::be_swap_u16(sain4.sin_port);
          new_data->args = &args;
#ifndef COM_SEODISPARATE_DISABLE_MSQL
          new_data->msql_conf_opt = &msql_conf_opt;
#endif
          new_data->cached_allowed_mutex = &cached_allowed_mutex;
          new_data->cached_allowed = &cached_allowed;
          new_data->shutdown_handler = &shutdown_handler;
          new_data->conn_fd = ret;
          new_data->dest_conn_fd = -1;

          if (args.flags.test(6)) {
            thread_limit->add_thread(thread_handle_connection_fn, new_data,
                                     thread_cleanup_fn);
          } else {
            thread_pool->add_func(thread_handle_connection_fn, new_data,
                                  thread_cleanup_fn);
          }
        } else {
          // IPV6 new connection
          std::string client_ipv6 = PMA_HTTP::ipv6_addr_to_str(
              *reinterpret_cast<std::array<uint8_t, 16> *>(
                  sain6.sin6_addr.s6_addr));
#ifndef NDEBUG
          PMA_Println("New connection from {}:{} on port {}", client_ipv6,
                      PMA_HELPER::be_swap_u16(sain6.sin6_port),
                      iter->second.local_port);
#endif

          // Set nonblocking-IO on received connection fd
          int fcntl_ret = fcntl(ret, F_SETFL, O_NONBLOCK);
          if (fcntl_ret < 0) {
            PMA_EPrintln(
                "WARNING: Failed to set NONBLOCK on new connection (errno {}), "
                "closing connection...",
                errno);
            close(ret);
            continue;
          }

          ThreadData *new_data = new ThreadData;
          new_data->addr_port_info = iter->second;
          new_data->addr_port_info.client_addr = client_ipv6;
          new_data->addr_port_info.immediate_client_addr =
              std::move(client_ipv6);
          new_data->addr_port_info.remote_port =
              PMA_HELPER::be_swap_u16(sain4.sin_port);
          new_data->args = &args;
#ifndef COM_SEODISPARATE_DISABLE_MSQL
          new_data->msql_conf_opt = &msql_conf_opt;
#endif
          new_data->cached_allowed_mutex = &cached_allowed_mutex;
          new_data->cached_allowed = &cached_allowed;
          new_data->shutdown_handler = &shutdown_handler;
          new_data->conn_fd = ret;
          new_data->dest_conn_fd = -1;

          if (args.flags.test(6)) {
            thread_limit->add_thread(thread_handle_connection_fn, new_data,
                                     thread_cleanup_fn);
          } else {
            thread_pool->add_func(thread_handle_connection_fn, new_data,
                                  thread_cleanup_fn);
          }
        }
      }  // while (ret >= 0)
    }  // for (sockets ... )

    std::cout << std::flush;
  }

  shutdown_handler.set_shutdown_with_delay(std::chrono::seconds(5));

  cleanup_thread_cv.notify_all();
  cleanup_thread_handle.join();
  cache_allow_cleanup_thread_handle.join();

  return 0;
}
