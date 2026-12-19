// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/background/zelium/startup_boost_autostart_win.h"

#include "base/no_destructor.h"
#include "chrome/browser/startup/startup_launch_manager.h"

namespace zelium::startup_boost {

void SetLaunchAtLogin(bool enabled) {
  // One client for the browser process. The first call, from the manager's
  // creation just before the first windows, makes it: StartupLaunchManager
  // exists by then (GlobalFeatures::PostBrowserProcessInit()). Making a client
  // takes one of the manager's write locks and the client's first
  // SetLaunchOnStartup() gives it back, in this same call, so Startup boost
  // never keeps the manager from writing; if the manager has written already
  // (PreBrowserStart(), and the other reasons checked in), it writes again with
  // this reason. The client is never destroyed: after its first
  // SetLaunchOnStartup() its destructor would do nothing anyway. Every call
  // comes from StartupBoostManager, which is gone (OnMainMessageLoopEnded())
  // before GlobalFeatures and its StartupLaunchManager are.
  static base::NoDestructor<StartupLaunchManager::Client> client(
      StartupLaunchReason::kZeliumStartupBoost);
  client->SetLaunchOnStartup(enabled);
}

}  // namespace zelium::startup_boost
