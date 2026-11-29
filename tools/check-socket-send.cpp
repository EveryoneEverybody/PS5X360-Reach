// SPDX-License-Identifier: MIT
// Host regression: keep SIGPIPE at its normal fatal disposition.
#include "xbox360ps5/socket_send.hpp"
#include "xbox360ps5/crash_report.hpp"
#include <arpa/inet.h>
#include <cassert>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <poll.h>
#include <string>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

using xbox360ps5::SendSocketAll;

static void CheckDefaultSignal() {
  int fds[2];
  assert(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
  close(fds[1]);
  pid_t pid = fork();
  assert(pid >= 0);
  if (!pid) {
    signal(SIGPIPE, SIG_DFL);
    send(fds[0], "x", 1, 0);
    std::_Exit(99);
  }
  int status = 0;
  assert(waitpid(pid, &status, 0) == pid);
  assert(WIFSIGNALED(status) && WTERMSIG(status) == SIGPIPE);
  signal(SIGPIPE, SIG_DFL);
  assert(!SendSocketAll(fds[0], "x", 1));
  assert(errno == EPIPE);
  close(fds[0]);
}
static void CheckCompleteTransfer() {
  int fds[2];
  assert(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
  int small = 1024;
  assert(setsockopt(fds[0], SOL_SOCKET, SO_SNDBUF, &small, sizeof(small)) == 0);
  std::string expected(128 * 1024, 'a');
  for (size_t i = 0; i < expected.size(); ++i) expected[i] = char(i % 251);
  std::string got;
  std::thread reader([&] {
    char block[777];
    while (got.size() < expected.size()) {
      ssize_t n = recv(fds[1], block, sizeof(block), 0);
      assert(n > 0);
      got.append(block, size_t(n));
    }
  });
  assert(SendSocketAll(fds[0], expected.data(), expected.size()));
  reader.join();
  assert(got == expected);
  close(fds[0]); close(fds[1]);
}
static int Connect(unsigned short port) {
  int fd = socket(AF_INET, SOCK_STREAM, 0);
  assert(fd >= 0);
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  addr.sin_port = htons(port);
  assert(connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0);
  return fd;
}
static bool ReceiveMarker(int fd, const char* marker) {
  std::string received;
  for (int i = 0; i < 50; ++i) {
    pollfd p{fd, POLLIN, 0};
    if (poll(&p, 1, 100) > 0) {
      char block[1024];
      ssize_t n = recv(fd, block, sizeof(block), 0);
      if (n <= 0) return false;
      received.append(block, size_t(n));
      if (received.find(marker) != std::string::npos) return true;
    }
    xbox360ps5::NetLog(marker, std::strlen(marker));
  }
  return false;
}
static void CheckDiagnosticReconnect() {
  int fd = socket(AF_INET, SOCK_STREAM, 0);
  assert(fd >= 0);
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  assert(bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0);
  socklen_t len = sizeof(addr);
  assert(getsockname(fd, reinterpret_cast<sockaddr*>(&addr), &len) == 0);
  unsigned short port = ntohs(addr.sin_port);
  close(fd);
  assert(xbox360ps5::StartNetLog(port));
  int first = Connect(port);
  assert(ReceiveMarker(first, "before-disconnect\n"));
  // Close with a TCP reset, then continue logging and reconnect.
  linger rst{1, 0};
  assert(setsockopt(first, SOL_SOCKET, SO_LINGER, &rst, sizeof(rst)) == 0);
  close(first);
  for (int i = 0; i < 10; ++i) {
    xbox360ps5::NetLog("after-disconnect\n", 17);
    usleep(20000);
  }
  int next = Connect(port);
  assert(ReceiveMarker(next, "reconnected\n"));
  close(next);
}
int main() {
  CheckDefaultSignal();
  CheckCompleteTransfer();
  CheckDiagnosticReconnect();
  std::cout << "SIGPIPE negative control, safe error, complete transfer, TCP reconnect: 4/4 PASS\n" << std::flush;
  // The production server thread lives until process exit.
  std::_Exit(0);
}
