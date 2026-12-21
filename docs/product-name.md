# The browser's name

Patch `branding` (the `product-name` patch until 2026-12-14).

Every string of the browser says Zelium where Chromium's strings say Chromium or Chrome and
Helium's say Helium. The name came on 2026-12-11 with Helium's icon kept for the time being, and
zelium's own logo followed on 2026-12-16 (`docs/branding.md`).

## The name is put in by grit, not into the tree

Helium renames Chromium with `utils/name_substitution.py`, which rewrites every .grd, .grdp and
.xtb file of the tree and the ids that tie a translation to its message. The development build
never ran it, so its strings said Chromium. Running it there has a price: its sync reverses
and applies zelium's patches on every start, some of them change string files, and those patches
are written against the names as Chromium has them. The substitution would have to be undone
before every sync and done again after it.

So the name goes in where a string is written out. `MessageNode.Translate()` in
`tools/grit/grit/node/message.py` returns a message in one language, and every output of grit
takes its text from there, the .pak file of each locale among them. The patch runs one pattern
over that text. The .grd and .xtb files stay as they are, so the translations keep matching
their messages, and zelium's patches keep applying.

## What keeps its name

- Chrome Web Store, Chrome Root Program and Chrome Remote Desktop, which are other products.
  Helium's script leaves them too.
- "The Chromium Authors" and "The Helium Authors" in copyright lines.
- Helium services, Helium servers, a Helium partner and Helium's GitHub. Those are Helium's own,
  and zelium uses them as they are.
- The linked "Chromium" in the About page's credit: "Zelium is made possible by the Chromium
  open source project".
- ChromeOS, Chromebook and `chrome://` addresses. The pattern wants the whole word with its
  capital letter.
- A name with an ending glued to it, as Finnish writes "Chromiumin". Helium's script misses
  those as well. In Helium's translations `scripts/apply_i18n.py` renames them when it writes
  them into the tree (`docs/translations.md`); Chromium's keep them.
- In a translation, Helium's services, servers and partner are renamed: grit knows them by the
  English words after the name, which a translation doesn't have.

## Outside the strings

Renamed on 2026-12-18, after Helium's names turned up in the packages and a Windows build's
desktop shortcut was called Chromium:

- `chrome/app/theme/chromium/BRANDING` says Zelium and The Zelium Authors: the version resources
  of the Windows binaries (the name Task Manager shows), the installer's, and the first line of
  `zelium --version`. Its Mac lines make the bundle `org.zelium.zelium`, Zelium.app with its
  Zelium Helper and Zelium Framework, and name no Apple team.
- The Linux binary is `zelium`, its crash handler `zelium_crashpad_handler` (Helium's
  `rename-chrome-binary.patch` made them `helium` and `helium_crashpad_handler`).
- The profile is `~/.config/zelium` (`zelium.dev` in a build that isn't official), where Helium
  keeps `~/.config/net.imput.helium`. `$ZELIUM_CONFIG_HOME` stands in for `~/.config`, as
  `$CHROME_CONFIG_HOME` does in Chromium; Helium's is `$HELIUM_CONFIG_HOME`. An empty one counts
  as unset, where Helium's made a profile in the current directory. zelium-launch finds
  the profile the same way (`docs/startup-boost.md`).
- On macOS the profile is `~/Library/Application Support/Zelium` and its caches are in
  `~/Library/Caches/Zelium`, where Helium keeps `net.imput.helium`, unless the bundle's
  Info.plist names another directory (`CrProductDirName`, as Chromium's channels do). The key
  that encrypts the profile's passwords and cookies is the Keychain item "Zelium Storage Key"
  (account "Zelium"), where Helium's is "Helium Storage Key": with Helium's, macOS would ask to
  let Zelium read the key of an installed Helium, and the two would share it. Patch
  `mac-branding`.
- The desktop entry the browser takes its app id from is `zelium.desktop`, and
  `$ZELIUM_DESKTOP` names another (`docs/dev-build.md`). Until then the packages' wrappers set
  Helium's two variables to keep zelium apart from an installed Helium.
- PulseAudio and PipeWire list the browser's sound as Zelium with the icon `zelium`, where the
  volume applets said Helium, and a desktop entry the browser writes for a web app without an icon
  of its own takes the icon `zelium`.
- Windows' installer takes its strings (the shortcuts' names, the entry in the list of installed
  apps, its messages) from `base/i18n/win/embedded_i18n/create_string_rc.py`, which reads the
  .grd and .xtb files itself and not through grit, so the pattern above never saw them: the
  shortcut said Chromium. The script now runs the same pattern over every string it writes, and
  sets the company name, the publisher in the list of installed apps, to The Zelium Authors.

## Not renamed

- The engine's version on the About page, "Chromium 159.0.8154.58". It is the engine's.
- Text that does not come from grit, except the install button of the Chrome Web Store and the
  installer's strings above.
- The Windows binary stays `chrome.exe`, as in Helium; the installer, the install directory and
  the registry keys say Zelium (zelium-windows' `side-by-side-install.patch`).
- Preferences keep Helium's names (`helium.browser.layout` and the like): they are stored in
  profiles, and no one sees them.

## The web store's button

Helium's `extstore_fixups` extension rewrites the store's "Add to Chrome" button in
`components/extstore_fixups/chrome-webstore.js`, with the name written into the script. The
patch puts Zelium there, so the button reads "Add to Zelium".

## Rebuilds

grit's Python files are inputs of every grit action (`action_with_pydeps`), so a change to the
pattern runs all of them again and repacks the locales, a few minutes. grit writes
a header only when its content changed (`--write-only-new`), so no C++ is compiled.

## Verified

A grit run over a sample .grd, with the patched `message.py`: "About Chromium" became "About
Zelium", "Meet Helium" became "Meet Zelium", "Open in Google Chrome" became "Open in Zelium", and
"Helium services", "Google Chrome Web Store" and the linked Chromium of the credit stayed.

In the build, chrome://settings/help in a headless window (English): the heading and the menu
item say "About Zelium", the product line says "Zelium", the version line still names Chromium
159, the copyright still names the Chromium Authors, and the credit reads "Zelium is made
possible by the Chromium open source project".

Not looked at: other languages in the running browser, the window's title, the setup pages of a
new profile, the app menu.
