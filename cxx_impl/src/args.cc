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

#include "args.h"

// Standard library includes
#include <climits>
#include <cstdlib>
#include <cstring>
#include <list>

// local includes
#include "constants.h"
#include "helpers.h"
#include "poor_mans_print.h"
#include "version.h"

void pma_print_usage() {
  PMA_Println("Args:");
  PMA_Println("  --version : print the version of PoorMansAnubis");
  PMA_Println(
      "  --enable-unknown-arg-error : Exit with error if an unknown argument "
      "is given");
  PMA_Println(
      "  --factors=<quads> : Generate factors challenge with <quads> 24-bit "
      "segments");
  PMA_Println("  --dest-url=<url> : Destination URL for verified clients;");
  PMA_Println("    example: \"--dest-url=http://127.0.0.1:9999\"");
  PMA_Println("  --addr-port=<addr>:<port> : Listening addr/port;");
  PMA_Println("    example: \"--addr-port=127.0.0.1:8080\"");
  PMA_Println(
      "  NOTICE: Specify --addr-port=... multiple times to listen on multiple "
      "ports");
  PMA_Println(
      "  NOTE: There is no longer a hard limit on the number of ports one can "
      "listen to");
  PMA_Println(
      "  --port-to-dest-url=<port>:<url> : Ensure requests from listening on "
      "<port> is forwarded to <url>");
  PMA_Println("  example: \"--port-to-dest-url=9001:https://example.com\"");
  PMA_Println(
      "  NOTICE: Specify --port-to-dest-url=... multiple times to add more "
      "mappings");
#ifndef COM_SEODISPARATE_DISABLE_MSQL
  PMA_Println(
      "  --mysql-conf=<config_file> : Set path to config file for mysql "
      "settings");
#endif
#ifndef COM_SEODISPARATE_DISABLE_SQLITE
  PMA_Println("  --sqlite-path=<path> : Set filename for sqlite db");
#endif
  PMA_Println(
      "  --enable-x-real-ip-header : Enable trusting \"x-real-ip\" header as "
      "client ip addr");
  PMA_Println(
      "  --api-url=<url> : Set endpoint for client to POST to this software;");
  PMA_Println("    example: \"--api-url=/pma_api\"");
  PMA_Println(
      "  --js-factors-url=<url> : Set endpoint for client to request "
      "factors.js from this software;");
  PMA_Println("    example: \"--js-factors-url=/pma_factors.js\"");
  PMA_Println(
      "  --rest-api-url=<url> : Set REST API endpoint for interactive "
      "challenge verification;");
  PMA_Println("    example: \"--rest-api-url=/pma_rest_api\"");
  PMA_Println(
      "  --challenge-timeout=<minutes> : Set minutes for how long challenge "
      "answers are stored in db");
  PMA_Println(
      "  --allowed-timeout=<minutes> : Set how long a client is allowed to "
      "access before requiring challenge again");
  PMA_Println(
      "  --timeout-time=<minutes> : Set how long a client must wait if put on "
      "a timeout");
  PMA_Println(
      "  --fails-max=<count> : Set how many times a client must fail to be put "
      "on timeout");
  PMA_Println(
      "  --threads=<integer> : Defaults to 16. Setting it to 3x of your "
      "maximum thread count is a sane value");
  PMA_Println(
      "  --enable-thread-limit : Use alternative thread usage implementation; "
      "no thread pool, just up to a maximum of spawned threads");
#ifndef COM_SEODISPARATE_DISABLE_LIBCURL
  PMA_Println(
      "  --enable-libcurl : Enables fetching dest urls by using libcurl");
#endif
  PMA_Println(
      "  --req-timeout-millis=<milliseconds> : Sets the number of milliseconds "
      "until timeout during forwarding requests (default 5000)");
  PMA_Println(
      "  --max-interactive-challenges=<int> : Sets the maximum number of "
      "interactive challenges before denying access");
  PMA_Println(
      "  --interactive-challenge-timeout-mins=<minutes> : Sets the timeout for "
      "interactive challenges (default 2 minutes)");
  PMA_Println(
      "  --interactive-challenge-timeout=<minutes> : Same as "
      "\"--interactive-challenge-timeout-mins=<minutes>\"");
  PMA_Println(
      "  --periodic-cleanup-interval=<minutes> : Sets how often the db is "
      "cleaned up (default 2 minutes)");
  PMA_Println(
      "  --only-factors-challenge : Only allow factors challenge to be used");
  PMA_Println(
      "  --only-interactive-challenge : Only allow interactive challenge to "
      "be used");
  PMA_Println(
      "  --enable-rest-api : Enable using the REST api for interactive "
      "challenges; default false");
  PMA_Println(
      "  --force-i-bezier : When generating interactive challenge only use "
      "bezier curves; default random");
  PMA_Println(
      "  --force-i-sq-sine : When generating interactive challenge only use "
      "sq/sine curves; default random");
  PMA_Println(
      "  --allow-cache-entry-expire-time=<minutes> : Expire time of "
      "allowed-cache entries; default 2 minutes");
  PMA_Println(
      "  --allow-cache-clean-interval=<minutes> : Cleanup interval of allowed "
      "cache; default 15 minutes");
  PMA_Println(
      "  --enable-override-dest-url : Enable \"override-dest-url\" request "
      "header to determine where to forward;");
  PMA_Println(
      "    example header: \"override-dest-url: http://127.0.0.1:8888\"");
  PMA_Println(
      "  WARNING: If --enable-override-dest-url is used, you must ensure that");
  PMA_Println(
      "    PoorMansAnubis always receives this header as set by your server. "
      "If you");
  PMA_Println(
      "    don't then anyone accessing your server may be able to set this "
      "header and");
  PMA_Println("    direct PoorMansAnubis to load any website!");
  PMA_Println(
      "    If you are going to use this anyway, you must ensure that a proper "
      "firewall is configured!");
  PMA_Println(
      "  --important-warning-has-been-read : Use this option to enable "
      "potentially dangerous options");
}

PMA_ARGS::Args::Args(int argc, char **argv)
    : default_dest_url("https://seodisparate.com"),
      addr_ports(),
      port_to_dest_urls(),
      api_url("/pma_api"),
      js_factors_url("/pma_factors.js"),
      rest_api_url("/pma_rest_api"),
#ifndef COM_SEODISPARATE_DISABLE_SQLITE
      sqlite_path("sqlite_db"),
      sqlite_id_to_port_timeout_string(
          std::format("{} minutes", ID_TO_PORT_TIMEOUT_MINS)),
      sqlite_challenge_timeout_string(
          std::format("{} minutes", CHALLENGE_FACTORS_TIMEOUT_MINUTES)),
      sqlite_i_challenge_timeout_string(
          std::format("{} minutes", INTERACTIVE_CHALLENGE_TIMEOUT_MINS)),
      sqlite_allowed_timeout_string(
          std::format("{} minutes", ALLOWED_IP_TIMEOUT_MINUTES)),
#endif
      cached_allow_entry_expire_time(CACHED_ALLOW_ENTRY_EXPIRE_TIME),
      cached_allow_cleanup_interval(CACHED_ALLOW_CLEAN_INTERVAL),
      factors(DEFAULT_FACTORS_QUADS),
      max_interactive_challenges(MAX_ALLOWED_INTERACTIVE_CHALLENGES),
      interactive_challenge_timeout(INTERACTIVE_CHALLENGE_TIMEOUT_MINS),
      challenge_factors_timeout(CHALLENGE_FACTORS_TIMEOUT_MINUTES),
      timeout_time(DEFAULT_TIMEOUT_TIME_MINS),
      fails_max(DEFAULT_FAILS_MAX),
      periodic_cleanup_interval(PERIODIC_CLEANUP_TIME),
      thread_count(),
      flags(),
      allowed_timeout(ALLOWED_IP_TIMEOUT_MINUTES),
      req_timeout_milliseconds(TIMEOUT_MILLISECONDS),
      req_timeout_ticks(TIMEOUT_ITER_TICKS) {
  --argc;
  ++argv;

  if (argc == 0) {
    pma_print_usage();
    flags.set(2);
    return;
  }

  std::list<std::string> unknown_args;

  while (argc > 0) {
    if (std::strcmp(argv[0], "-h") == 0 ||
        std::strcmp(argv[0], "--help") == 0) {
      pma_print_usage();
      flags.set(13);
      return;
    } else if (std::strcmp(argv[0], "--version") == 0) {
      PMA_Println("Version {}",
                  COM_SEODISPARATE_POOR_MANS_ANUBIS_VERSION_STRING);
#ifdef COM_SEODISPARATE_POOR_MANS_ANUBIS_GIT_VERSION_STRING
      if (std::strcmp(COM_SEODISPARATE_POOR_MANS_ANUBIS_GIT_VERSION_STRING,
                      "(no version)") != 0) {
        PMA_Println("git-version {}",
                    COM_SEODISPARATE_POOR_MANS_ANUBIS_GIT_VERSION_STRING);
      }
#endif
      flags.set(13);
      return;
    } else if (std::strncmp(argv[0], "--factors=", 10) == 0) {
      this->factors = std::strtoull(argv[0] + 10, nullptr, 10);
      if (factors == 0 || factors == ULLONG_MAX) {
        PMA_EPrintln(
            "ERROR: Failed to parse args! Invalid --factors=<digits>!");
        flags.set(2);
        return;
      }
    } else if (std::strncmp(argv[0], "--dest-url=", 11) == 0) {
      this->default_dest_url = std::string(argv[0] + 11);
      if (this->default_dest_url.empty()) {
        PMA_EPrintln("ERROR: Got empty --dest-url=<url>!");
        flags.set(2);
        return;
      } else if (!this->default_dest_url.starts_with("http")) {
        PMA_EPrintln("ERROR: --dest-url=<url> must start with \"http\"!");
        flags.set(2);
        return;
      }
    } else if (std::strncmp(argv[0], "--addr-port=", 12) == 0) {
      std::string addr;
      std::string port_temp;
      uint16_t port;

      // Find last colon as colons are used in ipv6
      size_t last_colon_idx = 0;
      for (size_t idx = 12; argv[0][idx] != 0; ++idx) {
        if (argv[0][idx] == ':') {
          last_colon_idx = idx;
        }
      }
      if (last_colon_idx == 0) {
        PMA_EPrintln("ERROR: Invalid address for --addr-port=... !");
        flags.set(2);
        return;
      }

      bool first = true;
      for (size_t idx = 12; argv[0][idx] != 0; ++idx) {
        if (first) {
          if (idx == last_colon_idx) {
            first = false;
            continue;
          } else {
            addr.push_back(argv[0][idx]);
          }
        } else {
          port_temp.push_back(argv[0][idx]);
        }
      }

      if (first || port_temp.empty() || addr.empty()) {
        PMA_EPrintln("ERROR: Failed to parse --addr-port=<addr>:<port> !");
        flags.set(2);
        return;
      }

      try {
        unsigned long parsed = std::stoul(port_temp);
        if (parsed > 0xFFFF) {
          PMA_EPrintln(
              "ERROR: Failed to parse port from "
              "--addr-port=<addr>:<port> (port number too large)!");
          flags.set(2);
          return;
        }
        port = static_cast<uint16_t>(parsed);
      } catch (const std::invalid_argument &e) {
        PMA_EPrintln(
            "ERROR: Failed to parse port from "
            "--addr-port=<addr>:<port> (invalid argument)!");
        flags.set(2);
        return;
      } catch (const std::out_of_range &e) {
        PMA_EPrintln(
            "ERROR: Failed to parse port from "
            "--addr-port=<addr>:<port> (out of range)!");
        flags.set(2);
        return;
      }

      this->addr_ports.emplace_back(addr, port);
    } else if (std::strncmp(argv[0], "--port-to-dest-url=", 19) == 0) {
      std::string port_temp;
      std::string url;
      uint16_t port;

      bool first = true;
      for (size_t idx = 19; argv[0][idx] != 0; ++idx) {
        if (first) {
          if (argv[0][idx] == ':') {
            first = false;
            continue;
          } else {
            port_temp.push_back(argv[0][idx]);
          }
        } else {
          url.push_back(argv[0][idx]);
        }
      }

      if (first || url.empty() || port_temp.empty()) {
        PMA_EPrintln(
            "ERROR: Failed to parse --port-to-dest-url=<port>:<url> !");
        flags.set(2);
        return;
      } else if (!url.starts_with("http")) {
        PMA_EPrintln(
            "ERROR: --port-to-dest-url=<port>:<url>, url must start with "
            "\"http\"!");
        flags.set(2);
        return;
      }

      try {
        unsigned long parsed = std::stoul(port_temp);
        if (parsed > 0xFFFF) {
          PMA_EPrintln(
              "ERROR: Failed to parse port from "
              "--port-to-dest-url=<port>:<url> (port number too large)!");
          flags.set(2);
          return;
        }
        port = static_cast<uint16_t>(parsed);
      } catch (const std::invalid_argument &e) {
        PMA_EPrintln(
            "ERROR: Failed to parse port from "
            "--port-to-dest-url=<port>:<url> (invalid argument)!");
        flags.set(2);
        return;
      } catch (const std::out_of_range &e) {
        PMA_EPrintln(
            "ERROR: Failed to parse port from "
            "--port-to-dest-url=<port>:<url> (out of range)!");
        flags.set(2);
        return;
      }

      this->port_to_dest_urls.insert(std::make_pair(port, url));
    } else if (std::strncmp(argv[0], "--mysql-conf=", 13) == 0) {
#ifndef COM_SEODISPARATE_DISABLE_MSQL
      this->mysql_conf_path = argv[0] + 13;
      if (this->mysql_conf_path.empty()) {
        PMA_EPrintln("ERROR: Failed to set mysql conf path!");
        flags.set(2);
        return;
      }
      flags.set(4);
#else
      PMA_EPrintln(
          "ERROR: MSQL disabled but MSQL usage attempted, --mysql-conf=... is "
          "disabled!");
      flags.set(2);
      return;
#endif
    } else if (std::strncmp(argv[0], "--sqlite-path=", 14) == 0) {
#ifndef COM_SEODISPARATE_DISABLE_SQLITE
      this->sqlite_path = argv[0] + 14;
      if (this->sqlite_path.empty()) {
        PMA_EPrintln("ERROR: Failed to set sqlite db filename!");
        flags.set(2);
        return;
      }
#else
      PMA_EPrintln(
          "ERROR: SQLITE disabled but SQLITE usage attempted, "
          "--sqlite-path=... is disabled!");
      flags.set(2);
      return;
#endif
    } else if (std::strcmp(argv[0], "--enable-x-real-ip-header") == 0) {
      flags.set(0);
    } else if (std::strncmp(argv[0], "--api-url=", 10) == 0) {
      this->api_url = std::string(argv[0] + 10);
      if (this->api_url.empty()) {
        PMA_EPrintln("ERROR: Failed to parse --api-url=<url> (url is empty)!");
        flags.set(2);
        return;
      }
      if (PMA_HELPER::trim_trailing_slash(this->api_url)) {
        PMA_EPrintln("WARNING: Removed trailing slash from --api-url=...");
      }
    } else if (std::strncmp(argv[0], "--js-factors-url=", 17) == 0) {
      this->js_factors_url = std::string(argv[0] + 17);
      if (this->js_factors_url.empty()) {
        PMA_EPrintln(
            "ERROR: Failed to parse --js-factors-url=<url> (url is empty)!");
        flags.set(2);
        return;
      }
    } else if (std::strncmp(argv[0], "--rest-api-url=", 15) == 0) {
      this->rest_api_url = std::string(argv[0] + 15);
      if (this->rest_api_url.empty()) {
        PMA_EPrintln(
            "ERROR: Failed to parse --rest-api-url=<url> (url is empty)!");
        flags.set(2);
        return;
      }
      if (PMA_HELPER::trim_trailing_slash(this->rest_api_url)) {
        PMA_EPrintln("WARNING: Removed trailing slash from --rest-api-url=...");
      }
    } else if (std::strncmp(argv[0], "--challenge-timeout=", 20) == 0) {
      try {
        unsigned long long parsed = std::stoull(std::string(argv[0] + 20));
        if (parsed > 0xFFFFFFFF) {
          PMA_EPrintln(
              "ERROR: Failed to parse timeout from "
              "--challenge-timeout=<minutes> (timeout too large)!");
          flags.set(2);
          return;
        }
        this->challenge_factors_timeout = static_cast<uint64_t>(parsed);
#ifndef COM_SEODISPARATE_DISABLE_SQLITE
        this->sqlite_challenge_timeout_string =
            std::format("{} minutes", this->challenge_factors_timeout);
#endif
      } catch (const std::invalid_argument &e) {
        PMA_EPrintln(
            "ERROR: Failed to parse timeout from "
            "--challenge-timeout=<minutes> (invalid argument)!");
        flags.set(2);
        return;
      } catch (const std::out_of_range &e) {
        PMA_EPrintln(
            "ERROR: Failed to parse timeout from "
            "--challenge-timeout=<minutes> (out of range)!");
        flags.set(2);
        return;
      }
    } else if (std::strncmp(argv[0], "--allowed-timeout=", 18) == 0) {
      try {
        unsigned long parsed = std::stoul(std::string(argv[0] + 18));
        if (parsed > 0xFFFFFFFF) {
          PMA_EPrintln(
              "ERROR: Failed to parse timeout from "
              "--allowed-timeout=<minutes> (timeout too large)!");
          flags.set(2);
          return;
        }
        this->allowed_timeout = static_cast<uint32_t>(parsed);
#ifndef COM_SEODISPARATE_DISABLE_SQLITE
        this->sqlite_allowed_timeout_string =
            std::format("{} minutes", this->allowed_timeout);
#endif
      } catch (const std::invalid_argument &e) {
        PMA_EPrintln(
            "ERROR: Failed to parse timeout from "
            "--allowed-timeout=<minutes> (invalid argument)!");
        flags.set(2);
        return;
      } catch (const std::out_of_range &e) {
        PMA_EPrintln(
            "ERROR: Failed to parse timeout from "
            "--allowed-timeout=<minutes> (out of range)!");
        flags.set(2);
        return;
      }
    } else if (std::strncmp(argv[0], "--timeout-time=", 15) == 0) {
      try {
        unsigned long long parsed = std::stoull(argv[0] + 15);
        if (parsed == 0) {
          this->timeout_time = 1;
          PMA_EPrintln("WARNING: --timeout-time=0, defaulting to 1...");
        } else {
          this->timeout_time = parsed;
        }
      } catch (const std::invalid_argument &e) {
        PMA_EPrintln(
            "ERROR: Failed to parse --timeout-time=<minutes> (invalid "
            "argument)!");
        flags.set(2);
        return;
      } catch (const std::out_of_range &e) {
        PMA_EPrintln(
            "ERROR: Failed to parse --timeout-time=<minutes> (out of range)!");
        flags.set(2);
        return;
      }
    } else if (std::strncmp(argv[0], "--fails-max=", 12) == 0) {
      try {
        unsigned long long parsed = std::stoull(argv[0] + 12);
        if (parsed < 2) {
          this->fails_max = 2;
          PMA_EPrintln("WARNING: --fails-max= less than 2, defaulting to 2...");
        } else {
          this->fails_max = parsed;
        }
      } catch (const std::invalid_argument &e) {
        PMA_EPrintln(
            "ERROR: Failed to parse --fails-max=<count> (invalid argument)!");
        flags.set(2);
        return;
      } catch (const std::out_of_range &e) {
        PMA_EPrintln(
            "ERROR: Failed to parse --fails-max=<count> (out of range)!");
        flags.set(2);
        return;
      }
    } else if (std::strncmp(argv[0], "--threads=", 10) == 0) {
      try {
        unsigned long parsed = std::stoul(std::string(argv[0] + 10));
        if (parsed > 0xFFFFFFFF) {
          PMA_EPrintln("ERROR: Failed to parse --threads=... (too large!)");
          flags.set(2);
          return;
        }
        thread_count = static_cast<uint32_t>(parsed);
      } catch (const std::invalid_argument &e) {
        PMA_EPrintln(
            "ERROR: Failed to parse --threads=... (invalid argument!)");
        flags.set(2);
        return;
      } catch (const std::out_of_range &e) {
        PMA_EPrintln("ERROR: Failed to parse --threads=... (out of range!)");
        flags.set(2);
        return;
      }
    } else if (std::strcmp(argv[0], "--enable-thread-limit") == 0) {
      flags.set(6);
    } else if (std::strcmp(argv[0], "--enable-libcurl") == 0) {
#ifndef COM_SEODISPARATE_DISABLE_LIBCURL
      flags.set(5);
#else
      PMA_EPrintln("ERROR: DISABLE_LIBCURL set, --enable-libcurl is disabled!");
      flags.set(2);
      return;
#endif
    } else if (std::strncmp(argv[0], "--req-timeout-millis=", 21) == 0) {
      std::string s(argv[0] + 21);
      unsigned long value;
      try {
        value = std::stoul(s);
      } catch (const std::exception &e) {
        PMA_EPrintln(
            "ERROR: Failed to parse value passed to --req-timeout-millis=... "
            "!");
        flags.set(2);
        return;
      }
      if (value < TIMEOUT_MILLISECONDS_MIN) {
        PMA_EPrintln(
            "ERROR: Value passed to --req-timeout-millis=... ({}) is too low "
            "(minimum is {})!",
            value, TIMEOUT_MILLISECONDS_MIN);
        flags.set(2);
        return;
      } else if (value > TIMEOUT_MILLISECONDS_MAX) {
        PMA_EPrintln(
            "ERROR: Value passed to --req-timeout-millis=... ({}) is too high "
            "(maximum is {})!",
            value, TIMEOUT_MILLISECONDS_MAX);
        flags.set(2);
        return;
      }

      req_timeout_milliseconds = static_cast<uint32_t>(value);
      req_timeout_ticks = req_timeout_milliseconds / SLEEP_MILLISECONDS;
    } else if (std::strncmp(argv[0], "--max-interactive-challenges=", 29) ==
               0) {
      std::string s(argv[0] + 29);
      unsigned long long value;
      try {
        value = std::stoull(s);
      } catch (const std::exception &e) {
        PMA_EPrintln(
            "ERROR: Failed to parse value passed to "
            "--max-interactive-challenges=... !");
        flags.set(2);
        return;
      }
      if (value < 2) {
        value = 2;
        PMA_EPrintln(
            "WARNING: Set --max-interactive-challenges to minimum of 2");
      }
      max_interactive_challenges = static_cast<uint64_t>(value);
    } else if (std::strncmp(argv[0],
                            "--interactive-challenge-timeout-mins=", 37) == 0) {
      std::string s(argv[0] + 37);
      unsigned long long value;
      try {
        value = std::stoull(s);
      } catch (const std::exception &e) {
        PMA_EPrintln(
            "ERROR: Failed to parse value passed to "
            "--interactive-challenge-timeout-mins=... !");
        flags.set(2);
        return;
      }
      if (value == 0) {
        value = 1;
        PMA_EPrintln(
            "WARNING: Set --interactive-challenge-timeout-mins to minimum of "
            "1");
      }
      this->interactive_challenge_timeout = static_cast<uint64_t>(value);
#ifndef COM_SEODISPARATE_DISABLE_SQLITE
      this->sqlite_i_challenge_timeout_string =
          std::format("{} minutes", this->interactive_challenge_timeout);
#endif
    } else if (std::strncmp(argv[0], "--interactive-challenge-timeout=", 32) ==
               0) {
      std::string s(argv[0] + 32);
      unsigned long long value;
      try {
        value = std::stoull(s);
      } catch (const std::exception &e) {
        PMA_EPrintln(
            "ERROR: Failed to parse value passed to "
            "--interactive-challenge-timeout=... !");
        flags.set(2);
        return;
      }
      if (value == 0) {
        value = 1;
        PMA_EPrintln(
            "WARNING: Set --interactive-challenge-timeout to minimum of 1");
      }
      this->interactive_challenge_timeout = static_cast<uint64_t>(value);
#ifndef COM_SEODISPARATE_DISABLE_SQLITE
      this->sqlite_i_challenge_timeout_string =
          std::format("{} minutes", this->interactive_challenge_timeout);
#endif
    } else if (std::strncmp(argv[0], "--periodic-cleanup-interval=", 28) == 0) {
      std::string s(argv[0] + 28);
      unsigned long long value;
      try {
        value = std::stoull(s);
      } catch (const std::exception &e) {
        PMA_EPrintln(
            "ERROR: Failed to parse value passed to "
            "--periodic-cleanup-interval=... !");
        flags.set(2);
        return;
      }
      if (value == 0) {
        value = 1;
        PMA_EPrintln(
            "WARNING: Set --periodic-cleanup-interval to minimum of 1");
      }
      this->periodic_cleanup_interval = static_cast<uint64_t>(value);
    } else if (std::strcmp(argv[0], "--only-factors-challenge") == 0) {
      flags.set(10);
      PMA_EPrintln("Enabling only Factors challenge...");
    } else if (std::strcmp(argv[0], "--only-interactive-challenge") == 0) {
      flags.set(11);
      PMA_EPrintln("Enabling only Interactive challenge...");
    } else if (std::strcmp(argv[0], "--enable-rest-api") == 0) {
      flags.set(12);
      PMA_EPrintln("Enabling REST api for interactive challenge...");
    } else if (std::strcmp(argv[0], "--force-i-bezier") == 0) {
      if (flags.test(15)) {
        PMA_EPrintln(
            "ERROR: Cannot use both --force-i-sq-sine and --force-i-bezier!");
        flags.set(2);
        return;
      }
      flags.set(14);
      PMA_EPrintln("Forcing bezier curves for interactive challenge...");
    } else if (std::strcmp(argv[0], "--force-i-sq-sine") == 0) {
      if (flags.test(14)) {
        PMA_EPrintln(
            "ERROR: Cannot use both --force-i-bezier and --force-i-sq-sine!");
        flags.set(2);
        return;
      }
      flags.set(15);
      PMA_EPrintln("Forcing sq/sine curves for interactive challenge...");
    } else if (std::strncmp(argv[0], "--allow-cache-entry-expire-time=", 32) ==
               0) {
      std::string s(argv[0] + 32);
      unsigned long long value;
      try {
        value = std::stoull(s);
      } catch (const std::exception &e) {
        PMA_EPrintln(
            "ERROR: Failed to parse value passed to "
            "--allow-cache-entry-expire-time=... !");
        flags.set(2);
        return;
      }
      if (value == 0) {
        value = 1;
        PMA_EPrintln(
            "WARNING: Set --allow-cache-entry-expire-time to minimum of 1");
      }
      uint64_t cached_allow_entry_expire_time = static_cast<uint64_t>(value);
      this->cached_allow_entry_expire_time =
          std::chrono::minutes(cached_allow_entry_expire_time);
    } else if (std::strncmp(argv[0], "--allow-cache-clean-interval=", 29) ==
               0) {
      std::string s(argv[0] + 29);
      unsigned long long value;
      try {
        value = std::stoull(s);
      } catch (const std::exception &e) {
        PMA_EPrintln(
            "ERROR: Failed to parse value passed to "
            "--allow-cache-clean-interval=... !");
        flags.set(2);
        return;
      }
      if (value == 0) {
        value = 1;
        PMA_EPrintln(
            "WARNING: Set --allow-cache-clean-interval to minimum of 1");
      }
      uint64_t cached_allow_cleanup_interval = static_cast<uint64_t>(value);
      this->cached_allow_cleanup_interval =
          std::chrono::minutes(cached_allow_cleanup_interval);
    } else if (std::strcmp(argv[0], "--enable-override-dest-url") == 0) {
      if (flags.test(3)) {
        PMA_Println(
            "NOTICE: Enabling dangerous \"--enable-override-dest-url\"!");
        flags.set(1);
      } else {
        PMA_EPrintln(
            "ERROR: You must first use \"--important-warning-has-been-read\" "
            "option to enable this option! Please read the documentation to "
            "understand the security implications of this option! It may be "
            "better to just use mulitple \"--addr-port=...\" and "
            "\"--port-to-dest-url=...\" to accomplish the same thing!");
        flags.set(2);
        return;
      }
    } else if (std::strcmp(argv[0], "--important-warning-has-been-read") == 0) {
      PMA_Println(
          "NOTICE: Enabling potentially dangerous options with "
          "--important-warning-has-been-read !");
      flags.set(3);
    } else if (std::strcmp(argv[0], "--enable-unknown-arg-error") == 0) {
      flags.set(7);
    } else if (std::strcmp(argv[0], "--test-raylib") == 0) {
      flags.set(8);
    } else if (std::strcmp(argv[0], "--i-challenge") == 0) {
      flags.set(9);
    } else {
      unknown_args.push_back(std::string(argv[0]));
    }

    --argc;
    ++argv;
  }

  if (!unknown_args.empty()) {
    if (flags.test(7)) {
      flags.set(2);
      pma_print_usage();
      PMA_EPrintln_e();
      if (unknown_args.size() == 1) {
        PMA_EPrintln("ERROR Invalid argument: {}", *unknown_args.begin());
      } else {
        PMA_EPrintln("ERROR Invalid arguments:");
        for (const std::string &arg : unknown_args) {
          PMA_EPrintln("  {}", arg);
        }
      }
    } else {
      if (unknown_args.size() == 1) {
        PMA_EPrintln("WARNING Invalid argument: {}", *unknown_args.begin());
      } else {
        PMA_EPrintln("WARNING Invalid arguments:");
        for (const std::string &arg : unknown_args) {
          PMA_EPrintln("  {}", arg);
        }
      }
    }
    return;
  }
}
