// Copyright 2026 The zelium Authors
// Use, redistribution and modification are governed by the GPL-3.0 license.

#include "net/base/zelium_route_linux.h"

#include <cassert>
#include <cerrno>

int main() {
  using net::interface_routes::RouteSourcesAgree;

  int receiver = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
  assert(receiver >= 0);
  sockaddr_in target = {};
  target.sin_family = AF_INET;
  target.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  auto* address = reinterpret_cast<sockaddr*>(&target);
  socklen_t size = sizeof(target);
  assert(bind(receiver, address, size) == 0);
  assert(getsockname(receiver, address, &size) == 0);

  auto loopback = [](int fd) {
    return setsockopt(fd, SOL_SOCKET, SO_BINDTODEVICE, "lo", 3) == 0;
  };
  assert(RouteSourcesAgree(address, size, loopback));
  assert(!RouteSourcesAgree(address, size - 1, loopback));
  assert(!RouteSourcesAgree(address, size, [](int) { return false; }));

  // Emulate a different source selection without changing the routing table.
  assert(!RouteSourcesAgree(address, size, [](int fd) {
    sockaddr_in alternate = {};
    alternate.sin_family = AF_INET;
    alternate.sin_addr.s_addr = htonl(INADDR_LOOPBACK + 1);
    int rv = bind(fd, reinterpret_cast<sockaddr*>(&alternate), sizeof(alternate));
    assert(rv == 0);
    return rv == 0;
  }));

  char byte;
  assert(recv(receiver, &byte, 1, MSG_DONTWAIT) == -1 && errno == EAGAIN);
  close(receiver);

  sockaddr_in6 target6 = {};
  target6.sin6_family = AF_INET6;
  target6.sin6_addr = in6addr_loopback;
  target6.sin6_port = htons(443);
  auto* address6 = reinterpret_cast<sockaddr*>(&target6);
  assert(RouteSourcesAgree(address6, sizeof(target6), loopback));
  assert(!RouteSourcesAgree(address6, sizeof(target), loopback));
}
