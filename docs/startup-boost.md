# Startup boost

Edge's way of making the browser open fast, on Linux. Closing the last window lets Zelium exit as
usual; then a new Zelium starts at once with `--no-startup-window` and waits in the background,
with its profile loaded, until the user opens a window. The next launch only passes its command
line to that process, through the process singleton, and a window opens without the start-up of
the browser process and the profile. While it waits, the process holds one profile and only the
extensions that block requests ([below](#memory-while-waiting)).

Settings → System:

| Setting | Pref (Local State) | Default |
| --- | --- | --- |
| Startup boost | `zelium.startup_boost.enabled` | off |
| Start in background at login | `zelium.startup_boost.launch_at_login` | off; greyed out while Startup boost is off |

Both are prefs of Local State, not of a profile: the background process belongs to the user data
directory, as the process singleton does. The second toggle keeps its value while the first is
off, and the autostart entry follows `enabled && launch_at_login`: turning Startup boost off
removes the entry, turning it on again with the second toggle on writes it again.

## Exit, then relaunch

The process that had the windows exits in full, as without Startup boost. Edge does the same, and
it is what keeps the feature from changing anything else:

- Data cleared on exit, session cookies, incognito windows and their data go, as on every exit.
- A new binary, from an update or a new build unpacked over the old one, is what the new process
  runs.
- Leaks and fragmentation of a long session go with the process.

The relaunch is Chromium's own background restart, the one `chrome::AttemptRestartWithMode(
RelaunchMode::kBackground)` sets up, without that function: it also calls `SaveSessionState()`
and `SetForceKeepSessionState()`, which keep session cookies and the data cleared on exit, and
it quits all windows itself. Instead, `StartupBoostManager::OnAppTerminating()` sets
`kRestartLastSessionOnShutdown` and `kRestartInBackgroundOnShutdown` in Local State when the
browser is about to exit after its last window closed. `ShutdownPreThreadsStop()` reads and clears
both, and `browser_shutdown` relaunches the binary with the process's switches,
`--no-startup-window` added and those that open something (`--app`, `--incognito`, URLs, ...)
taken out (`GetRelaunchCommandLine()`, `kSwitchesToRemoveOnAutorestart`). `kWasRestarted` is not
set: it would make the new process restore the last session in windows of its own.

Only `ShutdownPreThreadsStop()` reads the two restart prefs, and it clears them. A shutdown that
hangs or is killed after `OnAppTerminating()` leaves them set, and they would turn the next restart
(chrome://restart, an update) into a background one, or keep Startup boost from relaunching at all
(a pending restart rules it out, see below). The manager clears both when it is created, unless a
quit has begun by then.

A process started with `--no-startup-window` while Startup boost is on holds two keep-alives,
the origins Chromium's own background mode uses (`KeepAliveOrigin::BACKGROUND_MODE_MANAGER`,
`ProfileKeepAliveOrigin::kBackgroundMode`, so `keep_alive_types.h`, which most of the browser
includes, is unchanged): one for the browser process, one for the startup profile. The first
window lets go of them, after a return to the message loop; from then on the windows keep the
process alive, as in any Zelium, and closing the last one starts the cycle again. Turning
Startup boost off lets go of them too, and so does a quit.

When the user launches Zelium into a process without windows and "Continue where you left off" is
on, `StartupBrowserCreatorImpl::MaybeAsyncRestore()` restores the session, and its windows never
pass through `OpenTabsInBrowser()`, which hands the launch's XDG activation token to the window.
`HandleCommandLineFromAnotherProcess()` sets that token (`--xdg-activation-token`, or
`--desktop-startup-id`) as the global one (`base::nix::SetActivationToken()`) whenever no browser
window is open, so the first window that activates takes it and KWin on Wayland gives it the focus.
`OpenTabsInBrowser()` takes the global token too, so it never lingers for a later window.

## Memory while waiting

A background launch may wait for hours, so it loads one profile and starts few extensions.
`IsBackgroundLaunch()` tells it apart: `--no-startup-window` with Startup boost on and no script
driving the browser, decided from Local State and the command line at the first call (while the
first profile loads) and the same for the whole process; the manager is made with it.

**One profile.** `ChromeBrowserMainParts::PreMainMessageLoopRunImpl()` loads the startup profile
(the last used one) and, for a cold start, every profile that had windows at the last exit
(`ProfileManager::GetLastOpenedProfiles()`). A background launch skips the second: each of those
profiles would stay loaded until a window of its own opened
(`ProfileKeepAliveOrigin::kWaitingForFirstBrowserWindow`), with its extensions, for nothing, as a
background launch opens no window. They load when the user launches Zelium:
`StartupBrowserCreator::ProcessCommandLineWithProfile()` finds no window, calls
`GetLastOpenedProfiles()` itself and restores their windows as a cold start does. A normal launch,
and a launch into a process that has a window, are unchanged.

**Extensions with the first window.**
`ChromeProcessManagerDelegate::DeferCreatingStartupBackgroundHosts()` returns true for a profile
that isn't off the record while `ShouldDeferExtensionStartup()`: a background launch without a
window, unless Chromium's own "Continue running background apps" (`kBackgroundModeEnabled`) is on.
`ProcessManager::MaybeCreateStartupBackgroundHosts()` then neither creates the persistent
background pages nor sends `runtime.onStartup`, which wakes every event page and service worker
that listens for it. The deferral has to come from a hook, not from the manager: the extension
system of the startup profile is ready, and `OnProfileAdded()` asks for its background pages,
inside `CreateInitialProfile()`, before the manager exists.

Chromium asks again when a profile loads (`OnProfileAdded()`) and when a window opens
(`ChromeProcessManagerDelegate::OnBrowserCreated()`, for the window's profile). Both the delegate
and the manager observe `GlobalBrowserCollection`, but the order doesn't matter:
`GlobalBrowserCollection::OnBrowserCreated()` adds the window to the collection before it tells
any observer, so `ShouldDeferExtensionStartup()` is already false when the delegate asks. The
manager's `OnBrowserCreated()` then starts the held back extensions of every other loaded profile
(`StartDeferredExtensions()`, which calls `MaybeCreateStartupBackgroundHosts()` for each: it starts
a profile's extensions once, whoever asks), and from then on nothing is held back, also when the
windows close again and the process stays. The same happens when the process waits for no window
any more but goes on running: Startup boost turned off while something else keeps it alive. A
process on its way out (a quit, the shutdown, a new binary) starts nothing; should it stay after
all, its next window starts them. A launch that shows only the profile picker opens no browser
window, so the extensions wait on until one opens.

An extension that loads after the extension system is ready doesn't pass through
`MaybeCreateStartupBackgroundHosts()`: `--load-extension`, which `UnpackedInstaller` finishes
after `ready()`, an external or delayed install, an update, a reload or an enable reach
`ProcessManager::OnExtensionLoaded()`, which creates a persistent page at once. A hunk there holds
that page back too, under the same condition `MaybeCreateStartupBackgroundHosts()` would defer
on now: the profile's startup pages don't exist yet (`startup_background_hosts_created_`), the
profile isn't off the record, background pages are allowed for it, and the delegate defers. Each
of those deferrals ends with another `MaybeCreateStartupBackgroundHosts()` (the window,
`StartDeferredExtensions()`, or `OnProfileAdded()` for a profile still being initialized), and its
`CreateStartupBackgroundHosts()` goes through all enabled extensions, so the page starts with the
others and gets their `runtime.onStartup`. Once the startup pages exist, off the record (incognito
and guest contexts, whose process managers get the original profile's loads), and for profiles
that may have no background pages, the hunk changes nothing.

Event pages and MV3 service workers still wake on events while the process waits (an alarm, a
message, a profile's extension installed or updated). Deferred MV2 persistent pages other than
request blockers have no listeners while they wait, so one-shot events like alarms or idle-state
changes are missed until the first window opens (runtime messages wait in `LazyBackgroundTaskQueue`
until then); saving their renderer processes is the main memory win.

**Extensions that block requests, at once.** A `webRequestBlocking` listener filters only what it
sees, and a page that the first window loads before the extension has started goes through
unfiltered. Once the startup profile's extension system is ready,
`StartRequestBlockingExtensions()` creates the background page of every enabled extension that has
a persistent background page and the `webRequestBlocking` permission
(`ProcessManager::CreateBackgroundHost()`), uBlock Origin among them: Helium's component, MV2 with
`background.html`, which `ComponentLoader::LoadAll()` loads before `ready()`. One that loads later
(an update, a reload, an unpacked one) starts at once: the hunk in `OnExtensionLoaded()` passes
over extensions with `webRequestBlocking`. Event pages can't use webRequest at all
(`kWebRequestConflictsWithLazyBackground`), and the service workers of MV3 extensions register their listeners for the browser to wake them.
When the window opens, `CreateStartupBackgroundHosts()` passes over their pages, which exist
(`CreateBackgroundHost()` makes one per extension and returns early for another), and sends them
`runtime.onStartup` with the others: once, when the window opens rather than at the start. Its
`DispatchOnStartupEventImpl()` queues the event until a page that is still loading has loaded.

That page's navigation tells `SpareRenderProcessHostManager` about the profile when it commits
(`NotifySpareManagerAboutRecentlyUsedSiteInstance()`), so with site isolation for all sites and
`kSpareRendererForSitePerProcess`, as on the desktop, a spare renderer waits for the profile too,
and the first tab takes it. Without such an extension there is no spare, and the first tab starts
its own renderer.

## A new binary while waiting

A background process that waits a long time without windows would go on running the old binary
after an update or a new build unpacked over it. While it holds its keep-alives, it checks every
60 seconds (`kUpdateCheckInterval`) whether the binary changed, with
`upgrade_util::IsUpdatePendingRestart()` (the binary's modification time against the one
`ChromeBrowserMainParts` saved at the start) on a `MayBlock`, `BEST_EFFORT` task. When it changed
and the process still has no windows when the reply comes, the process starts the new binary in its
place, the way a window's close does: it stops its timers, clears `bg_unclean_start` without
counting a failure, and lets go of its keep-alives. `BrowserProcessImpl::Unpin()` then calls
`chrome::ShutdownIfNeeded()`, which notifies `OnAppTerminating()` with no shutdown type
(`kNotValid`), and the manager sets up the background relaunch, again without `kWasRestarted`. The
crash-loop guard has no say there: the relaunch replaces a background process, it doesn't add one.
`chrome::AttemptExit()` would not do: it is a quit (`OnClosingAllBrowsers(true)`).

The checks stop when a window opens, the user launches Zelium, a quit begins, or the process ends.
Chromium's own check, `BrowserProcessImpl::OnAutoupdateTimer()`, runs every six hours and restarts
with `chrome::AttemptRestartWithMode(RelaunchMode::kBackground)`, which sets `kWasRestarted` and
keeps session data; this one gets there first unless the binary changes in the minute before that
timer fires.

## Quit and close

Closing the last window relaunches; quitting does not. Both end with
`browser_shutdown::ShutdownType::kWindowClose`, and by the time the browser terminates
`IsTryingToQuit()` is true for both, so the manager keeps a flag of its own, set by:

- `chrome::AddClosingAllBrowsersCallback()`, called with true by every quit through
  `chrome::AttemptExit()` and its kin: the Quit item of the menu, Ctrl+Shift+Q
  (`chrome::Exit()` → `AttemptUserExit()`), SIGINT and SIGHUP, `ExitIgnoreUnloadHandlers()`, the end
  of the session;
- a hook in `chrome::CloseAllBrowsersAndQuit()`, which doesn't call that callback;
- `--zelium-quit`.

It is cleared by a hook in `BrowserCloseManager::CancelBrowserClose()`: a beforeunload or
downloads prompt that cancels the quit leaves the windows open, and closing them later is an
ordinary close. The callback's false says the same and clears it too; it comes from
`UnloadController::CancelWindowClose()` on every platform when a beforeunload prompt cancels a
window's close (on macOS also from a cancelled termination), but a quit cancelled at the downloads
prompt sends none, hence the hook. A cancelled quit starts the settle timer again for what is left of
the 30 seconds.

No relaunch either when:

- the shutdown is `kEndSession` (logout, SIGTERM) or `kSilentExit`, or a process without windows
  ends (`kNotValid`);
- a restart is already set up (`kRestartLastSessionOnShutdown` is true: chrome://restart, an
  update, a flag change);
- the browser is driven by a script (`--enable-automation`, `--remote-debugging-pipe`,
  `--headless`). `--test-type` is not
  excluded: `scripts/zelium-gui` passes it to every instabox run;
- a loaded profile is marked for deletion;
- the crash-loop guard says so (below).

`--zelium-quit` asks a running Zelium to quit, its background process included, as the Quit item
of the menu does (`chrome::AttemptUserExit()`). The launcher's desktop entry has it as its "Quit
Zelium" action. A process that starts with it and gets the process singleton found no Zelium to
quit: it returns from `PreMainMessageLoopRunImpl()` before it loads a profile, as
`--make-default-browser` does.

## Crash-loop guard

A background process that crashes would be started again by nobody, but one that crashes at the
start of every login would crash at every login, and a background launch that opens a window
itself (an extension, a notification) and closes it again would start the next one at once. Three
prefs of Local State count failed background launches:

| Pref | Meaning |
| --- | --- |
| `zelium.startup_boost.bg_unclean_start` | a background launch is running and hasn't settled or exited cleanly |
| `zelium.startup_boost.bg_launch_time` | when the last background launch started, for the daily retry |
| `zelium.startup_boost.bg_crash_count` | failed background launches in a row |

A background launch settles when the user launches Zelium in it (a command line through the
process singleton without `--no-startup-window`) or after 30 seconds (`kSettleDelay`). It fails
when:

- the next start finds `bg_unclean_start` still set: it crashed, was killed, or the computer went
  off (`RecordStart()`, committed at once, as a crash loses a pending write);
- it ends with a window close before it settled and the user never launched it: something else
  opened that window.

Settling sets the count to 0. Settling and a clean exit write Local State at once, as the start
does: a kill within the next ten seconds, before Local State's own write, would otherwise leave
`bg_unclean_start` set and count a crash. A quit or the process's end stops the settle timer, so a
settle at 30 seconds can't clear a failure that `OnAppTerminating()` has just counted.

From `kMaxBackgroundFailures` (2) failures on, closing the last window starts no background
launch, until one settles (Zelium started at login), Startup boost is turned on again, or a day
(`kBackgroundRetryDelay`) has passed since the last background launch started
(`bg_launch_time`): then one more is tried. It records its own launch time, so if it fails too,
the next try is a day later; if it settles, the count goes back to 0. Without that, Startup boost
would stay off for good wherever "Start in background at login" is off. A launch time ahead of
the clock (the clock went back) allows a try as well. A window of the background process clears `bg_unclean_start` without settling,
so a crash of the browser after that is not the background launch's, and an extension that opens
a window at every start still counts.

The normal cycle never counts: the user closes the last window (the process exits cleanly, a
background launch starts and sets `bg_unclean_start`), launches Zelium (the background launch
settles and clears it), and closes the window again. A quit through the menu clears it too.

## Autostart

`startup_boost_autostart_linux.cc` writes an XDG autostart entry to
`$XDG_CONFIG_HOME/autostart` (`~/.config/autostart`), named per user data directory, so two
profiles directories don't share one: `zelium-startup-boost-<hash of the directory>.desktop`. It
is written and removed off the UI thread (`MayBlock`, `BEST_EFFORT`, `BLOCK_SHUTDOWN`), at every
start and on every change of the two prefs; an unchanged entry isn't rewritten.

```ini
[Desktop Entry]
Type=Application
Name=Zelium
Comment=Preloads Zelium in the background so it opens faster
Exec=/home/user/.local/share/zelium-dev/zelium-dev --user-data-dir=/home/user/.config/zelium-dev --no-startup-window
TryExec=/home/user/.local/share/zelium-dev/zelium-dev
Terminal=false
X-GNOME-Autostart-enabled=true
X-GNOME-Autostart-Delay=15
```

`Exec` runs, in this order:

1. `$ZELIUM_LAUNCHER`, which `scripts/pack`'s launcher sets to its own path, so the login starts
   the browser with the launcher's user data directory, flags and `HELIUM_DESKTOP`;
2. `$CHROME_WRAPPER`, which Helium's wrapper script sets;
3. the binary itself.

Then `--user-data-dir`, only when the process was given one: an explicit `--user-data-dir` also
changes the window's class. The launcher passes its own before the arguments it is given, and the
last `--user-data-dir` wins, so a profile started through the launcher with a directory of its own
starts that directory at login, not the launcher's. Under the launcher the process always has the
switch, so the entry always names the directory, the same one in the usual case.

Arguments are quoted as the Desktop Entry Specification's Exec key asks. `TryExec` makes the
desktop skip the entry once the program is gone. `X-GNOME-Autostart-Delay` lets the desktop come
up first on GNOME; KDE and systemd's `xdg-autostart-generator` ignore it.

## Files

- `chromium/chrome/browser/background/zelium/`: `startup_boost_manager.{h,cc}` (the manager and
  the hooks' definitions), `startup_boost_autostart_linux.{h,cc}`, `startup_boost_prefs.h`,
  `startup_boost_hooks.h` (what Chromium's files call), `BUILD.gn`.
- `patches/zelium/startup-boost.patch`: the hooks in `chrome_browser_main.cc` (creation before the
  first windows, destruction after the main loop, `--zelium-quit` without a running Zelium, no
  last opened profiles in a background launch), `chrome_process_manager_delegate.cc` (extensions
  wait for the first window), `extensions/browser/process_manager.cc` (so do those that load
  later), `application_lifetime_desktop.cc`, `browser_close_manager.cc`,
  `startup_browser_creator.cc` (`--zelium-quit` from another process), `browser_prefs.cc`; the
  toggles in `system_page`.
- `zelium_prefs.h` (the settings page may set both prefs), `zelium_settings_strings.h`,
  `zelium_strings.grdp`.
- `scripts/pack`: `ZELIUM_LAUNCHER` in the launcher, the "Quit Zelium" action in the desktop
  entry. Its id is `quit`, lowercase like the entry's other actions; the name is what menus show.

## Not covered yet

- Opening a window in a background process restores the last session when the user has "Continue
  where you left off" on: the process has no windows, as on a cold start. It isn't checked yet
  whether the restore happens exactly once.
- Between the old process's exit and the new one taking the process singleton there is a short
  window where a launch starts a third process; that one gets the singleton or forwards to the new
  one.
- A background process still uses memory while it waits: the browser process, the startup
  profile, the pages of the extensions that block requests and the spare renderer they bring. How
  much, against a background process that started every extension, isn't measured yet.
- The last window's close is `kWindowClose` only when nothing but windows keeps the browser alive
  (`UnloadController`: `IsKeepingAliveOnlyByBrowserOrigin()`). With a background app of Chromium's
  background mode, or another keep-alive held at that moment, the process stays or ends later with
  no shutdown type, and no background launch follows. The same keep-alive keeps a background
  process that found a new binary from exiting; it starts the new binary once that keep-alive goes,
  unless a window opens first.
- "Continue running background apps" (`kBackgroundModeEnabled`) turned on by a policy while a
  background launch waits ends the deferral, but nothing asks for the held back pages then: they
  start with the first window or a profile that loads. Extensions that load after that start at
  once.
- No unit tests yet. To check by hand, on the instabox: the close, relaunch, open, close cycle;
  Quit from the menu and from the desktop entry; a killed background process twice in a row; the
  autostart entry on KDE; a new build unpacked while a background process waits; the focus of a
  restored session's window on KWin; the extensions' processes in the task manager before and
  after the first window (uBlock Origin alone, then all of them), and uBlock Origin blocking on the
  first window's pages; a launch with two profiles open at the last exit; an unpacked extension
  with a persistent page (`--load-extension`) in a background launch, with no process until the
  first window.
