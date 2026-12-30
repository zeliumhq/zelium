// Copyright 2026 The zelium Authors
// Use, redistribution and modification are governed by the GPL-3.0 license.

#include "chrome/browser/profiles/zelium_profile_selection.h"

#include <cassert>

int main() {
  using zelium::profiles::AutomaticSelection;
  using zelium::profiles::MayLoad;

  AutomaticSelection fixed("Work", "Home");
  fixed.Consider("Work", 1, false);
  fixed.Consider("Home", 2, false);
  fixed.Consider("Private", 3, true);
  assert(fixed.result() == "Work");

  AutomaticSelection last("", "Home");
  last.Consider("Work", 5, false);
  last.Consider("Home", 2, false);
  assert(last.result() == "Home");

  AutomaticSelection stale("Deleted", "Private");
  stale.Consider("Private", 9, true);
  assert(stale.result().empty());
  stale.Consider("Home", 3, false);
  stale.Consider("Work", 4, false);
  assert(stale.result() == "Work");

  AutomaticSelection protected_default("Private", "Home");
  protected_default.Consider("Private", 9, true);
  protected_default.Consider("Home", 1, false);
  assert(protected_default.result() == "Home");

  bool online = false;
  int probes = 0;
  auto active = [&](std::string_view name) {
    ++probes;
    return online && name == "vpn0";
  };
  assert(MayLoad("", false, active));
  assert(!MayLoad("vpn0", false, active));
  assert(probes == 0);
  assert(!MayLoad("vpn0", true, active));
  online = true;
  assert(!MayLoad("vpn0", false, active));
  assert(!MayLoad("vpn1", true, active));
  assert(MayLoad("vpn0", true, active));
  online = false;
  assert(!MayLoad("vpn0", true, active));
}
