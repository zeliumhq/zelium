// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_BACKGROUND_ZELIUM_STARTUP_BOOST_HOOKS_H_
#define CHROME_BROWSER_BACKGROUND_ZELIUM_STARTUP_BOOST_HOOKS_H_

// What Chromium's files call of Startup boost (docs/startup-boost.md). Each
// declaration is a copy of one in startup_boost_manager.h, which documents it;
// a copy that no longer matches fails at link time. This header includes
// nothing, so the Chromium files that include it rebuild only when a function
// they call changes its signature.

namespace base {
class CommandLine;
}  // namespace base

class PrefRegistrySimple;
class Profile;

namespace zelium::startup_boost {

// chrome/browser/prefs/browser_prefs.cc
void RegisterLocalStatePrefs(PrefRegistrySimple* registry);

// chrome/browser/chrome_browser_main.cc
bool IsQuitCommandLine(const base::CommandLine& command_line);
bool IsBackgroundLaunch();
void OnBrowserStarting(Profile* profile);
void OnMainMessageLoopEnded();

// chrome/browser/ui/startup/startup_browser_creator.cc
bool HandleCommandLineFromAnotherProcess(const base::CommandLine& command_line);

// chrome/browser/extensions/chrome_process_manager_delegate.cc
bool ShouldDeferExtensionStartup();

// chrome/browser/lifetime/application_lifetime_desktop.cc
void OnQuitRequested();

// chrome/browser/lifetime/browser_close_manager.cc
void OnQuitCancelled();

}  // namespace zelium::startup_boost

#endif  // CHROME_BROWSER_BACKGROUND_ZELIUM_STARTUP_BOOST_HOOKS_H_
