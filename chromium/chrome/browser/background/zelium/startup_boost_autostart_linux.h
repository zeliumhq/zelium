// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_BACKGROUND_ZELIUM_STARTUP_BOOST_AUTOSTART_LINUX_H_
#define CHROME_BROWSER_BACKGROUND_ZELIUM_STARTUP_BOOST_AUTOSTART_LINUX_H_

#include <string>

namespace base {
class CommandLine;
class FilePath;
}  // namespace base

namespace zelium::startup_boost {

// Writes the XDG autostart entry that starts Zelium in the background at
// login (~/.config/autostart/zelium-startup-boost-<hash>.desktop), or removes
// it. The file is written or removed on a background sequence, in the order of
// the calls; an entry that is already as it should be is left alone. Called on
// the UI thread at every start and whenever the prefs change, so the entry
// follows the launcher when it moves.
void SetLaunchAtLogin(bool enabled);

// The entry's file name: one per user data directory, so the development
// build, an installed one and a custom --user-data-dir each have their own.
std::string GetAutostartFileName(const base::FilePath& user_data_dir);

// The command the entry runs: the launcher in ZELIUM_LAUNCHER (the development
// build's launcher exports it, and it passes its own --user-data-dir before the
// arguments it is given), else the wrapper in CHROME_WRAPPER (Helium's
// packages), else this binary; with this process's --user-data-dir if it was
// given one, which wins over the launcher's; and --no-startup-window.
base::CommandLine GetAutostartCommandLine(const base::FilePath& user_data_dir);

// The whole desktop entry for `command`.
std::string GetAutostartFileContents(const base::CommandLine& command,
                                     const std::string& name,
                                     const std::string& comment);

}  // namespace zelium::startup_boost

#endif  // CHROME_BROWSER_BACKGROUND_ZELIUM_STARTUP_BOOST_AUTOSTART_LINUX_H_
