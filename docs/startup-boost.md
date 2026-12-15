# Startup boost

Edge's way of making the browser open fast, on Linux. Closing the last window lets Zelium exit as
usual; then a new Zelium starts at once with `--no-startup-window` and waits in the background,
with its profile loaded, until the user opens a window. The next launch only passes its command
line to that process, through the process singleton, and a window opens without the start-up of
the browser process and the profile.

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

A process started with `--no-startup-window` while Startup boost is on holds two keep-alives,
the origins Chromium's own background mode uses (`KeepAliveOrigin::BACKGROUND_MODE_MANAGER`,
`ProfileKeepAliveOrigin::kBackgroundMode`, so `keep_alive_types.h`, which most of the browser
includes, is unchanged): one for the browser process, one for the startup profile. The first
window lets go of them, after a return to the message loop; from then on the windows keep the
process alive, as in any Zelium, and closing the last one starts the cycle again. Turning
Startup boost off lets go of them too, and so does a quit.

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
ordinary close. The callback's false, which would say the same, is sent on macOS only.

No relaunch either when:

- the shutdown is `kEndSession` (logout, SIGTERM) or `kSilentExit`, or a process without windows
  ends (`kNotValid`);
- a restart is already set up (`kRestartLastSessionOnShutdown` is true: chrome://restart, an
  update, a flag change);
- the browser is driven by a script (`--enable-automation`, `--headless`). `--test-type` is not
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
| `zelium.startup_boost.bg_launch_time` | when it started, for diagnosis |
| `zelium.startup_boost.bg_crash_count` | failed background launches in a row |

A background launch settles when the user launches Zelium in it (a command line through the
process singleton without `--no-startup-window`) or after 30 seconds (`kSettleDelay`). It fails
when:

- the next start finds `bg_unclean_start` still set: it crashed, was killed, or the computer went
  off (`RecordStart()`, committed at once, as a crash loses a pending write);
- it ends with a window close before it settled and the user never launched it: something else
  opened that window.

Settling sets the count to 0. From `kMaxBackgroundFailures` (2) failures on, closing the last
window starts no background launch, until one settles (Zelium started at login) or Startup boost
is turned on again. A window of the background process clears `bg_unclean_start` without settling,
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
Exec=/home/user/.local/share/zelium-dev/zelium-dev --no-startup-window
TryExec=/home/user/.local/share/zelium-dev/zelium-dev
Terminal=false
X-GNOME-Autostart-enabled=true
X-GNOME-Autostart-Delay=15
```

`Exec` runs, in this order:

1. `$ZELIUM_LAUNCHER`, which `scripts/pack`'s launcher sets to its own path, so the login starts
   the browser with the launcher's user data directory, flags and `HELIUM_DESKTOP`;
2. `$CHROME_WRAPPER`, which Helium's wrapper script sets;
3. the binary itself, with `--user-data-dir` only when the process was given one: an explicit
   `--user-data-dir` also changes the window's class.

Arguments are quoted as the Desktop Entry Specification's Exec key asks. `TryExec` makes the
desktop skip the entry once the program is gone. `X-GNOME-Autostart-Delay` lets the desktop come
up first on GNOME; KDE and systemd's `xdg-autostart-generator` ignore it.

## Files

- `chromium/chrome/browser/background/zelium/`: `startup_boost_manager.{h,cc}` (the manager and
  the hooks' definitions), `startup_boost_autostart_linux.{h,cc}`, `startup_boost_prefs.h`,
  `startup_boost_hooks.h` (what Chromium's files call), `BUILD.gn`.
- `patches/zelium/startup-boost.patch`: the hooks in `chrome_browser_main.cc` (creation before the
  first windows, destruction after the main loop, `--zelium-quit` without a running Zelium),
  `application_lifetime_desktop.cc`, `browser_close_manager.cc`, `startup_browser_creator.cc`
  (`--zelium-quit` from another process), `browser_prefs.cc`; the toggles in `system_page`.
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
- A background process uses memory while it waits: the profile, the extensions' background pages.
- The last window's close is `kWindowClose` only when nothing but windows keeps the browser alive
  (`UnloadController`: `IsKeepingAliveOnlyByBrowserOrigin()`). With a background app of Chromium's
  background mode, or another keep-alive held at that moment, the process stays or ends later with
  no shutdown type, and no background launch follows.
- No unit tests yet. To check by hand, on the instabox: the close, relaunch, open, close cycle;
  Quit from the menu and from the desktop entry; a killed background process twice in a row; the
  autostart entry on KDE.
