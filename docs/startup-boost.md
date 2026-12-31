# Startup boost

Edge's way of making the browser open fast, on Linux and Windows ([below](#windows)). Closing the
last window lets Zelium exit as usual; then a new Zelium starts at once with `--no-startup-window`
and waits in the background, with its profile loaded, until the user opens a window. The next
launch only passes its command line to that process, through the process singleton, and a window
opens without the start-up of the browser process and the profile. On Linux the launcher does even
that without the browser binary: `zelium-launch` talks to the process singleton itself, in about
3 ms ([below](#zelium-launch)). While it waits, the process holds one profile and only the
extensions that block requests ([below](#memory-while-waiting)), and those it holds back start once
the first window is on the screen.

Settings → System, on Linux and Windows:

| Setting | Pref (Local State) | Default |
| --- | --- | --- |
| Startup boost | `zelium.startup_boost.enabled` | off |
| Start in background at login | `zelium.startup_boost.launch_at_login` | off; greyed out while Startup boost is off |

Both are prefs of Local State, not of a profile: the background process belongs to the user data
directory, as the process singleton does. The second toggle keeps its value while the first is
off, and the autostart entry follows `enabled && launch_at_login`: turning Startup boost off
removes the entry, turning it on again with the second toggle on writes it again.

## Profile selection on Linux

Settings → General → Default profile selects the profile used for an ordinary launch
and for Startup boost. The default tracks the last used unprotected profile. An explicit
choice takes precedence. Closing a window opened with a profile shortcut does not pin the
background restart to that shortcut. If all profiles are protected, the background launch
exits and an ordinary launch shows the profile picker.

Settings → Profiles → Profile network protection lists profiles from the profile
attributes store. Close the profile you want to protect, then select its VPN interface
from another profile. The interface must exist when you assign it. A loaded profile keeps
its current policy until it unloads. If a background service keeps it loaded, quit the
browser and open only the profile used for configuration.

A protected profile requires manual selection in the profile menu or picker, even when
the interface is up. Startup boost, session recovery and command-line selection cannot
grant permission to load it. The check runs before profile creation. A matching interface
must be running and have an IPv4 or IPv6 address.

The Linux network service uses `SO_BINDTODEVICE` for the profile's TCP and UDP client
sockets. Zelium never asks for administrator privileges or changes system routes.
If the kernel refuses the binding, the connection fails. New sockets bind by name
again after a reconnect. Failed requests may need a reload.

Before connecting, Zelium compares the local addresses Linux selects for the same
destination with and without the device binding. Two temporary UDP sockets perform
the lookups without sending data. A failed lookup or a mismatch blocks the connection.
With split tunneling, keep Zelium inside the VPN. A destination routed outside it may
be unavailable in a protected profile, even when the interface is up.

For protected TCP connections the existing Chromium network service sends a copy
of the bound socket descriptor to the browser over Mojo before calling `connect()`.
The browser verifies the device and socket state on its IO thread. A missing
acknowledgement, a refused descriptor or the limit of 256 pending handshakes
across profiles blocks the attempt. This adds one local round trip for each new
protected TCP connection. Ordinary profiles skip this step.

The browser releases its copy when the connection succeeds or fails. If the
request is cancelled or the network service crashes during the handshake, the
browser keeps its copy until Linux reports completion or failure. This lets
Linux handle a delayed reply on the bound socket. The kernel can retransmit a
SYN through the tunnel during that time. No extra process or service is started.

During a normal exit, Chromium stops the network service before the browser IO
thread. That thread hands only the descriptors of unfinished protected TCP
handshakes to the browser's exit manager. Profile cleanup and any Startup boost
relaunch can proceed. At final exit the old process waits for Linux to complete
or time out those attempts in parallel. There is no fixed delay if none are
pending. An unreachable server can keep the old process visible in a process
list for the duration of the kernel's TCP retry timeout, even after the windows
have closed. No page data is sent by this cleanup.

The profile uses a separate built-in DNS resolver. On Linux with D-Bus,
Zelium reads NetworkManager's `DnsManager.Configuration` for the selected
interface and updates the profile's network contexts on changes. Other profiles
keep their own resolver settings. If no interface-specific configuration is
available, the built-in resolver uses system-configured nameserver addresses
with the same socket restrictions. A local stub or a DNS server on a different
link may therefore be unreachable. DNS does not fall back to a system lookup
or multicast. QUIC, WebTransport, WebRTC P2P sockets, raw socket APIs and proxy
configuration are disabled for these contexts.

When space allows, the profile button shows the required interface. A warning
replaces its name with × for an unavailable interface, DNS for a failed lookup
or ! for a blocked connection. Open the profile menu to see the full status.
The menu and Settings → Profiles identify the current profile and show the
first configured interface DNS server or System DNS. Zelium uses interface
events and navigation results without contacting an external test service.
A DNS error can affect a single hostname. A successful web navigation clears
the error.

This policy identifies an interface by name. It cannot authenticate a VPN provider,
check a server or exit address, or detect forwarding outside the tunnel by the VPN
software. Browser-wide services and programs outside the profile's network context
are outside its scope. Source addresses alone cannot prove which path a packet takes.
Routing can change after the check, and Linux can send a reset outside the tunnel
if a reply arrives after the last socket reference is gone, for example after
a kernel timeout or a forced stop of both processes. Use a
system firewall if even a control packet revealing the destination is unacceptable.

### Checking profile protection on Linux

Run the standalone profile selection and route checks from the repository root.
The route check needs Linux with unprivileged device binding.

```sh
c++ -std=c++20 -Ichromium tests/profile_selection_test.cc -o profile_selection_test
./profile_selection_test
c++ -std=c++20 -Ichromium tests/profile_route_test.cc -o profile_route_test
./profile_route_test
```

For the DNS check, configure a system resolver on another interface and
a different DNS server on the tunnel in NetworkManager. Use fresh hostnames
for each lookup. Verify that only the ordinary profile uses the system resolver
and only the protected profile uses the tunnel resolver. Change the tunnel DNS,
disconnect and reconnect the tunnel, then repeat. Verify that protected queries
never appear on the other interface. Check the profile button, its menu and
Settings → Profiles before and after each change.

Use an isolated network with a tunnel and a second route to a test server.
Capture the server's TCP port on both interfaces for IPv4 and IPv6. Start a
connection with the tunnel preferred, delay the server's reply, then make the
other route preferred and quit while the handshake is pending. Keep the tunnel
up so the reply can still arrive. Check that the direct interface carries no
packets for the test connection, including resets. Repeat with a delay longer
than ten seconds and with all replies dropped. With replies dropped, verify
that the old process exits when the kernel stops retrying. Repeat with an
already completed connection to check that shutdown adds no wait.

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

## zelium-launch

A launch into a running Zelium still starts the browser binary: the dynamic loader maps its
libraries (close to 600 in the component build), `ChromeMain()` sets up crash reporting, ICU, the
feature list and the user data directory, and only then does `ProcessSingleton` find the other
process and send it the command line. In the dev build that took 1.1 to 1.5 s, the
same order as a cold start of the window it was meant to spare.

`zelium-launch` (`zelium_launch_linux.c`) does what `ProcessSingleton::NotifyOtherProcess()` does
there, without the browser: C, libc alone (no libc++, nothing of Chromium's), 18 KB. It runs as
`zelium-launch <browser binary> [arguments...]`; without a binary it prints its usage and exits
with 2. Anything it doesn't handle exactly as the browser would, and anything that goes wrong, ends
in `execv()` of the browser binary with the arguments untouched, which then does what it always
does. So it can only take a launch over, never change one.

1. The arguments, as `base::CommandLine` reads them on POSIX: ASCII whitespace trimmed, `--` ends
   the switches, `--` or `-` starts one, a value only after `=`, the last one wins. Every switch
   has to be one of those a launch from a desktop entry, `xdg-open` or the launchers carries:
   `--user-data-dir`, `--profile-directory`, `--new-window`, `--incognito`,
   `--xdg-activation-token`, `--desktop-startup-id`, `--zelium-quit`, `--no-startup-window`,
   `--disable-accelerated-video-decode`, `--disable-accelerated-video-encode`, `--ozone-platform`,
   `--no-sandbox`, `--test-type`, `--no-first-run`, `--no-default-browser-check`. Any other
   (`--version`, `--help`, `--type`, `--headless`, `--remote-debugging-port`, `--load-extension`,
   ...) goes to the browser, which acts on many of them before the process singleton. Switch names
   are case-sensitive, as in `base::CommandLine`, so `--User-Data-Dir` goes to the browser too.
2. The user data directory, as `InitializeUserDataDir()` finds it: `--user-data-dir=`, else
   `$CHROME_USER_DATA_DIR`, else zelium's default: `$ZELIUM_CONFIG_HOME` unless it is empty, else
   `$XDG_CONFIG_HOME`, else `$HOME/.config`, and `zelium` in it (`zelium.dev`
   unless `OFFICIAL_BUILD`, which the target gets from `//build/config`, as the browser does). As
   in the browser, `--user-data-dir /path` with a space names no directory: the default one is
   used, and `/path` is a URL to open. The browser skips variables that aren't UTF-8; those, and
   every variable beyond ASCII, go to the browser. (Helium's browser made a relative directory of
   an empty `$HELIUM_CONFIG_HOME`; zelium's skips an empty `$ZELIUM_CONFIG_HOME`.) The directory is resolved with `realpath()`, as
   `PathService::OverrideAndCreateIfNeeded()` does; one that doesn't exist has no browser in it.
3. `ConnectSocket()`: `SingletonSocket` and `SingletonCookie` in the directory are symbolic links,
   the cookie next to the socket's target names the same cookie, before `connect()` and after it.
   The socket is non-blocking, as `SetupSocketOnly()` makes it. A stale socket (a browser that was
   killed) refuses the connection; the browser binary then takes the profile over, as it would.
4. The message: `START\0<current directory>\0<browser binary>\0<argument>\0...`, no delimiter after
   the last one, as `NotifyOtherProcessWithTimeout()` writes it, at most 32 KiB
   (`kMaxMessageLength`), in one `send()` (`MSG_NOSIGNAL`), then `shutdown(SHUT_WR)`. The browser
   parses whatever its first read finds, so a message the socket doesn't take at once goes to the
   browser binary.
5. Like `base::nix::ScopedXdgActivationTokenInjector` in the browser, it adds
   `--xdg-activation-token=` with `$XDG_ACTIVATION_TOKEN`, else `$DESKTOP_STARTUP_ID`, whenever one
   is set: at the end of the switches, before a `--`. The receiving browser then hands it to the
   window, and KWin gives the window the focus.
6. The reply: `ACK` and the end of the stream mean the browser took the command line; then it
   prints `Opening in existing browser session.` and exits with 0, as the browser binary does
   (`IDS_USED_EXISTING_BROWSER`, `CHROME_RESULT_CODE_NORMAL_EXIT_PROCESS_NOTIFIED`, which counts
   as a normal exit). `SHUTDOWN` (a browser on its way out), anything else, or nothing within 20 s
   (`kTimeoutInSeconds`) goes to the browser binary. A browser that hangs makes the launch wait
   those 20 s here and again in the browser binary, which then ends the hung one
   (`KillProcessByLockPath()`) and starts in its place, as it does without zelium-launch. If the
   hung browser recovers during the browser binary's wait after zelium-launch already sent the
   command, it may handle both command lines and open two windows.

`ZELIUM_LAUNCH_DISABLE=1` starts the browser binary at once, to tell a problem of zelium-launch from
one of the browser.

Into a background process of the dev build: 3.4 ms from `execv()` of zelium-launch to its exit
(median of 20; 2.4 to 6.3), 5.4 ms through the development build's launcher (a bash script),
against 1.14 s for the browser binary itself. Its message is the browser binary's, byte for byte
the same length; only the token sits after the URLs rather than among the switches, which
`base::CommandLine` reads back the same.

**Where it is.** `executable("zelium_launch")` in `chrome/browser/background/zelium/BUILD.gn`
(Linux only) makes `zelium-launch` next to the browser binary, with `no_default_deps` and without
`//build/config:default_libs`: glibc before 2.34, the Debian sysroot's, has `connect()`, `send()`
and `read()` in libpthread as well, which `-lpthread` would have bound them to. `ldd` shows libc
alone. `//chrome:chrome` has it among its `data_deps` (in `startup-boost.patch`), so a build of
the browser builds it and the browser's `runtime_deps` list `./zelium-launch`.

The development build's launcher (`zelium-dev`) ends in
`exec "$here/zelium-launch" "$here/zelium" ...`, with its own switches before the arguments it
gets. The menu entry, the "Quit Zelium" action and the autostart entry (`$ZELIUM_LAUNCHER`) all go
through it. At login no Zelium runs, so there it finds no `SingletonSocket` and starts the
browser, a millisecond later than before.

**Not in a release yet.** CI packages what `helium-linux` lists, not the `runtime_deps`: its
`package/runtime-files.txt` names the files of the tarball and the AppImage, and
`package/helium-wrapper.sh`, which the tarball, the deb and the rpm start, ends in
`exec "$HERE/helium" "$@"`; the AppImage's `AppRun` (`helium-wrapper-appimage.sh`) runs
`"${HERE}"/opt/helium/helium "$@"`. zelium doesn't change that submodule yet, so a release has
neither the binary nor a wrapper that uses it. It takes `zelium-launch` in `runtime-files.txt` and
the wrappers' last lines as `exec "$HERE/zelium-launch" "$HERE/helium" "$@"` (and the AppImage's
path), falling back to the browser when the file is missing. `CHROME_WRAPPER`, which both set, is
the wrapper or the AppImage itself, so the autostart entry needs nothing more.

## Memory while waiting

A background launch may wait for hours, so it loads one profile and starts few extensions.
`IsBackgroundLaunch()` tells it apart: `--no-startup-window` with Startup boost on and no script
driving the browser, decided from Local State and the command line at the first call (while the
first profile loads) and the same for the whole process; the manager is made with it.

**One profile.** `ChromeBrowserMainParts::PreMainMessageLoopRunImpl()` loads the startup profile
(on Linux, selected as described above) and, for a cold start, eligible profiles that had windows at the last exit
(`ProfileManager::GetLastOpenedProfiles()`). A background launch skips the second: each of those
profiles would stay loaded until a window of its own opened
(`ProfileKeepAliveOrigin::kWaitingForFirstBrowserWindow`), with its extensions, for nothing, as a
background launch opens no window. They load when the user launches Zelium:
`StartupBrowserCreator::ProcessCommandLineWithProfile()` finds no window, calls
`GetLastOpenedProfiles()` itself and restores their windows as a cold start does. A normal launch,
and a launch into a process that has a window, are unchanged.

**Extensions after the first window's first frame.**
`ChromeProcessManagerDelegate::DeferCreatingStartupBackgroundHosts()` returns true for a profile
that isn't off the record while `ShouldDeferExtensionStartup()`: a background launch until its first
window has put its first frame on the screen, unless Chromium's own "Continue running background
apps" (`kBackgroundModeEnabled`) is on.
`ProcessManager::MaybeCreateStartupBackgroundHosts()` then neither creates the persistent
background pages nor sends `runtime.onStartup`, which wakes every event page and service worker
that listens for it. The deferral has to come from a hook, not from the manager: the extension
system of the startup profile is ready, and `OnProfileAdded()` asks for its background pages,
inside `CreateInitialProfile()`, before the manager exists.

Chromium asks again when a profile loads (`OnProfileAdded()`) and when a window opens
(`ChromeProcessManagerDelegate::OnBrowserCreated()`, for the window's profile). The second comes
from `Browser::Create()`, after the window's views are built and before `Widget::Show()`: starting
the extensions there, as Chromium does, put their background pages, the `runtime.onStartup` of
their workers and the processes they start between the user's launch and the window on the screen.
In the dev build under Xvfb (X11, a launch through zelium-launch into a background process
with four waiting extensions: two MV2 persistent pages, two MV3 workers) `StartDeferredExtensions()`
takes 25 to 37 ms of the UI thread, and moving it after the first frame brought the end of the
first window's `Widget::Show()` from 179 to 156 ms after the launch (medians of 7 runs each; the
runs spread over 70 ms and more). So
`ShouldDeferExtensionStartup()` stays true while the first window is created and shown, whatever
the order of the delegate and the manager among the observers of `GlobalBrowserCollection`, and
the manager ends the deferral itself:

- Its `OnBrowserCreated()`, for the first window of a background launch, asks the window's
  compositor (`views::Widget::GetCompositor()`) for the time of its next presented frame
  (`ui::Compositor::RequestSuccessfulPresentationTimeForNextFrame()`). The compositor exists from
  the widget's creation and makes its first frame once `Widget::Show()` has made it visible, so the
  callback comes with the window's first frame on the screen and posts `StartDeferredExtensions()`
  to the UI task runner (out of `DoComposite()`). It starts a timer of two seconds
  (`kDeferredExtensionsFallbackDelay`) too: a window that is minimized, off screen or headless may
  show no frame for a long time, and a compositor that goes first drops the callback.
- Whichever comes first calls `StartDeferredExtensions()`, which stops the timer, ends the deferral
  and calls `MaybeCreateStartupBackgroundHosts()` for every loaded profile, the window's included
  (it starts a profile's extensions once, whoever asks). From then on nothing is held back, also
  when the windows close again and the process stays.
- Under Xvfb (X11) the first frame came 135 to 190 ms after the window's creation and
  80 to 100 ms after the end of its `Widget::Show()`; headless ozone shows no frame, and the timer
  started the extensions after 1.00 s.

The first window also lets go of the background launch's keep-alives, after a return to the
message loop; that starts nothing while the timer runs. Later windows, and windows after the
deferral, wait for nothing. Without a manager, before it is created or after it is gone, nothing
would end the deferral, so there a window ends it at once.

The same happens when the process waits for no window any more but goes on running: Startup boost
turned off while something else keeps it alive. A process on its way out (a quit, the shutdown, a
new binary) starts nothing: `OnAppTerminating()` stops the timer, and `StartDeferredExtensions()`
returns early once a quit or the shutdown has begun, so a first window closed, or a quit, before
its first frame and the timer starts no extension on the way out; should the process stay after
all, its next window starts them. A profile that loads while the extensions wait for the frame is
held back with the others and started with them, or by its own `OnProfileAdded()` if it is still
loading then. A launch that shows only the profile picker opens no browser window, so the
extensions wait on until one opens.

An extension that loads after the extension system is ready doesn't pass through
`MaybeCreateStartupBackgroundHosts()`: `--load-extension`, which `UnpackedInstaller` finishes
after `ready()`, an external or delayed install, an update, a reload or an enable reach
`ProcessManager::OnExtensionLoaded()`, which creates a persistent page at once. A hunk there holds
that page back too, under the same condition `MaybeCreateStartupBackgroundHosts()` would defer
on now: the profile's startup pages don't exist yet (`startup_background_hosts_created_`), the
profile isn't off the record, background pages are allowed for it, and the delegate defers. Each
of those deferrals ends with another `MaybeCreateStartupBackgroundHosts()`
(`StartDeferredExtensions()`, or `OnProfileAdded()` for a profile still being initialized), and its
`CreateStartupBackgroundHosts()` goes through all enabled extensions, so the page starts with the
others and gets their `runtime.onStartup`. Once the startup pages exist, off the record (incognito
and guest contexts, whose process managers get the original profile's loads), and for profiles
that may have no background pages, the hunk changes nothing.

Event pages and MV3 service workers still wake on events while the process waits (an alarm, a
message, a profile's extension installed or updated). Deferred MV2 persistent pages other than
request blockers have no listeners while they wait, so one-shot events like alarms or idle-state
changes are missed until the first window's first frame (≤2 s) (runtime messages wait in
`LazyBackgroundTaskQueue` until then); saving their renderer processes is the main memory win.

**Extensions that block requests, at once.** A `webRequestBlocking` listener filters only what it
sees, and a page that the first window loads before the extension has started goes through
unfiltered. Once the startup profile's extension system is ready,
`StartRequestBlockingExtensions()` creates the background page of every enabled extension that has
a persistent background page and the `webRequestBlocking` permission
(`ProcessManager::CreateBackgroundHost()`), uBlock Origin among them: Helium's component, MV2 with
`background.html`, which `ComponentLoader::LoadAll()` loads before `ready()`. It does so while
`ShouldDeferExtensionStartup()` holds, also should a window have opened before it ran: that window
holds the other extensions back until its first frame, and these have to filter its pages. One
that loads later (an update, a reload, an unpacked one) starts at once: the hunk in
`OnExtensionLoaded()` passes over extensions with `webRequestBlocking`. Event pages can't use
webRequest at all (`kWebRequestConflictsWithLazyBackground`), and the service workers of MV3
extensions register their listeners for the browser to wake them. When the deferral ends,
`CreateStartupBackgroundHosts()` passes over their pages, which exist (`CreateBackgroundHost()`
makes one per extension and returns early for another), and sends them `runtime.onStartup` with
the others: once, with the first window rather than at the start. Its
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
`upgrade_util::IsUpdatePendingRestart()` (on Linux the binary's modification time against the one
`ChromeBrowserMainParts` saved at the start; on Windows `new_chrome.exe`,
[below](#a-new-binary-while-waiting-on-windows)) on a `MayBlock`, `BEST_EFFORT` task. When it changed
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
  excluded: test runs pass it;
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

1. `$ZELIUM_LAUNCHER`, which the development build's launcher sets to its own path, so the login
   starts the browser with the launcher's user data directory, flags and `ZELIUM_DESKTOP`;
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

## Windows

The same manager runs on Windows, with the same prefs, keep-alives, relaunch, extensions held back
and crash-loop guard. What differs is below. macOS shows neither toggle.

**The launch.** There is no zelium-launch: `chrome.exe` does that part itself. Before it loads
`chrome.dll`, `AttemptFastNotify()` (`chrome_exe_main_win.cc`) looks for the process singleton's
message window of the default user data directory and sends it the command line (`WM_COPYDATA`),
when the command line has no switch but `--profile-directory`, as a shortcut's or the taskbar's.
`AllowSetForegroundWindow()` lets the receiving browser's window take the focus. Any other switch
(`--user-data-dir` among them) makes `chrome.exe` load `chrome.dll` first and reach the process
singleton there, as Linux did before zelium-launch.

**The relaunch.** `browser_shutdown::ShutdownPostThreadsStop()` first swaps in an update the
installer left (`upgrade_util::SwapNewChromeExeIfPresent()`, when no other browser runs and the
shutdown isn't `kEndSession`), then starts `chrome.exe` with `--no-startup-window` and the
background prefetch profile (`/prefetch:N`, `SubprocessType::kBrowserBackground`). The close of
the last window is where a pending update goes in, as on Linux.

### A new binary while waiting, on Windows

The installer can't replace a running `chrome.exe`. setup.exe installs the new version's directory
next to the old one, leaves the new executable beside `chrome.exe` as `new_chrome.exe`, and lets
the browser swap it in. zelium-windows' installer then exits with `IN_USE_UPDATED` and asks for a
restart. With Startup boost on, some Zelium almost always runs, so almost every update takes this
path. On Windows `upgrade_util::IsUpdatePendingRestart()` only asks whether `new_chrome.exe`
exists.

The manager checks every 60 seconds while it waits, as on Linux, and once more as soon as the
checks start. That first check notes the `new_chrome.exe` the process started with, if any, and
its modification time. After that only a `new_chrome.exe` that is new or newer makes the process
relaunch. A file that was there at the start has survived two swaps already: the one at the last
exit, and the one at this start (`upgrade_util::DoUpgradeTasks()`).

That happens to every update of a system-wide install. Its swap asks Google Update for an
elevated rename (`InvokeGoogleUpdateForRename()`), which a build without `GOOGLE_CHROME_BRANDING`
doesn't have, so the swap always fails. Relaunching for that file would start a new background
process every minute and swap nothing. A user-level install renames without elevation, through
the `rename-chrome-exe` command that setup.exe registers under HKCU.

### Priority while waiting

`startup_boost_priority_win.cc` sets one thing for the browser process while a background launch
waits: **EcoQoS** (`base::win::SetProcessEcoQoSState()`, the flag
`PROCESS_POWER_THROTTLING_EXECUTION_SPEED`). Windows runs the process on efficient cores at
efficient frequencies. The helper keeps the process's other throttling flags. It does nothing
before Windows 11 22H2, where Windows can't report the state back.

The rest stays as it is, on purpose:

- **No `MEMORY_PRIORITY_VERY_LOW`** (`SetProcessInformation(ProcessMemoryPriority)`). It saves no
  memory; it only makes the process's pages the first to be reused when memory runs short, so
  under pressure Windows would drop exactly what the background process warmed up. A page keeps
  the priority it was faulted in with: the profile's pages and uBlock Origin's V8 heap, faulted
  while the process waited, would stay at priority 1 after the user's launch, and every child
  started meanwhile would inherit the very low priority.
- **No `IDLE_PRIORITY_CLASS`.** The priority class stays `NORMAL_PRIORITY_CLASS`. Under
  `IDLE_PRIORITY_CLASS`, any busy program would delay the UI thread that takes the launch's
  `WM_COPYDATA`, and every child would inherit it.
- **No `EmptyWorkingSet()`.** The first window would fault the pages it needs back in from the
  page file, which is the slow start the background process exists to avoid.

The browser process gets its priority back at these points:

| When | Call | Browser process |
| --- | --- | --- |
| first thing in `OnUserLaunch()` | `Raise()` | EcoQoS explicitly off (high QoS, so Windows' heuristics don't hold back a process without a window) |
| first thing in `OnBrowserCreated()`, also for a window no launch opened (an extension's) | `Raise()` | the same |
| `ReleaseKeepAlives()`, unless a quit or the shutdown has begun: the process waits no more (its first window, Startup boost turned off) | `Restore()` | EcoQoS unset (Windows decides, as for any process) |
| the manager's destruction at the end of the main loop | `Restore()` | the same, before `ShutdownPostThreadsStop()` starts the relaunch and setup.exe's rename |

Each call does nothing unless the process was lowered. The children's EcoQoS is left to Chromium
(`base::Process::SetPriority()` for renderers): Windows documents no inheritance of the explicit
EcoQoS state.

### Autostart, on Windows

`startup_boost_autostart_win.cc` doesn't write to the Run key itself. Chromium's
`StartupLaunchManager` owns the Run value of the user data directory, and at every start it
removes the value unless one of its reasons asks for it, so a value written beside it would not
last. Startup boost is one more of those reasons: `StartupLaunchReason::kZeliumStartupBoost`,
added to `startup_launch_manager.h` in `startup-boost.patch`. The process has one
`StartupLaunchManager::Client`, made at the first call.

- The value: under `HKCU\Software\Microsoft\Windows\CurrentVersion\Run`, named
  `GoogleChromeAutoLaunch_<hex of the first 16 bytes of the SHA-256 of <user data dir>\Default>`
  (`auto_launch_util::GetAutoLaunchKeyName()`). There is one per user data directory.
- The command: `"<directory of chrome.exe>\chrome.exe" --no-startup-window /prefetch:N`, so the
  login starts a background launch. If Chromium's own foreground reason (`kForegroundLaunchOnLogin`)
  is set as well, foreground wins: the command gets `--startup-foreground-launch` instead.
- On and off: the reason is registered while `enabled && launch_at_login`, as on Linux. When no
  reason is left, the value is removed. The writes run off the UI thread (`MayBlock`,
  `BEST_EFFORT`, `BLOCK_SHUTDOWN`).
- At every start, `StartupLaunchManager` writes once all its clients have checked in, that is
  once every `Client` has let go of the lock it takes when it is made.
  `CommitLaunchOnStartupState()` in `PreBrowserStart()`, which runs before the manager is created,
  only lets go of the manager's own lock. `BackgroundModeManager`, made when the startup profile
  registers with it (`ProfileImpl`), still holds its client's lock then, until
  `OnExtensionsReady()`. Startup boost's client, made and checked in by the manager's first
  `SetLaunchAtLogin()` in the meantime, adds its reason under that lock, so the start writes the
  value once, with Startup boost's reason: it isn't removed and written back. Only a start where
  no client holds a lock at the commit (no profile loaded by then) removes the value, and the
  manager's first `SetLaunchAtLogin()` writes it back a moment later, on the same sequence.
- Under `--user-data-dir`, `UpdateLaunchOnStartup()` writes nothing, as for Chromium's own reasons.
  Such a directory doesn't start at login, and a value it had before isn't removed.
- Chromium's uninstaller removes the value (`auto_launch_util::DisableStartAtLogin()` in
  `chrome/installer/setup/uninstall.cc`) for the user who runs it. The portable zip has no
  uninstaller: once its folder is deleted, its value stays, and every login fails to start it,
  without a message.

## Files

- `chromium/chrome/browser/background/zelium/`: `startup_boost_manager.{h,cc}` (the manager and
  the hooks' definitions), `startup_boost_autostart_linux.{h,cc}`,
  `startup_boost_autostart_win.{h,cc}`, `startup_boost_priority_win.{h,cc}` (the priority while
  waiting), `startup_boost_prefs.h`, `startup_boost_hooks.h` (what Chromium's files call),
  `zelium_launch_linux.c` (zelium-launch), `BUILD.gn`.
- `patches/zelium/startup-boost.patch`: zelium-launch among the `data_deps` of `//chrome:chrome`
  (`chrome/BUILD.gn`), the hooks in `chrome_browser_main.cc` (creation before the first windows,
  destruction after the main loop, `--zelium-quit` without a running Zelium, no last opened
  profiles in a background launch), `chrome_process_manager_delegate.cc` (extensions wait for the
  first window's first frame), `extensions/browser/process_manager.cc` (so do those that load
  later), `application_lifetime_desktop.cc`, `browser_close_manager.cc`,
  `startup_browser_creator.cc` (`--zelium-quit` from another process), `browser_prefs.cc`,
  `startup_launch_manager.h` (`StartupLaunchReason::kZeliumStartupBoost`, Windows only); the
  toggles in `system_page`, for Linux and Windows.
- `zelium_prefs.h` (the settings page may set both prefs), `zelium_settings_strings.h`,
  `zelium_strings.grdp`.
- The development build's launcher: `ZELIUM_LAUNCHER` and zelium-launch, the "Quit Zelium" action
  in its desktop entry. Its id is `quit`, lowercase like the entry's other actions; the name is what
  menus show.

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
- A first window closed, or a quit, within about 100 ms of a launch into a background process, the
  first frame not yet shown: the process exits, and no background launch follows. Seen with
  this change and without it, probably because the launch's keep-alives are still held when the
  window closes, which makes the close no `kWindowClose`; not looked into further.
- The first frame's callback is checked on X11 (Xvfb) and headless ozone only, not yet on Wayland
  (KWin); the timer covers a compositor that never shows one. A window that opens minimized waits
  for the timer.
- The Windows port hasn't run on Windows yet. It is compiled with clang-cl against the Windows SDK,
  and `gn check` passes with `target_os="win"`. To check on Windows by hand:
  - in Process Explorer or Task Manager, the efficiency mode of the browser process before the
    first window and after it;
  - the Run value, before and after each toggle (Autoruns, regedit);
  - an in-use update of a user-level install while a background process waits;
  - Task Manager's "Startup apps" switch, which writes `StartupApproved\Run`. Zelium doesn't read
    it, so the toggle in Settings stays on while Windows no longer starts the value.
- A system-wide install can't swap `new_chrome.exe` without Google Update (above). Its update
  stays there until setup.exe replaces `chrome.exe` with no Zelium running, and Chromium's own
  six-hour check (`OnAutoupdateTimer()`) still restarts a background process for it every six
  hours. zelium-windows' installer would have to quit Zelium before setup.exe (`--zelium-quit`)
  or do the rename itself.
- zelium-launch isn't in a release (above), and test runs still start the browser binary itself;
  a launch through zelium-launch takes the development build's launcher or
  `out/Dev/zelium-launch out/Dev/zelium ...` by hand.
- Check the close, relaunch, open, close cycle by hand, along with
  Quit from the menu and from the desktop entry; a killed background process twice in a row; the
  autostart entry on KDE; a new build unpacked while a background process waits; the focus of a
  restored session's window on KWin; the extensions' processes in the task manager before and
  after the first window (uBlock Origin alone, then all of them), and uBlock Origin blocking on the
  first window's pages; a launch with two profiles open at the last exit; an unpacked extension
  with a persistent page (`--load-extension`) in a background launch, with no process until the
  first window; a launch through zelium-launch from the menu entry, its window focused on KWin
  (the activation token), and the extensions' processes only after the window is on the screen.
