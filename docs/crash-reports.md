# Crash reports

Patch `crash-reports`.

zelium sends crash reports nowhere: they stay on the device. Helium sends them to its own
server, `crash.helium.computer`, and zelium kept that until 2026-12-18. Helium would have received
the crashes of code it doesn't have, from people who never chose to send Helium anything.

## What Helium does

Helium keeps a mode in Local State (`helium.crash_reporting.mode`): disabled, ask (the default)
or automatic, set in Settings → Helium services. In ask mode, the first window after a crash opens
a dialog that offers to send the reports (`helium_crash_dialog_controller.cc`). In automatic mode
Crashpad sends them by itself. chrome://crashes lists the reports, has "Send now" on each, and
"Create an issue with details" opens an issue in imputnet/helium.

## What zelium changes

- The address of the crash server is empty in an official build too
  (`components/crash/core/app/crash_reporter_client.cc`). Crashpad starts no upload thread
  without one (`handler_main.cc`), so nothing is sent, whatever the mode says.
  `--custom-crash-server-url`, Helium's switch, still sets an address.
- The first window after a crash opens no dialog (`chrome/browser/ui/startup/infobar_utils.cc`).
- Settings has no crash reporting row: the services page hides it.
- chrome://crashes says that zelium sends crash reports nowhere and that they stay on the device,
  and lists them, with no "Send now". With none, it says there are none on the device, where
  Chromium's text says that crashes from while reporting was off are not shown. Its issue link,
  which shows only for a report that was sent (to a server of `--custom-crash-server-url`), opens
  an issue in zeliumhq/zelium with the crash's ID, the version and the system in it. The
  repository has no issue forms, so they go in the body.
- A report names the product Zelium (`chrome/app/chrome_crash_reporter_client.cc`, Linux), where
  Helium's said Helium. Windows takes the name from `BRANDING`.

Helium's mode stays as it is. Its default, ask, keeps the reports. Helium's startup deletes the
unsent ones in two cases, and chrome://crashes then stays empty:

- the disabled mode, which a user data directory has only if someone chose it in an earlier build,
  as the settings row is hidden now;
- a `MetricsReportingEnabled` policy set to false, which an administrator sets to forbid crash
  reporting.

Crashpad prunes its own database, reports over a year old and past 128 MB in all.

The reports are in the user data directory's `Crash Reports` folder on Linux
(`~/.config/zelium/Crash Reports`), and in `Crashpad` under `User Data` on Windows. Each is a minidump that a debugger with
the build's symbols reads.

## Translations

The two messages of chrome://crashes are new English, translated in `i18n/zelium`
([translations.md](translations.md)).

## Verified

On the buildbox, the development build in a headless window: a browser process killed with
SIGSEGV left a minidump in `~/.config/zelium.dev/Crash Reports/pending`, and chrome://crashes
(read over DevTools) listed it as not uploaded, with no "Send now", under zelium's message. In the
VM, Settings → Helium services has no crash reporting row, and chrome://crashes of a profile with
no reports shows the message and the empty list.
