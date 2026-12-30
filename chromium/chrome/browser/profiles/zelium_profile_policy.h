// Copyright 2026 The zelium Authors
// Use, redistribution and modification are governed by the GPL-3.0 license.

#ifndef CHROME_BROWSER_PROFILES_ZELIUM_PROFILE_POLICY_H_
#define CHROME_BROWSER_PROFILES_ZELIUM_PROFILE_POLICY_H_

#include <ifaddrs.h>
#include <net/if.h>
#include <sys/socket.h>

#include <memory>
#include <set>
#include <string>

#include "base/files/file_path.h"
#include "components/prefs/pref_service.h"

namespace zelium::profiles {

inline constexpr char kInterfaces[] = "zelium.profile_interfaces";
inline constexpr char kDefault[] = "zelium.default_profile";

// Local State is available before any Profile or StoragePartition exists.
inline std::string Interface(const PrefService& prefs,
                             const base::FilePath& path) {
  const auto* value = prefs.GetDict(kInterfaces).Find(path.BaseName().value());
  if (!value) {
    return {};
  }
  // An invalid binding must not silently turn into an unrestricted profile.
  return value->is_string() && !value->GetString().empty()
             ? value->GetString()
             : std::string(IFNAMSIZ, '?');
}

inline std::set<std::string> Interfaces(bool active_only) {
  std::set<std::string> names;
  ifaddrs* list = nullptr;
  if (getifaddrs(&list) != 0) {
    return names;
  }
  std::unique_ptr<ifaddrs, decltype(&freeifaddrs)> owner(list, freeifaddrs);
  for (auto* it = list; it; it = it->ifa_next) {
    if (!it->ifa_name || (it->ifa_flags & IFF_LOOPBACK)) {
      continue;
    }
    if (active_only &&
        (!(it->ifa_flags & IFF_UP) || !(it->ifa_flags & IFF_RUNNING) ||
         !it->ifa_addr || (it->ifa_addr->sa_family != AF_INET &&
                           it->ifa_addr->sa_family != AF_INET6))) {
      continue;
    }
    names.emplace(it->ifa_name);
  }
  return names;
}

}  // namespace zelium::profiles

#endif  // CHROME_BROWSER_PROFILES_ZELIUM_PROFILE_POLICY_H_
