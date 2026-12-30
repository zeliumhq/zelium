// Copyright 2026 The zelium Authors
// Use, redistribution and modification are governed by the GPL-3.0 license.

#ifndef SERVICES_NETWORK_ZELIUM_PROTECTED_SOCKETS_H_
#define SERVICES_NETWORK_ZELIUM_PROTECTED_SOCKETS_H_

#include <fcntl.h>

#include <utility>

#include "base/files/scoped_file.h"
#include "base/functional/bind.h"
#include "base/posix/eintr_wrapper.h"
#include "mojo/public/cpp/bindings/callback_helpers.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "net/base/network_handle.h"
#include "services/network/public/mojom/network_context.mojom.h"

namespace network {

inline net::handles::RetainSocket MakeProtectedSocketCallback(
    mojo::PendingRemote<mojom::ProtectedSocketKeeper> keeper) {
  if (!keeper) {
    return {};
  }
  using Lease = mojo::PendingRemote<mojom::ProtectedHandshake>;
  return base::BindRepeating(
      [](mojo::Remote<mojom::ProtectedSocketKeeper>& remote, int fd,
         base::OnceCallback<void(base::OnceClosure)> reply) {
        base::ScopedFD copy(HANDLE_EINTR(fcntl(fd, F_DUPFD_CLOEXEC, 0)));
        if (!copy.is_valid() || !remote.is_connected()) {
          std::move(reply).Run({});
          return;
        }
        auto retained = base::BindOnce(
            [](base::OnceCallback<void(base::OnceClosure)> done, Lease lease) {
              if (!lease) {
                std::move(done).Run({});
                return;
              }
              std::move(done).Run(base::BindOnce(
                  [](Lease lease) { lease.reset(); }, std::move(lease)));
            },
            std::move(reply));
        remote->Retain(mojo::PlatformHandle(std::move(copy)),
                       mojo::WrapCallbackWithDefaultInvokeIfNotRun(
                           std::move(retained), Lease()));
      },
      base::OwnedRef(mojo::Remote<mojom::ProtectedSocketKeeper>(std::move(keeper))));
}

}  // namespace network

#endif  // SERVICES_NETWORK_ZELIUM_PROTECTED_SOCKETS_H_
