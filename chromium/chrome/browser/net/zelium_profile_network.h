// Copyright 2026 The zelium Authors
// Use, redistribution and modification are governed by the GPL-3.0 license.

#ifndef CHROME_BROWSER_NET_ZELIUM_PROFILE_NETWORK_H_
#define CHROME_BROWSER_NET_ZELIUM_PROFILE_NETWORK_H_

#include <string>

#include "base/callback_list.h"
#include "services/network/public/mojom/network_context.mojom-forward.h"

class Profile;

namespace zelium {

// State belongs to the loaded profile, never to the last active window.
class ProfileNetwork {
 public:
  static void Configure(Profile* profile,
                        network::mojom::NetworkContextParams* params);
  static bool IsProtected(Profile* profile);
  static bool HasWarning(Profile* profile);
  static std::u16string Label(Profile* profile);
  static std::u16string Describe(Profile* profile);
  static base::CallbackListSubscription Observe(
      Profile* profile,
      base::RepeatingClosure callback);
  static void OnNavigation(Profile* profile, int error);
};

}  // namespace zelium

#endif  // CHROME_BROWSER_NET_ZELIUM_PROFILE_NETWORK_H_
