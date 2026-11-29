// SPDX-License-Identifier: MIT
#pragma once
#include <cerrno>
#include <cstddef>
#include <sys/socket.h>

namespace xbox360ps5 {
// Both the PS5 SDK and Linux expose MSG_NOSIGNAL. A disconnected diagnostic
// client must be an ordinary I/O error, not a process-terminating signal.
inline bool SendSocketAll(int socket, const char* data, size_t size) {
  while (size) {
    const ssize_t sent = send(socket, data, size, MSG_NOSIGNAL);
    if (sent < 0 && errno == EINTR) continue;
    if (sent <= 0) return false;
    data += sent;
    size -= static_cast<size_t>(sent);
  }
  return true;
}
}
