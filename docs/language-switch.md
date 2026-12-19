# Browser language (Linux)

Chromium on Linux takes the language of its interface from the environment only (`LANGUAGE`,
`LC_ALL`, `LC_MESSAGES`, `LANG`) and has no setting for it; Windows and ChromeOS have one on the
Languages page. Zelium adds it on Linux.

Settings → Languages, the first row of the card:

| Setting | Pref (Local State) | Default |
| --- | --- | --- |
| Browser language | `intl.app_locale` | `""`: the system's language |

It is Chromium's own pref, the one Windows uses for the same row, in Local State: the language
belongs to the user data directory, as the resource bundle is loaded before any profile. The
change takes effect at the next start. While the language picked is not the one the browser runs
in, a Restart button stands beside the menu.

The menu offers:

- `System: <name>` (value `""`), the language the environment gives, named in itself.
- Every language the browser has strings of its own for, by its name in itself and, where that
  differs, in the language the browser runs in: `Deutsch — German`. Names start upper case
  (`Русский`, `Español`), as they stand alone; ICU writes many of them lower case.

Locales that only load another one's strings (`en-AU`, `de-AT`, `es-MX`) are left out: each would
repeat an entry. The pseudolocales `en-XA` and `ar-XB` show only while they
are in use. A pref that names none of the entries, as `--lang=de-AT` does, still shows as one.

The preferred languages under the row, `intl.accept_languages`, which websites and spell check
get, don't change with it.

## How the browser picks the locale

`l10n_util::GetApplicationLocale()` resolves the locale in `GetApplicationLocaleInternal()`:
the preferred tag from `GetPreferredTag()`, then the environment's candidates, then `en-US`, each
only if the browser has localization data (a `.pak`) for it. On Linux, `GetPreferredTag()`
returned nothing in the `USE_GLIB` branch, so the pref was never looked at. With the patch it
returns the pref's tag on Linux, as on Windows and macOS:

- An empty pref (the default) gives no tag, and the environment decides, as before.
- A tag without localization data (`xx`), or a string that is no tag at all, falls back to the
  environment's candidates.

`chrome_resource_bundle_helper.cc` already passes `intl.app_locale` to the resource bundle on every
platform; its comment that POSIX ignores it is stale now. `--lang` overrides the pref through the
command-line pref store (`ChromeCommandLinePrefStore`), and an empty `--lang=` does too.

## The zygote

The zygotes, the unsandboxed one and the sandboxed one, start in `ContentMainRunnerImpl::
Initialize()`, before the browser reads Local State. `ChromeMainDelegate::PreSandboxStartup()`
loads the zygote's resource bundle with the locale of its own `--lang`, which also sets the ICU
default locale, and every renderer it forks keeps both. Without `--lang` the zygote took the
environment's locale, and the strings renderers show themselves (form validation, the date and
color pickers, media controls, error pages) stayed in the system's language.

`ChromeContentBrowserClient::AppendExtraCommandLineSwitches()` builds the zygote's command line.
On Linux it calls `zelium::AppendZygoteLocaleSwitch()`, which passes the zygote the browser
language:

1. the browser's own `--lang`, when it has one (an empty one included: it overrides the pref);
2. otherwise `intl.app_locale` from `<user data dir>/Local State`, read and parsed as RFC JSON
   (`JsonPrefStore` reads the file the same way), at most 16 MiB.

The value is canonicalized with `base::i18n::GetLanguageTagFromString()`; one that is no tag, or
an empty one, adds nothing, and the zygote takes the environment's locale as the browser will.
`DIR_USER_DATA` is set by then (`InitializeUserDataDir()` in `PreSandboxStartup()`), so
`--user-data-dir` and `CHROME_USER_DATA_DIR` lead to the right file. The value is read once and
kept for both zygotes. The read is blocking file I/O on the main thread, before any other thread
exists.

Only the zygote gets the switch. `--lang` on the browser process would put the pref in the
command-line pref store and lock the row.

## Renderers' ICU locale

Every renderer gets `--lang=<the running locale>` from `RenderProcessHostImpl`. `RendererMain()`
set the ICU default locale from it on ChromeOS only, the other platform whose renderers come from
a zygote. The patch does the same on Linux, so a renderer's ICU locale follows the browser's
running locale even where the zygote's locale differs from it.

## Settings

`settings-zelium-browser-language` (`languages_page/zelium_browser_language.{ts,html.ts,css}`) is
the row; `languages_page.html.ts` puts it first in the Languages card, Linux only (`<if
expr="is_linux">`). It is a custom element without a heading, so `zelium_cards.ts` makes it a row
of the card (`docs/webui-design.md`); the `.cr-row` inside is `first`, as the host carries the
card's hairline. Its description goes behind the info mark (`zelium_hints.ts`).

`ZeliumBrowserLanguageHandler` (`chrome/browser/ui/webui/settings/zelium_browser_language_handler.
{h,cc}`), registered on Linux in `settings_ui.cc`, answers two messages through
`zelium_browser_language_proxy.ts`. Chromium's `LanguagesHandler` is Windows and ChromeOS only.

`getBrowserLanguageState()` resolves:

| Field | Value |
| --- | --- |
| `runningLocale` | `g_browser_process->GetApplicationLocale()` |
| `prefLocale` | `intl.app_locale` |
| `targetLocale` | the locale the next start will run in: the system's for `""`, else `GetApplicationLocale(pref)` |
| `systemLocale`, `systemLocaleName` | `GetApplicationLocale("")` and its name in itself |
| `isManaged` | the pref is not user-modifiable: `--lang`, or a policy |
| `languages` | `[{code, nativeName, displayName}]` |

`GetApplicationLocale(..., set_icu_locale=false)` has no side effects: it reads the environment
and checks for `.pak` files. That check is blocking I/O, so the handler resolves on the thread
pool (`MayBlock`) and answers on the UI thread. The Restart button shows when `targetLocale` is not
`runningLocale`, so `--lang=de-AT` running `de` needs none.

`setBrowserLanguage(locale)` refuses a locale that `l10n_util::IsUserFacingUILocale()` doesn't
accept, and any change while the pref isn't user-modifiable. `""` clears the pref. It then commits
Local State (`CommitPendingWrite()`), so the next start, the zygote's read first, sees the change
however this run ends, and answers with the new state.

Restart is `RelaunchMixinLit.performRestart(RestartType.RESTART)`: with incognito windows open it
asks first (`relaunch-confirmation-dialog`), then restarts through `LifetimeBrowserProxy`.

## Files

- `chromium/chrome/browser/language/zelium/`: `zygote_locale.{h,cc}`, `BUILD.gn`.
- `chromium/chrome/browser/ui/webui/settings/zelium_browser_language_handler.{h,cc}`.
- `chromium/chrome/browser/resources/settings/languages_page/zelium_browser_language*`: the row
  and its proxy.
- `zelium_strings.grdp` (`IDS_SETTINGS_ZELIUM_BROWSER_LANGUAGE*`), `zelium_settings_strings.h`.
- `patches/zelium/language-switch.patch`: `l10n_util.cc` and its unit test (Linux supports the
  locale preference), `chrome_content_browser_client.cc` and `chrome/browser/BUILD.gn` (the
  zygote), `renderer_main.cc`, `settings_ui.cc` and `ui/webui/settings/BUILD.gn` (the handler),
  `languages_page.{ts,html.ts}` and `resources/settings/BUILD.gn` (the row).

## Limitations

- A change takes effect at the next start. With Startup boost on, closing the last window starts
  a new process, which reads the new language as well.
- GTK's own dialogs (the file chooser, the print dialog) and other parts that GTK or the desktop
  draw take their language from the environment, which the browser doesn't change.
- Zelium's own strings are translated into 16 languages (`docs/translations.md`) and stay
  English in the others. This row is translated too; the menu names every language in itself
  (`Deutsch`, `Русский`), so a wrong pick can still be undone from it.
- `--lang` locks the row, with a note that says so. The `ApplicationLocaleValue` policy is Windows
  only, so on Linux nothing else does.
- Languages the browser has no strings for aren't offered; picking one by hand in Local State
  falls back to the environment, as an invalid value does.
