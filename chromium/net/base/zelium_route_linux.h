// Copyright 2026 The zelium Authors
// Use, redistribution and modification are governed by the GPL-3.0 license.

#ifndef NET_BASE_ZELIUM_ROUTE_LINUX_H_
#define NET_BASE_ZELIUM_ROUTE_LINUX_H_

#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

namespace net::interface_routes {

// When a reply arrives after TCP has discarded the socket, Linux may route
// the reset without its device binding. Reject a conflicting source selection
// before sending the SYN. UDP connect selects a source without sending data.
// This is a snapshot, not an atomic guarantee against later route changes.
template <typename Bind>
bool RouteSourcesAgree(const sockaddr* destination, socklen_t size, Bind bind) {
  const int family = destination->sa_family;
  if ((family != AF_INET && family != AF_INET6) ||
      (family == AF_INET && size != sizeof(sockaddr_in)) ||
      (family == AF_INET6 && size != sizeof(sockaddr_in6))) {
    return false;
  }

  auto lookup = [&](bool restricted, sockaddr_storage& source) {
    const int fd = socket(family, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (fd < 0) {
      return false;
    }
    socklen_t length = sizeof(source);
    const bool ok =
        (!restricted || bind(fd)) && connect(fd, destination, size) == 0 &&
        getsockname(fd, reinterpret_cast<sockaddr*>(&source), &length) == 0 &&
        length == size && source.ss_family == family;
    close(fd);
    return ok;
  };

  sockaddr_storage restricted = {};
  sockaddr_storage ordinary = {};
  if (!lookup(true, restricted) || !lookup(false, ordinary)) {
    return false;
  }
  if (family == AF_INET) {
    const auto a = reinterpret_cast<const sockaddr_in&>(restricted).sin_addr;
    const auto b = reinterpret_cast<const sockaddr_in&>(ordinary).sin_addr;
    return a.s_addr != INADDR_ANY && a.s_addr == b.s_addr;
  }
  const auto& a = reinterpret_cast<const sockaddr_in6&>(restricted);
  const auto& b = reinterpret_cast<const sockaddr_in6&>(ordinary);
  return a.sin6_scope_id == b.sin6_scope_id &&
         !IN6_IS_ADDR_UNSPECIFIED(&a.sin6_addr) &&
         IN6_ARE_ADDR_EQUAL(&a.sin6_addr, &b.sin6_addr);
}

}  // namespace net::interface_routes

#endif  // NET_BASE_ZELIUM_ROUTE_LINUX_H_
