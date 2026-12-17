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

#ifndef SEODISPARATE_COM_POOR_MANS_ANUBIS_ARGS_H_
#define SEODISPARATE_COM_POOR_MANS_ANUBIS_ARGS_H_

// Standard library includes
#include <bitset>
#include <chrono>
#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <tuple>
#include <unordered_map>

namespace PMA_ARGS {

using AddrPort = std::tuple<std::string, uint16_t>;

struct Args {
  Args(int argc, char **argv);

  // Allow copy
  Args(const Args &other) = default;
  Args &operator=(const Args &other) = default;

  // Allow move
  Args(Args &&other) = default;
  Args &operator=(Args &&other) = default;

  std::string default_dest_url;
  std::deque<AddrPort> addr_ports;
  std::unordered_map<uint16_t, std::string> port_to_dest_urls;
  std::string api_url;
  std::string js_factors_url;
  std::string rest_api_url;
#ifndef COM_SEODISPARATE_DISABLE_SQLITE
  std::string sqlite_path;
#endif
#ifndef COM_SEODISPARATE_DISABLE_MSQL
  std::string mysql_conf_path;
#endif
#ifndef COM_SEODISPARATE_DISABLE_SQLITE
  std::string sqlite_id_to_port_timeout_string;
  std::string sqlite_challenge_timeout_string;
  std::string sqlite_i_challenge_timeout_string;
  std::string sqlite_allowed_timeout_string;
#endif
  std::chrono::minutes cached_allow_entry_expire_time;
  std::chrono::minutes cached_allow_cleanup_interval;
  uint64_t factors;
  uint64_t max_interactive_challenges;
  uint64_t interactive_challenge_timeout;
  uint64_t challenge_factors_timeout;
  uint64_t timeout_time;
  uint64_t fails_max;
  uint64_t periodic_cleanup_interval;
  std::optional<uint32_t> thread_count;
  // 0 - enable trusting "x-real-ip" header
  // 1 - enable "override-dest-url" header
  // 2 - failed to parse args
  // 3 - potentially dangerous flags enabled
  // 4 - use msql
  // 5 - use libcurl
  // 6 - enable thread-limit
  // 7 - error on unknown args
  // 8 - test raylib
  // 9 - test interactive challenge
  // 10 - only factors challenge
  // 11 - only interactive challenge
  // 12 - enable rest api for interactive challenge
  // 13 - stop immediately after parse args (for help and version texts)
  // 14 - force bezier curves in interactive challenge
  // 15 - force sq/sine curves in interactive challenge
  std::bitset<32> flags;
  uint32_t allowed_timeout;
  uint32_t req_timeout_milliseconds;
  uint32_t req_timeout_ticks;
};

}  // namespace PMA_ARGS

#endif
