// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_BACKGROUND_ZELIUM_STARTUP_BOOST_MANAGER_H_
#define CHROME_BROWSER_BACKGROUND_ZELIUM_STARTUP_BOOST_MANAGER_H_

#include <memory>
#include <optional>

#include "base/callback_list.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "build/build_config.h"
#include "chrome/browser/ui/browser_window/public/browser_collection_observer.h"
#include "components/prefs/pref_change_registrar.h"

#if BUILDFLAG(IS_WIN)
#include "chrome/browser/background/zelium/startup_boost_priority_win.h"
#endif

namespace base {
class CommandLine;
}  // namespace base

class BrowserWindowInterface;
class GlobalBrowserCollection;
class PrefRegistrySimple;
class PrefService;
class Profile;
class ScopedKeepAlive;
class ScopedProfileKeepAlive;

namespace zelium::startup_boost {

// The switch that asks a running Zelium to quit, windows and background
// process alike, as the Quit item of the menu does. The launcher's desktop
// entry has it as its "Quit Zelium" action.
inline constexpr char kQuitSwitch[] = "zelium-quit";

// A background launch settles once the user has launched Zelium in it, or
// once it has run this long. A background launch that crashes or ends with a
// window close before that counts towards kMaxBackgroundFailures.
inline constexpr base::TimeDelta kSettleDelay = base::Seconds(30);

// From this many failed background launches in a row on, closing the last
// window starts no new one, until one settles (Zelium started at login),
// Startup boost is turned on again in the settings, or kBackgroundRetryDelay
// has passed since the last one.
inline constexpr int kMaxBackgroundFailures = 2;

// With kMaxBackgroundFailures reached, a window's close starts one background
// launch again once the last one started this long ago, so Startup boost isn't
// off for good where nothing at login lets one settle.
inline constexpr base::TimeDelta kBackgroundRetryDelay = base::Hours(24);

// How often a background launch waiting without windows looks for a new
// binary, which it then starts in its place.
inline constexpr base::TimeDelta kUpdateCheckInterval = base::Seconds(60);

// The extensions a background launch held back start once its first window has
// put its first frame on the screen, or this long after the window was created,
// whichever comes first: a window that is minimized, off screen or headless may
// show no frame for a long time.
inline constexpr base::TimeDelta kDeferredExtensionsFallbackDelay =
    base::Seconds(2);

// Startup boost, Edge's way of making the browser open fast
// (docs/startup-boost.md). Closing the last window lets Zelium exit as usual,
// so data cleared on exit, session cookies and incognito go, and a new binary
// is picked up; then a new Zelium starts at once with --no-startup-window and
// waits in the background, with the profile loaded, until the user opens a
// window. While it waits, extension startup background hosts (other than
// request blockers) are deferred until the first window has shown its first
// frame. One for the browser process, from just before the first windows open
// to the end of the main loop.
class StartupBoostManager : public BrowserCollectionObserver {
 public:
  // `background_launch`: the process was started with --no-startup-window and
  // Startup boost is on, so it is to wait in the background for the user.
  // `profile` is the startup profile, or null without one (profile picker).
  StartupBoostManager(PrefService* local_state,
                      Profile* profile,
                      bool background_launch);
  StartupBoostManager(const StartupBoostManager&) = delete;
  StartupBoostManager& operator=(const StartupBoostManager&) = delete;
  ~StartupBoostManager() override;

  // The manager of the browser process, or null before OnBrowserStarting()
  // and after OnMainMessageLoopEnded().
  static StartupBoostManager* Get();

  // --zelium-quit came from another process: quits as the Quit menu item does
  // and lets go of the background process.
  void Quit();

  // Another process passed its command line on: the user launched Zelium, so
  // a background launch has done its job, settles, and looks for a new binary
  // no more.
  void OnUserLaunch();

  // A quit was asked for (chrome::CloseAllBrowsersAndQuit()) or the session
  // ends: no background launch follows the windows' close.
  void OnQuitRequested();

  // The quit was cancelled at a beforeunload or downloads prompt, so the
  // windows stay and their close is again an ordinary one.
  void OnQuitCancelled();

  // BrowserCollectionObserver:
  void OnBrowserCreated(BrowserWindowInterface* browser) override;

 private:
  // Counts a background launch that never settled nor exited cleanly, and
  // records this launch when it is one. Written at once, as a crash would lose
  // a pending write.
  void RecordStart();

  // The background launch has settled: it is in use or has run kSettleDelay.
  void Settle();

  // The background launch is about to exit cleanly, so the next start must not
  // count it as a crash.
  void MarkCleanExit();

  // Starts the settle timer for what is left of kSettleDelay.
  void StartSettleTimer();

  // Once the extension system of the startup profile is ready: starts the
  // background pages of the extensions that block requests (webRequestBlocking,
  // as uBlock Origin), so they filter the first window's pages from their first
  // request, while the others wait for the window.
  void StartRequestBlockingExtensions(base::WeakPtr<Profile> profile);

  // The background launch's first window has shown its first frame, or it waits
  // for one no more: from now on ShouldDeferExtensionStartup() holds nothing
  // back, and this starts the extensions it held back in every loaded profile,
  // unless the process is on its way out. Idempotent.
  void StartDeferredExtensions();

  // The background launch's first window is created and the extensions wait for
  // it to be on the screen: StartDeferredExtensions() once the window's
  // compositor has presented its first frame, or
  // kDeferredExtensionsFallbackDelay after now, whichever comes first. Starting
  // them in Browser::Create(), as Chromium does, would hold back the window's
  // show and first paint.
  void StartDeferredExtensionsAfterFirstFrame(BrowserWindowInterface* browser);

  // While the background launch waits without windows, it looks for a new
  // binary every kUpdateCheckInterval, off the UI thread.
  void StartUpdateChecks();
  void StopUpdateChecks();
  void CheckForUpdate();
  void OnUpdateCheckResult(bool update_pending);
#if BUILDFLAG(IS_WIN)
  // The modification time of new_chrome.exe, the update the installer left next
  // to chrome.exe, or a null time without one. Only a new_chrome.exe that the
  // first check didn't find already counts: one this process started with is
  // one the swap at the last exit and at this start failed to put in place, and
  // relaunching for it would relaunch every kUpdateCheckInterval.
  void OnPendingUpdateTime(base::Time pending_update_time);
#endif

  void OnEnabledChanged();
  void UpdateAutostart();
  void OnClosingAllBrowsers(bool closing);
  void OnAppTerminating();

  // Whether anything rules out a background launch after this process, whatever
  // ends it.
  bool CanRelaunchInBackground() const;
  // Whether this process's end is to start a background launch.
  bool ShouldRelaunchInBackground() const;
  // Whether the crash-loop guard lets a window's close start a background
  // launch.
  bool IsBackgroundLaunchAllowed() const;

  // Lets go of the background process's keep-alives, after a return to the
  // message loop: letting go may start the shutdown.
  void ReleaseKeepAlivesSoon();
  void ReleaseKeepAlives();

  const raw_ptr<PrefService> local_state_;
  const bool background_launch_;
  const base::Time launch_time_;
  bool settled_ = false;
  bool explicit_quit_ = false;
  // The background launch let go of its keep-alives to start a new binary in
  // its place.
  bool relaunching_for_update_ = false;
  bool update_check_pending_ = false;
#if BUILDFLAG(IS_WIN)
  // What the first check found (OnPendingUpdateTime()).
  std::optional<base::Time> pending_update_at_start_;
#endif
  // StartDeferredExtensions() has started the held back extensions.
  bool deferred_extensions_started_ = false;

  std::unique_ptr<ScopedKeepAlive> keep_alive_;
  std::unique_ptr<ScopedProfileKeepAlive> profile_keep_alive_;

#if BUILDFLAG(IS_WIN)
  // EcoQoS while the background launch waits without windows, the normal
  // priority from the user's launch or the first window on.
  BackgroundPriority background_priority_;
#endif

  PrefChangeRegistrar registrar_;
  base::OneShotTimer settle_timer_;
  base::RepeatingTimer update_check_timer_;
  // Runs while the extensions wait for the first window's first frame
  // (StartDeferredExtensionsAfterFirstFrame()).
  base::OneShotTimer deferred_extensions_timer_;
  base::CallbackListSubscription closing_all_browsers_subscription_;
  base::CallbackListSubscription app_terminating_subscription_;
  base::ScopedObservation<GlobalBrowserCollection, BrowserCollectionObserver>
      browser_collection_observation_{this};
  // Invalidated when the update checks stop, so a check's reply that comes
  // after it does nothing.
  base::WeakPtrFactory<StartupBoostManager> update_check_weak_factory_{this};
  base::WeakPtrFactory<StartupBoostManager> weak_factory_{this};
};

// The functions Chromium's files call, through startup_boost_hooks.h.

// Registers the prefs of startup_boost_prefs.h in Local State.
void RegisterLocalStatePrefs(PrefRegistrySimple* registry);

// Whether `command_line` asks Zelium to quit (--zelium-quit). A process that
// starts with it finds no Zelium to quit and exits before it loads a profile.
bool IsQuitCommandLine(const base::CommandLine& command_line);

// Whether this process is a background launch: started with
// --no-startup-window while Startup boost is on, and not driven by a script.
// Decided at the first call that finds Local State (while the startup profile
// loads, in PreMainMessageLoopRunImpl() at the latest) and the same for the
// whole process. A background launch skips GetLastOpenedProfiles() so extra
// profiles wait until the user launches Zelium.
bool IsBackgroundLaunch();

// Whether the extensions' background pages, and the runtime.onStartup event
// that wakes the others, are held back
// (ChromeProcessManagerDelegate::DeferCreatingStartupBackgroundHosts()): in a
// background launch, until its first window has shown its first frame (at most
// kDeferredExtensionsFallbackDelay after the window's creation), or it waits
// for a window no more. Still true while Browser::Create() tells the observers
// of GlobalBrowserCollection about the first window, so
// ChromeProcessManagerDelegate::OnBrowserCreated() starts nothing then,
// whatever the order of the observers; the manager starts them all. The startup
// profile loads before the manager exists, so this does without it; a window
// without a manager to start them ends the deferral.
bool ShouldDeferExtensionStartup();

// Creates the manager, just before the browser opens its first windows.
// `profile` is the startup profile, or null.
void OnBrowserStarting(Profile* profile);

// Destroys the manager, as the main loop has ended.
void OnMainMessageLoopEnded();

// A command line that another process passed on. Returns true when it asked
// Zelium to quit, which it now does, and nothing else is to be done with it.
bool HandleCommandLineFromAnotherProcess(const base::CommandLine& command_line);

// See StartupBoostManager::OnQuitRequested() and OnQuitCancelled().
void OnQuitRequested();
void OnQuitCancelled();

}  // namespace zelium::startup_boost

#endif  // CHROME_BROWSER_BACKGROUND_ZELIUM_STARTUP_BOOST_MANAGER_H_
