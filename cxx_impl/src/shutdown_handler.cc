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

#include "shutdown_handler.h"

ShutdownHandler::ShutdownHandler()
    : sm(), shutdown_time(), active_flag(false), shutdown_flag(false) {}

ShutdownHandler::~ShutdownHandler() {}

void ShutdownHandler::set_immediate_shutdown() {
  std::unique_lock lock(sm);
  shutdown_flag = true;
}

bool ShutdownHandler::is_shutdown() {
  std::shared_lock slock(sm);
  if (shutdown_flag) {
    return true;
  } else if (active_flag) {
    auto now = std::chrono::steady_clock::now();
    if (now > shutdown_time) {
      slock.unlock();
      std::unique_lock ulock(sm);
      active_flag = false;
      shutdown_flag = true;
      return true;
    }
  }

  return false;
}
