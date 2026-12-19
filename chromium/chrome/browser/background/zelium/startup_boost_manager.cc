// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/background/zelium/startup_boost_manager.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/location.h"
#include "base/logging.h"
#include "base/memory/scoped_refptr.h"
#include "base/no_destructor.h"
#include "base/one_shot_event.h"
#include "base/task/single_thread_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/trace_event/trace_event.h"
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
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/common/buildflags.h"
#include "chrome/common/chrome_switches.h"
#include "chrome/common/pref_names.h"
#include "components/keep_alive_registry/keep_alive_types.h"
#include "components/keep_alive_registry/scoped_keep_alive.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/pref_service.h"
#include "components/viz/common/frame_timing_details.h"
#include "content/public/common/content_switches.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/browser/extension_system.h"
#include "extensions/browser/process_manager.h"
#include "extensions/common/extension.h"
#include "extensions/common/manifest_handlers/background_info.h"
#include "extensions/common/mojom/api_permission_id.mojom-shared.h"
#include "extensions/common/permissions/permissions_data.h"
#include "ui/base/base_window.h"
#include "ui/compositor/compositor.h"
#include "ui/views/widget/widget.h"

#if BUILDFLAG(IS_LINUX)
#include "base/nix/xdg_util.h"
#include "chrome/browser/background/zelium/startup_boost_autostart_linux.h"
#endif

#if BUILDFLAG(IS_WIN)
#include "base/base_paths.h"
#include "base/files/file.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/path_service.h"
#include "chrome/browser/background/zelium/startup_boost_autostart_win.h"
#include "chrome/installer/util/util_constants.h"
#endif

#if BUILDFLAG(IS_LINUX) || BUILDFLAG(IS_WIN)
#include "chrome/browser/first_run/upgrade_util.h"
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

// A browser that a script drives (WebDriver, Puppeteer, CDP over a pipe) or a
// headless one stays ended when it ends, and does not wait in the background.
bool IsAutomated(const base::CommandLine& command_line) {
  return command_line.HasSwitch(::switches::kEnableAutomation) ||
         command_line.HasSwitch(::switches::kRemoteDebuggingPipe) ||
         command_line.HasSwitch(kHeadlessSwitch);
}

bool HasNoBrowserWindows() {
  if (!g_browser_process) {
    return true;
  }
  GlobalBrowserCollection* collection = GlobalBrowserCollection::GetInstance();
  return !collection || collection->IsEmpty();
}

// A quit or the shutdown has begun.
bool IsOnItsWayOut() {
  return browser_shutdown::IsTryingToQuit() ||
         browser_shutdown::HasShutdownStarted() || !g_browser_process ||
         g_browser_process->IsShuttingDown();
}

#if BUILDFLAG(IS_WIN)
// The modification time of new_chrome.exe, or a null time without one. The
// installer (setup.exe) puts the new version's chrome.exe there when it finds
// the browser running, and the browser swaps it in at its exit
// (upgrade_util::SwapNewChromeExeIfPresent() in
// browser_shutdown::ShutdownPostThreadsStop(), before the relaunch) and at its
// start (upgrade_util::DoUpgradeTasks()).
base::Time GetPendingUpdateTime() {
  if (!upgrade_util::IsUpdatePendingRestart()) {
    return base::Time();
  }
  base::FilePath exe_dir;
  base::File::Info info;
  if (!base::PathService::Get(base::DIR_EXE, &exe_dir) ||
      !base::GetFileInfo(exe_dir.Append(installer::kChromeNewExe), &info)) {
    return base::Time();
  }
  return info.last_modified;
}
#endif

// Set once a background launch holds back no extension any more: its first
// window showed its first frame, it waits for no window, or the manager is
// gone.
bool g_extension_deferral_over = false;

}  // namespace

StartupBoostManager::StartupBoostManager(PrefService* local_state,
                                         Profile* profile,
                                         bool background_launch)
    : local_state_(local_state),
      background_launch_(background_launch),
      launch_time_(base::Time::Now()) {
  RecordStart();

  // Only ShutdownPreThreadsStop() reads these, and clears them. Still set now,
  // an earlier shutdown hung or was killed after it set them up, and they would
  // turn the next restart (chrome://restart, an update) into a background one,
  // or keep Startup boost from relaunching. Nothing this early has set up a
  // restart of its own, which would have begun a quit.
  if (!browser_shutdown::IsTryingToQuit()) {
    local_state_->ClearPref(prefs::kRestartLastSessionOnShutdown);
    local_state_->ClearPref(prefs::kRestartInBackgroundOnShutdown);
  }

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
#if BUILDFLAG(IS_WIN)
    // Until the user launches Zelium or a window opens.
    background_priority_.Lower();
#endif
    // The origins of Chromium's background mode, so keep_alive_types.h, which
    // most of the browser includes, stays as it is.
    keep_alive_ = std::make_unique<ScopedKeepAlive>(
        KeepAliveOrigin::BACKGROUND_MODE_MANAGER,
        KeepAliveRestartOption::ENABLED);
    if (profile) {
      Profile* original_profile = profile->GetOriginalProfile();
      profile_keep_alive_ = ScopedProfileKeepAlive::TryAcquire(
          original_profile, ProfileKeepAliveOrigin::kBackgroundMode);
      // Those extensions that block requests start now, the others with the
      // first window (ShouldDeferExtensionStartup()). The extension system is
      // ready by now, as loading the profile readies it; the task runs once
      // the main loop does.
      if (extensions::ExtensionSystem* extension_system =
              extensions::ExtensionSystem::Get(original_profile)) {
        extension_system->ready().Post(
            FROM_HERE,
            base::BindOnce(&StartupBoostManager::StartRequestBlockingExtensions,
                           weak_factory_.GetWeakPtr(),
                           original_profile->GetWeakPtr()));
      }
    }
    StartSettleTimer();
    StartUpdateChecks();
  }

  // The entry follows the prefs and the launcher, which may have moved since
  // the last start.
  UpdateAutostart();
}

StartupBoostManager::~StartupBoostManager() {
#if BUILDFLAG(IS_WIN)
  // Before the shutdown: its work (the background relaunch, setup.exe for the
  // swap to new_chrome.exe) doesn't run on efficient cores.
  background_priority_.Restore();
#endif
  // The main loop has ended: nothing is held back, and nothing starts now.
  g_extension_deferral_over = true;
  deferred_extensions_started_ = true;
  deferred_extensions_timer_.Stop();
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
#if BUILDFLAG(IS_WIN)
  // First of all: the window opens with the browser process at full speed.
  background_priority_.Raise();
#endif
  // The launch may open its window only after a session restore, or none (the
  // profile picker): a new binary is started at the next window's close.
  StopUpdateChecks();
  Settle();
}

void StartupBoostManager::OnQuitRequested() {
  explicit_quit_ = true;
  // A settle in the middle of the quit would clear the failure that
  // OnAppTerminating() may count.
  settle_timer_.Stop();
  StopUpdateChecks();
  MarkCleanExit();
  // Nothing of Startup boost may keep a quitting Zelium alive.
  ReleaseKeepAlivesSoon();
}

void StartupBoostManager::OnQuitCancelled() {
  explicit_quit_ = false;
  // The windows stay, and the background launch settles as it would have.
  if (background_launch_ && !settled_) {
    StartSettleTimer();
  }
  // If the first frame or fallback timer fired while the quit was in progress,
  // StartDeferredExtensions() saw IsTryingToQuit() and skipped starting them.
  if (g_extension_deferral_over && !deferred_extensions_started_ &&
      !HasNoBrowserWindows()) {
    StartDeferredExtensions();
  }
}

void StartupBoostManager::OnBrowserCreated(BrowserWindowInterface* browser) {
#if BUILDFLAG(IS_WIN)
  // Also for a window that no launch of the user's opened (an extension's, a
  // notification's).
  background_priority_.Raise();
#endif
  // A background launch's first window: the extensions it held back start once
  // the window is on the screen, those of every loaded profile, the window's
  // included (ShouldDeferExtensionStartup() is still true for
  // ChromeProcessManagerDelegate, whichever of us it tells first). Once the
  // deferral is over, as for a later window, there is nothing to wait for.
  if (!deferred_extensions_started_) {
    if (background_launch_ && !g_extension_deferral_over) {
      StartDeferredExtensionsAfterFirstFrame(browser);
    } else {
      StartDeferredExtensions();
    }
  }

  // A window waits for the user: its close starts the next binary, as any
  // close does.
  StopUpdateChecks();
  relaunching_for_update_ = false;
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
  bool changed = false;
  if (local_state_->GetBoolean(kBackgroundUncleanStartPref)) {
    local_state_->SetBoolean(kBackgroundUncleanStartPref, false);
    changed = true;
  }
  if (local_state_->GetInteger(kBackgroundCrashCountPref) != 0) {
    local_state_->SetInteger(kBackgroundCrashCountPref, 0);
    changed = true;
  }
  // Written at once: a kill before Local State's next write would leave
  // kBackgroundUncleanStartPref set, and the next start would count a crash.
  if (changed) {
    local_state_->CommitPendingWrite();
  }
}

void StartupBoostManager::MarkCleanExit() {
  if (!background_launch_ || settled_ ||
      !local_state_->GetBoolean(kBackgroundUncleanStartPref)) {
    return;
  }
  local_state_->SetBoolean(kBackgroundUncleanStartPref, false);
  // As in Settle(): a kill on the way out must not count as a crash.
  local_state_->CommitPendingWrite();
}

void StartupBoostManager::StartSettleTimer() {
  const base::TimeDelta elapsed = base::Time::Now() - launch_time_;
  settle_timer_.Start(
      FROM_HERE, std::clamp(kSettleDelay - elapsed, base::TimeDelta(),
                            kSettleDelay),
      base::BindOnce(&StartupBoostManager::Settle, base::Unretained(this)));
}

void StartupBoostManager::StartRequestBlockingExtensions(
    base::WeakPtr<Profile> profile) {
  // The deferral is over, which started all of them, or the process waits no
  // more. A window that opened first doesn't end it: it holds the others back
  // until its first frame, and these start now, before its pages load.
  if (!profile || !ShouldDeferExtensionStartup() ||
      browser_shutdown::IsTryingToQuit()) {
    return;
  }
  extensions::ProcessManager* process_manager =
      extensions::ProcessManager::Get(profile.get());
  extensions::ExtensionRegistry* registry =
      extensions::ExtensionRegistry::Get(profile.get());
  if (!process_manager || !registry) {
    return;
  }
  // What ProcessManager::CreateStartupBackgroundHosts() does for these alone.
  // When the window opens, it skips their pages, which exist
  // (ProcessManager::CreateBackgroundHost() makes one per extension), and sends
  // them runtime.onStartup with the others.
  for (const scoped_refptr<const extensions::Extension>& extension :
       registry->enabled_extensions()) {
    if (extensions::BackgroundInfo::HasPersistentBackgroundPage(
            extension.get()) &&
        extension->permissions_data()->HasAPIPermission(
            extensions::mojom::APIPermissionID::kWebRequestBlocking)) {
      process_manager->CreateBackgroundHost(
          extension.get(),
          extensions::BackgroundInfo::GetBackgroundURL(extension.get()));
    }
  }
}

void StartupBoostManager::StartDeferredExtensions() {
  // Whichever of the first frame, the timer or the end of the wait comes
  // first.
  deferred_extensions_timer_.Stop();
  // From now on ShouldDeferExtensionStartup() is false, so the calls below
  // start what they find held back, and so does a profile that loads later.
  g_extension_deferral_over = true;
  // A process on its way out starts nothing; if it stays after all (a quit
  // cancelled), the next window starts them.
  if (!background_launch_ || deferred_extensions_started_ || IsOnItsWayOut()) {
    return;
  }
  deferred_extensions_started_ = true;
  TRACE_EVENT0("browser,startup",
               "StartupBoostManager::StartDeferredExtensions");
  VLOG(1) << "startup boost: starting the held back extensions";
  // ChromeProcessManagerDelegate::OnProfileAdded() does the same for a profile
  // that loads. ProcessManager starts its extensions once, whoever asks.
  ProfileManager* profile_manager = g_browser_process->profile_manager();
  if (!profile_manager) {
    return;
  }
  for (Profile* profile : profile_manager->GetLoadedProfiles()) {
    if (extensions::ProcessManager* process_manager =
            extensions::ProcessManager::Get(profile)) {
      process_manager->MaybeCreateStartupBackgroundHosts();
    }
  }
}

void StartupBoostManager::StartDeferredExtensionsAfterFirstFrame(
    BrowserWindowInterface* browser) {
  if (deferred_extensions_timer_.IsRunning()) {
    return;  // A window before this one is on its way to the screen.
  }
  TRACE_EVENT0("browser,startup",
               "StartupBoostManager::StartDeferredExtensionsAfterFirstFrame");
  VLOG(1) << "startup boost: the extensions wait for the first frame";
  deferred_extensions_timer_.Start(
      FROM_HERE, kDeferredExtensionsFallbackDelay,
      base::BindOnce(
          [](StartupBoostManager* manager) {
            VLOG(1) << "startup boost: no first frame within "
                    << kDeferredExtensionsFallbackDelay;
            manager->StartDeferredExtensions();
          },
          base::Unretained(this)));
  // The compositor exists from the widget's creation, in Browser::Create(), and
  // makes its first frame once Widget::Show() has made it visible. A
  // compositor that goes before it presents a frame drops the callback, and
  // the timer starts them.
  ui::BaseWindow* window = browser ? browser->GetWindow() : nullptr;
  views::Widget* widget =
      window
          ? views::Widget::GetWidgetForNativeWindow(window->GetNativeWindow())
          : nullptr;
  ui::Compositor* compositor = widget ? widget->GetCompositor() : nullptr;
  if (!compositor) {
    return;
  }
  compositor->RequestSuccessfulPresentationTimeForNextFrame(
      base::IgnoreArgs<const viz::FrameTimingDetails&>(base::BindOnce(
          [](base::WeakPtr<StartupBoostManager> manager) {
            if (!manager) {
              return;
            }
            VLOG(1) << "startup boost: the first frame is on the screen";
            // The presentation callback runs inside DoComposite() while
            // drawing the frame; post out so creating ExtensionHosts and
            // WebContents never runs reentrantly mid-draw.
            base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
                FROM_HERE,
                base::BindOnce(&StartupBoostManager::StartDeferredExtensions,
                               manager));
          },
          weak_factory_.GetWeakPtr())));
}

void StartupBoostManager::StartUpdateChecks() {
#if BUILDFLAG(IS_LINUX) || BUILDFLAG(IS_WIN)
  // Chromium's own check, BrowserProcessImpl::OnAutoupdateTimer(), runs every
  // six hours and restarts with chrome::AttemptRestartWithMode(), which sets
  // kWasRestarted and keeps session data. This one finds a new binary within
  // a minute and starts it as a window's close does.
  update_check_timer_.Start(
      FROM_HERE, kUpdateCheckInterval,
      base::BindRepeating(&StartupBoostManager::CheckForUpdate,
                          base::Unretained(this)));
#endif
#if BUILDFLAG(IS_WIN)
  // At once: notes the new_chrome.exe this process starts with, if any.
  CheckForUpdate();
#endif
}

void StartupBoostManager::StopUpdateChecks() {
  update_check_timer_.Stop();
  update_check_weak_factory_.InvalidateWeakPtrs();
  update_check_pending_ = false;
}

void StartupBoostManager::CheckForUpdate() {
#if BUILDFLAG(IS_LINUX) || BUILDFLAG(IS_WIN)
  if (update_check_pending_) {
    return;
  }
  update_check_pending_ = true;
  // Disk access, as in BrowserProcessImpl::OnAutoupdateTimer().
  constexpr base::TaskTraits kTraits = {
      base::MayBlock(), base::TaskPriority::BEST_EFFORT,
      base::TaskShutdownBehavior::CONTINUE_ON_SHUTDOWN};
#if BUILDFLAG(IS_LINUX)
  // upgrade_util::IsUpdatePendingRestart() reads the binary's modification
  // time, saved by ChromeBrowserMainParts at the start, and compares it with
  // the file's now.
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, kTraits, base::BindOnce(&upgrade_util::IsUpdatePendingRestart),
      base::BindOnce(&StartupBoostManager::OnUpdateCheckResult,
                     update_check_weak_factory_.GetWeakPtr()));
#else
  // upgrade_util::IsUpdatePendingRestart() looks for new_chrome.exe next to
  // chrome.exe.
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, kTraits, base::BindOnce(&GetPendingUpdateTime),
      base::BindOnce(&StartupBoostManager::OnPendingUpdateTime,
                     update_check_weak_factory_.GetWeakPtr()));
#endif
#endif
}

#if BUILDFLAG(IS_WIN)
void StartupBoostManager::OnPendingUpdateTime(base::Time pending_update_time) {
  if (!pending_update_at_start_) {
    // The first check. A new_chrome.exe that is there already survived the
    // swaps at the last exit and at this start: Chromium's swap of a
    // system-wide install needs Google Update. Relaunching for it again would
    // not put it in place either, only start a background process every
    // minute. It goes in at the next window's close, if it can.
    update_check_pending_ = false;
    pending_update_at_start_ = pending_update_time;
    return;
  }
  OnUpdateCheckResult(!pending_update_time.is_null() &&
                      pending_update_time != *pending_update_at_start_);
}
#endif

void StartupBoostManager::OnUpdateCheckResult(bool update_pending) {
  update_check_pending_ = false;
  // Still without windows when the reply came, and not on its way out.
  if (!update_pending || !keep_alive_ || !HasNoBrowserWindows() ||
      browser_shutdown::IsTryingToQuit() || !CanRelaunchInBackground()) {
    return;
  }
  // The new binary takes this process's place: it exits cleanly, without a
  // failure for the crash-loop guard, and OnAppTerminating() sets up the
  // background launch, without kWasRestarted. Letting go of the keep-alives
  // ends the process as when Startup boost is turned off:
  // BrowserProcessImpl::Unpin() calls chrome::ShutdownIfNeeded(), which
  // notifies OnAppTerminating() with no shutdown type (kNotValid).
  StopUpdateChecks();
  settle_timer_.Stop();
  relaunching_for_update_ = true;
  MarkCleanExit();
  ReleaseKeepAlives();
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
#if BUILDFLAG(IS_LINUX) || BUILDFLAG(IS_WIN)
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
  // As in OnQuitRequested(): nothing may settle or relaunch from here on, and
  // the held back extensions don't start on the way out.
  settle_timer_.Stop();
  StopUpdateChecks();
  deferred_extensions_timer_.Stop();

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

bool StartupBoostManager::CanRelaunchInBackground() const {
  if (!local_state_->GetBoolean(kEnabledPref) || explicit_quit_) {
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

bool StartupBoostManager::ShouldRelaunchInBackground() const {
  if (!CanRelaunchInBackground()) {
    return false;
  }
  const browser_shutdown::ShutdownType shutdown_type =
      browser_shutdown::GetShutdownType();
  if (relaunching_for_update_) {
    // The background launch let go of its keep-alives for a new binary, and
    // nothing else began a shutdown. It replaces a background process, so the
    // crash-loop guard has no say.
    return shutdown_type == browser_shutdown::ShutdownType::kNotValid;
  }
  // The last window's close, and not a quit through the menu (which also ends
  // in kWindowClose, so explicit_quit_ tells them apart), the session's end
  // (kEndSession), a silent exit (kSilentExit) or a background process that
  // let go of its keep-alives (kNotValid).
  if (shutdown_type != browser_shutdown::ShutdownType::kWindowClose) {
    return false;
  }
  return IsBackgroundLaunchAllowed();
}

bool StartupBoostManager::IsBackgroundLaunchAllowed() const {
  if (local_state_->GetInteger(kBackgroundCrashCountPref) <
      kMaxBackgroundFailures) {
    return true;
  }
  // One more try a day. The try records its own launch time, so if it fails
  // too, the next is a day later; if it settles, the count goes back to 0. A
  // launch time ahead of now means the clock went back, and allows a try.
  const base::Time last_launch =
      local_state_->GetTime(kBackgroundLaunchTimePref);
  const base::Time now = base::Time::Now();
  return last_launch.is_null() || last_launch > now ||
         now - last_launch >= kBackgroundRetryDelay;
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
  // Without its keep-alives the process waits for no one.
  StopUpdateChecks();
  // Moved out first: letting go of the last keep-alive may start the shutdown,
  // which calls back into this object.
  std::unique_ptr<ScopedProfileKeepAlive> profile_keep_alive =
      std::move(profile_keep_alive_);
  std::unique_ptr<ScopedKeepAlive> keep_alive = std::move(keep_alive_);
  profile_keep_alive.reset();
  keep_alive.reset();
#if BUILDFLAG(IS_WIN)
  // The process waits no more: from now on it has the priority of a Zelium
  // without Startup boost. One on its way out keeps it; the manager's
  // destruction restores it before the shutdown.
  if (!IsOnItsWayOut()) {
    background_priority_.Restore();
  }
#endif
  // A process that waits for no window, as Startup boost was turned off and
  // something else keeps it alive, runs its extensions as any process does. One
  // that has begun to shut down starts nothing. Its first window, which lets
  // go of the keep-alives too, starts them once it is on the screen.
  if (!deferred_extensions_timer_.IsRunning()) {
    StartDeferredExtensions();
  }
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

bool IsBackgroundLaunch() {
  static std::optional<bool> background_launch;
  if (!background_launch) {
    PrefService* local_state =
        g_browser_process ? g_browser_process->local_state() : nullptr;
    if (!local_state) {
      return false;
    }
    const base::CommandLine& command_line =
        *base::CommandLine::ForCurrentProcess();
    background_launch = command_line.HasSwitch(::switches::kNoStartupWindow) &&
                        local_state->GetBoolean(kEnabledPref) &&
                        !IsAutomated(command_line);
  }
  return *background_launch;
}

bool ShouldDeferExtensionStartup() {
  if (g_extension_deferral_over || !IsBackgroundLaunch()) {
    return false;
  }
  // The manager ends the deferral once the first window is on the screen.
  // Without one, before it is created or should it be gone, nothing would, so
  // a window ends it at once.
  if (!StartupBoostManager::Get() && !HasNoBrowserWindows()) {
    return false;
  }
#if BUILDFLAG(ENABLE_BACKGROUND_MODE)
  // Chromium's background mode runs background apps without windows.
  if (g_browser_process && g_browser_process->local_state() &&
      g_browser_process->local_state()->GetBoolean(
          prefs::kBackgroundModeEnabled)) {
    return false;
  }
#endif
  return true;
}

void OnBrowserStarting(Profile* profile) {
  PrefService* local_state = g_browser_process->local_state();
  if (!local_state || Instance()) {
    return;
  }
  Instance() = std::make_unique<StartupBoostManager>(local_state, profile,
                                                     IsBackgroundLaunch());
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
  // nothing and is no launch of the user's. Returning true while windowless
  // stops ProcessCommandLineWithProfile() from loading every last-opened
  // profile for nothing.
  if (command_line.HasSwitch(::switches::kNoStartupWindow)) {
    return HasNoBrowserWindows();
  }
#if BUILDFLAG(IS_LINUX)
  // A launch into a process without windows may restore the last session
  // (StartupBrowserCreatorImpl::MaybeAsyncRestore()), whose windows don't pass
  // through OpenTabsInBrowser(), which takes the launch's activation token. Set
  // as the global one, the first window that activates takes it, and the
  // compositor (KWin on Wayland) lets it take the focus.
  if (HasNoBrowserWindows()) {
    if (std::optional<std::string> token =
            base::nix::GetXdgActivationTokenFromCommandLine(command_line)) {
      base::nix::SetActivationToken(std::move(*token));
    }
  }
#endif
  if (manager) {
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
