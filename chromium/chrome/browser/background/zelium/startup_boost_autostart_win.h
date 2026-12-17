// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_BACKGROUND_ZELIUM_STARTUP_BOOST_AUTOSTART_WIN_H_
#define CHROME_BROWSER_BACKGROUND_ZELIUM_STARTUP_BOOST_AUTOSTART_WIN_H_

namespace zelium::startup_boost {

// Starts Zelium in the background at login, or no longer does. Startup boost
// is one of the reasons of Chromium's StartupLaunchManager
// (StartupLaunchReason::kZeliumStartupBoost), which keeps a single value under
// HKCU\Software\Microsoft\Windows\CurrentVersion\Run for all of them,
// GoogleChromeAutoLaunch_<hash of the user data directory>, and writes or
// removes it off the UI thread once the reasons have all checked in: with no
// reason left the value goes, with a background reason it runs
// `chrome.exe --no-startup-window /prefetch:N`. Under --user-data-dir it
// writes nothing, as for Chromium's own reasons. Called on the UI thread at
// every start and whenever the prefs change; a call that changes nothing does
// nothing.
void SetLaunchAtLogin(bool enabled);

}  // namespace zelium::startup_boost

#endif  // CHROME_BROWSER_BACKGROUND_ZELIUM_STARTUP_BOOST_AUTOSTART_WIN_H_
