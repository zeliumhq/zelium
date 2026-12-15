// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/background/zelium/startup_boost_manager.h"

#include <memory>
#include <utility>

#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/no_destructor.h"
#include "base/task/single_thread_task_runner.h"
#include "build/build_config.h"
#include "chrome/browser/background/zelium/startup_boost_prefs.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/lifetime/application_lifetime.h"
#include "chrome/browser/lifetime/application_lifetime_desktop.h"
#include "chrome/browser/lifetime/browser_shutdown.h"
#include "chrome/browser/lifetime/termination_notification.h"
#include "chrome/browser/profiles/keep_alive/profile_keep_alive_types.h"
#include "chrome/browser/profiles/keep_alive/scoped_profile_keep_alive.h"
#include "chrome/browser/profiles/nuke_profile_directory_utils.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/common/chrome_switches.h"
#include "chrome/common/pref_names.h"
#include "components/keep_alive_registry/keep_alive_types.h"
#include "components/keep_alive_registry/scoped_keep_alive.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/pref_service.h"
#include "content/public/common/content_switches.h"

#if BUILDFLAG(IS_LINUX)
#include "chrome/browser/background/zelium/startup_boost_autostart_linux.h"
#endif

namespace zelium::startup_boost {

namespace {

// Chromium's --headless, which has no constant in a header this target may
// include.
constexpr char kHeadlessSwitch[] = "headless";

std::unique_ptr<StartupBoostManager>& Instance() {
  static base::NoDestructor<std::unique_ptr<StartupBoostManager>> instance;
  return *instance;
}

// A browser that a script drives (WebDriver, Puppeteer) or a headless one
// stays ended when it ends, and does not wait in the background.
bool IsAutomated(const base::CommandLine& command_line) {
  return command_line.HasSwitch(::switches::kEnableAutomation) ||
         command_line.HasSwitch(kHeadlessSwitch);
}

}  // namespace

StartupBoostManager::StartupBoostManager(PrefService* local_state,
                                         Profile* profile,
                                         bool background_launch)
    : local_state_(local_state),
      background_launch_(background_launch),
      launch_time_(base::Time::Now()) {
  RecordStart();

  registrar_.Init(local_state_);
  registrar_.Add(kEnabledPref,
                 base::BindRepeating(&StartupBoostManager::OnEnabledChanged,
                                     base::Unretained(this)));
  registrar_.Add(kLaunchAtLoginPref,
                 base::BindRepeating(&StartupBoostManager::UpdateAutostart,
                                     base::Unretained(this)));
  closing_all_browsers_subscription_ =
      chrome::AddClosingAllBrowsersCallback(
          base::BindRepeating(&StartupBoostManager::OnClosingAllBrowsers,
                              base::Unretained(this)));
  app_terminating_subscription_ = browser_shutdown::AddAppTerminatingCallback(
      base::BindOnce(&StartupBoostManager::OnAppTerminating,
                     base::Unretained(this)));
  if (GlobalBrowserCollection* collection =
          GlobalBrowserCollection::GetInstance()) {
    browser_collection_observation_.Observe(collection);
  }

  if (background_launch_) {
    // The origins of Chromium's background mode, so keep_alive_types.h, which
    // most of the browser includes, stays as it is.
    keep_alive_ = std::make_unique<ScopedKeepAlive>(
        KeepAliveOrigin::BACKGROUND_MODE_MANAGER,
        KeepAliveRestartOption::ENABLED);
    if (profile) {
      profile_keep_alive_ = ScopedProfileKeepAlive::TryAcquire(
          profile->GetOriginalProfile(),
          ProfileKeepAliveOrigin::kBackgroundMode);
    }
    settle_timer_.Start(FROM_HERE, kSettleDelay,
                        base::BindOnce(&StartupBoostManager::Settle,
                                       base::Unretained(this)));
  }

  // The entry follows the prefs and the launcher, which may have moved since
  // the last start.
  UpdateAutostart();
}

StartupBoostManager::~StartupBoostManager() {
  ReleaseKeepAlives();
}

// static
StartupBoostManager* StartupBoostManager::Get() {
  return Instance().get();
}

void StartupBoostManager::Quit() {
  OnQuitRequested();
  // As the Quit menu item: windows ask about their beforeunload handlers and
  // downloads, and without windows the process goes once the keep-alives are
  // let go.
  chrome::AttemptUserExit();
}

void StartupBoostManager::OnUserLaunch() {
  Settle();
}

void StartupBoostManager::OnQuitRequested() {
  explicit_quit_ = true;
  MarkCleanExit();
  // Nothing of Startup boost may keep a quitting Zelium alive.
  ReleaseKeepAlivesSoon();
}

void StartupBoostManager::OnQuitCancelled() {
  explicit_quit_ = false;
}

void StartupBoostManager::OnBrowserCreated(BrowserWindowInterface* browser) {
  if (!keep_alive_ && !profile_keep_alive_) {
    return;
  }
  // The background launch came through its start and has a window, which
  // keeps the process alive from now on, as any window does: closing the last
  // one ends the process, and Startup boost starts the next. A crash from here
  // on is the browser's, not the background launch's.
  MarkCleanExit();
  ReleaseKeepAlivesSoon();
}

void StartupBoostManager::RecordStart() {
  bool changed = false;
  if (local_state_->GetBoolean(kBackgroundUncleanStartPref)) {
    // The last background launch neither settled nor exited cleanly: it
    // crashed, was killed, or the computer went off.
    local_state_->SetInteger(
        kBackgroundCrashCountPref,
        local_state_->GetInteger(kBackgroundCrashCountPref) + 1);
    local_state_->SetBoolean(kBackgroundUncleanStartPref, false);
    changed = true;
  }
  if (background_launch_) {
    local_state_->SetBoolean(kBackgroundUncleanStartPref, true);
    local_state_->SetTime(kBackgroundLaunchTimePref, launch_time_);
    changed = true;
  }
  if (changed) {
    local_state_->CommitPendingWrite();
  }
}

void StartupBoostManager::Settle() {
  if (!background_launch_ || settled_) {
    return;
  }
  settled_ = true;
  settle_timer_.Stop();
  local_state_->SetBoolean(kBackgroundUncleanStartPref, false);
  local_state_->SetInteger(kBackgroundCrashCountPref, 0);
}

void StartupBoostManager::MarkCleanExit() {
  if (background_launch_ && !settled_) {
    local_state_->SetBoolean(kBackgroundUncleanStartPref, false);
  }
}

void StartupBoostManager::OnEnabledChanged() {
  if (local_state_->GetBoolean(kEnabledPref)) {
    // Turned on again: the user asks for it, so earlier failures are
    // forgotten.
    local_state_->SetInteger(kBackgroundCrashCountPref, 0);
  } else {
    // Turned off: a background launch waiting for the user ends.
    ReleaseKeepAlivesSoon();
  }
  UpdateAutostart();
}

void StartupBoostManager::UpdateAutostart() {
#if BUILDFLAG(IS_LINUX)
  SetLaunchAtLogin(local_state_->GetBoolean(kEnabledPref) &&
                   local_state_->GetBoolean(kLaunchAtLoginPref));
#endif
}

void StartupBoostManager::OnClosingAllBrowsers(bool closing) {
  // Called with true by every quit through chrome::AttemptExit() and its
  // kin (the Quit menu item, Ctrl+Shift+Q, a signal) and by the session's
  // end, and with false where a platform cancels such a quit.
  if (closing) {
    OnQuitRequested();
  } else {
    OnQuitCancelled();
  }
}

void StartupBoostManager::OnAppTerminating() {
  const bool window_close = browser_shutdown::GetShutdownType() ==
                            browser_shutdown::ShutdownType::kWindowClose;
  if (background_launch_ && !settled_) {
    local_state_->SetBoolean(kBackgroundUncleanStartPref, false);
    if (window_close && !explicit_quit_) {
      // A window opened and closed again before the background launch
      // settled, and the user never launched Zelium: something other than
      // the user opens windows, and a loop of such launches is to be stopped
      // as one of crashes is.
      local_state_->SetInteger(
          kBackgroundCrashCountPref,
          local_state_->GetInteger(kBackgroundCrashCountPref) + 1);
    }
  }

  if (ShouldRelaunchInBackground()) {
    // What chrome::AttemptRestartWithMode(RelaunchMode::kBackground) sets,
    // without its SaveSessionState() and SetForceKeepSessionState(), which
    // would keep session cookies and data cleared on exit, and without
    // kWasRestarted, which would restore the session at once.
    // ShutdownPreThreadsStop() reads and clears both, and the new process
    // starts with --no-startup-window.
    local_state_->SetBoolean(prefs::kRestartLastSessionOnShutdown, true);
    local_state_->SetBoolean(prefs::kRestartInBackgroundOnShutdown, true);
  }

  ReleaseKeepAlivesSoon();
}

bool StartupBoostManager::ShouldRelaunchInBackground() const {
  if (!local_state_->GetBoolean(kEnabledPref) || explicit_quit_) {
    return false;
  }
  // The last window's close, and not a quit through the menu (which also ends
  // in kWindowClose, so explicit_quit_ tells them apart), the session's end
  // (kEndSession), a silent exit (kSilentExit) or a background process that
  // let go of its keep-alives (kNotValid).
  if (browser_shutdown::GetShutdownType() !=
      browser_shutdown::ShutdownType::kWindowClose) {
    return false;
  }
  if (local_state_->GetInteger(kBackgroundCrashCountPref) >=
      kMaxBackgroundFailures) {
    return false;
  }
  // A restart is on its way already.
  if (local_state_->GetBoolean(prefs::kRestartLastSessionOnShutdown)) {
    return false;
  }
  if (IsAutomated(*base::CommandLine::ForCurrentProcess())) {
    return false;
  }
  // A profile is being deleted: let that finish without a new process
  // loading profiles beside it.
  if (ProfileManager* profile_manager = g_browser_process->profile_manager()) {
    for (Profile* profile : profile_manager->GetLoadedProfiles()) {
      if (IsProfileDirectoryMarkedForDeletion(profile->GetPath())) {
        return false;
      }
    }
  }
  return true;
}

void StartupBoostManager::ReleaseKeepAlivesSoon() {
  if (!keep_alive_ && !profile_keep_alive_) {
    return;
  }
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&StartupBoostManager::ReleaseKeepAlives,
                                weak_factory_.GetWeakPtr()));
}

void StartupBoostManager::ReleaseKeepAlives() {
  // Moved out first: letting go of the last keep-alive may start the shutdown,
  // which calls back into this object.
  std::unique_ptr<ScopedProfileKeepAlive> profile_keep_alive =
      std::move(profile_keep_alive_);
  std::unique_ptr<ScopedKeepAlive> keep_alive = std::move(keep_alive_);
  profile_keep_alive.reset();
  keep_alive.reset();
}

void RegisterLocalStatePrefs(PrefRegistrySimple* registry) {
  registry->RegisterBooleanPref(kEnabledPref, false);
  registry->RegisterBooleanPref(kLaunchAtLoginPref, false);
  registry->RegisterBooleanPref(kBackgroundUncleanStartPref, false);
  registry->RegisterTimePref(kBackgroundLaunchTimePref, base::Time());
  registry->RegisterIntegerPref(kBackgroundCrashCountPref, 0);
}

bool IsQuitCommandLine(const base::CommandLine& command_line) {
  return command_line.HasSwitch(kQuitSwitch);
}

void OnBrowserStarting(Profile* profile) {
  PrefService* local_state = g_browser_process->local_state();
  if (!local_state || Instance()) {
    return;
  }
  const base::CommandLine& command_line =
      *base::CommandLine::ForCurrentProcess();
  const bool background_launch =
      command_line.HasSwitch(::switches::kNoStartupWindow) &&
      local_state->GetBoolean(kEnabledPref) && !IsAutomated(command_line);
  Instance() = std::make_unique<StartupBoostManager>(local_state, profile,
                                                     background_launch);
}

void OnMainMessageLoopEnded() {
  Instance().reset();
}

bool HandleCommandLineFromAnotherProcess(
    const base::CommandLine& command_line) {
  StartupBoostManager* manager = StartupBoostManager::Get();
  if (IsQuitCommandLine(command_line)) {
    if (manager) {
      manager->Quit();
    } else {
      chrome::AttemptUserExit();
    }
    return true;
  }
  // Another background launch (the login's, as Zelium already runs) opens
  // nothing and is no launch of the user's.
  if (manager && !command_line.HasSwitch(::switches::kNoStartupWindow)) {
    manager->OnUserLaunch();
  }
  return false;
}

void OnQuitRequested() {
  if (StartupBoostManager* manager = StartupBoostManager::Get()) {
    manager->OnQuitRequested();
  }
}

void OnQuitCancelled() {
  if (StartupBoostManager* manager = StartupBoostManager::Get()) {
    manager->OnQuitCancelled();
  }
}

}  // namespace zelium::startup_boost
