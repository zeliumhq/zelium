# The browser's name

Patch `branding` (the `product-name` patch until 2026-12-14).

Every string of the browser says Zelium where Chromium's strings say Chromium or Chrome and
Helium's say Helium. The user asked for the name on 2026-12-11 and to keep Helium's icon for now;
zelium's own logo followed on 2026-12-16 (`docs/branding.md`).

## The name is put in by grit, not into the tree

Helium renames Chromium with `utils/name_substitution.py`, which rewrites every .grd, .grdp and
.xtb file of the tree and the ids that tie a translation to its message. The development build
never ran it, so its strings said Chromium. Running it there has a price: `scripts/remote.sh`
reverses and applies zelium's patches on every start, some of them change string files, and
those patches are written against the names as Chromium has them. The substitution would have to
be undone before every sync and done again after it.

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

## Not renamed

- `chrome/app/theme/chromium/BRANDING` still says Helium. It names the binary's version
  resources and the installer, and a change there rebuilds more than strings.
- The binary (`helium`) and the profile directory. The development launcher has its
  own name, "Zelium (dev)", and its own profile (`scripts/pack`).
- The engine's version on the About page, "Chromium 159.0.8154.58". It is the engine's.
- Text that does not come from grit, except the install button of the Chrome Web Store.

## The web store's button

Helium's `extstore_fixups` extension rewrites the store's "Add to Chrome" button in
`components/extstore_fixups/chrome-webstore.js`, with the name written into the script. The
patch puts Zelium there, so the button reads "Add to Zelium".

## Rebuilds

grit's Python files are inputs of every grit action (`action_with_pydeps`), so a change to the
pattern runs all of them again and repacks the locales, a few minutes on the buildbox. grit
writes a header only when its content changed (`--write-only-new`), so no C++ is compiled.

## Verified

A grit run over a sample .grd on the buildbox, with the patched `message.py`: "About Chromium"
became "About Zelium", "Meet Helium" became "Meet Zelium", "Open in Google Chrome" became "Open
in Zelium", and "Helium services", "Google Chrome Web Store" and the linked Chromium of the
credit stayed.

In the build, chrome://settings/help in a headless window (English): the heading and the menu
item say "About Zelium", the product line says "Zelium", the version line still names Chromium
159, the copyright still names the Chromium Authors, and the credit reads "Zelium is made
possible by the Chromium open source project".

Not looked at: other languages in the running browser, the window's title, the setup pages of a
new profile, the app menu.
