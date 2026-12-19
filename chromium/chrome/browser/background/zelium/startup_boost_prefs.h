// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_BACKGROUND_ZELIUM_STARTUP_BOOST_PREFS_H_
#define CHROME_BROWSER_BACKGROUND_ZELIUM_STARTUP_BOOST_PREFS_H_

// The Local State prefs of Startup boost, see docs/startup-boost.md. A header
// of its own, so that settings_private's allowlist can name them without
// including the manager.

namespace zelium::startup_boost {

// Boolean, off by default. On: closing the last window lets Zelium exit as
// usual and starts it again at once in the background, without a window.
inline constexpr char kEnabledPref[] = "zelium.startup_boost.enabled";

// Boolean, off by default. On, and with kEnabledPref on: an XDG autostart
// entry starts Zelium in the background when the user signs in.
inline constexpr char kLaunchAtLoginPref[] =
    "zelium.startup_boost.launch_at_login";

// The crash-loop guard's record of background launches.

// Boolean: a background launch is running that has not settled yet (the user
// has not launched Zelium in it and it has not run for the settle time) and
// has not exited cleanly. Still true at the next start means it crashed.
inline constexpr char kBackgroundUncleanStartPref[] =
    "zelium.startup_boost.bg_unclean_start";

// Time: when the last background launch started. With kMaxBackgroundFailures
// reached, a window's close starts one more a day after it.
inline constexpr char kBackgroundLaunchTimePref[] =
    "zelium.startup_boost.bg_launch_time";

// Integer: background launches in a row that crashed, or whose windows opened
// and closed again before they settled. From kMaxBackgroundFailures on, the
// last window's close starts no background launch, but for one a day.
inline constexpr char kBackgroundCrashCountPref[] =
    "zelium.startup_boost.bg_crash_count";

}  // namespace zelium::startup_boost

#endif  // CHROME_BROWSER_BACKGROUND_ZELIUM_STARTUP_BOOST_PREFS_H_
