# Translations

Switching the browser language (`docs/language-switch.md`) translates Chromium's strings, Helium's
and zelium's own. Chromium's come with its tree. Helium's and zelium's are written into the tree's
`.xtb` files by `scripts/apply_i18n.py`, which runs on every sync, right after zelium's files are
copied in.

| Strings | Translations | Written to |
| --- | --- | --- |
| Chromium's | its `.xtb` files, as the tree has them | nothing to do |
| Helium's | `helium-linux/helium-chromium/i18n/translations/<lang>.json` | the `.xtb` files of the `.grd` each message belongs to |
| zelium's own (`zelium_strings.grdp`) | `i18n/zelium/<lang>.json` | `chrome/app/resources/zelium_strings_<lang>.xtb` |
| Chromium's and Helium's that zelium's patches change in place | `i18n/zelium/<lang>.json` | the `.xtb` files of their `.grd` |

## How a translation finds its message

grit files a translation under the fingerprint of the English: `GenerateMessageId()` in
`tools/grit/grit/extern/tclib.py`, an MD5 of the text with each placeholder as its name in
capitals, combined with the message's `meaning`. A translation reaches a message only while the
English is exactly what it was translated from.

Helium runs `utils/name_substitution.py` over its tree, which turns Chromium into Helium in every
string, and `utils/i18n_apply.py` files its translations under the fingerprint of the substituted
text. zelium's tree keeps "Chromium" (grit puts the name in when it writes a string,
`docs/product-name.md`), so that fingerprint is not the tree's. `apply_i18n.py` instead takes each
message of Helium's `source.gen.json`, finds it by name in the `.grd` or `.grdp` it names, runs
Helium's own substitution (`name_substitution_utils.replace_text`) over the text the tree has and
compares the result with Helium's English, whitespace aside. A match is translated, under the
fingerprint of the text as the tree has it. Every fingerprint is checked against grit's own
`GenerateMessageId()` from the tree, and a difference stops the run.

On Helium `06097161ed8d-1d1ed343e9a2` (2026-12-15):

- 339 of the 349 messages of Helium's source match. Helium's way, the fingerprint of its source
  text, would miss 13 of them: 3 in `settings_chromium_strings.grdp` whose English names Chromium
  where Helium's has Helium, and the 10 below.
- The other 10 are messages zelium's patches change (below), translated from `i18n/zelium`.
- 25 per language are messages whose English Chromium already has a translation of, under the same
  fingerprint. Chromium's stays (2025 in all).

## In Chromium's files, a block of zelium's

A translation of Helium's or of a patched message goes into a block at the end of the `.xtb` file,
between two comments:

```xml
<!-- zelium: translations of Helium and zelium, from scripts/apply_i18n.py -->
<translation id="...">...</translation>
<!-- zelium: end of its translations -->
</translationbundle>
```

Everything above it is the file as Chromium has it and is never changed; taking the block out
gives the file back byte for byte. Each run puts the block together again from scratch, so a
translation dropped upstream drops out of it, and `.zelium-i18n` in the tree lists the files that
have one, so a file that no longer gets any loses its block too. A fingerprint the file already
translates is left out of the block: grit refuses a second translation of one message.

## Only what changed is written

A file is written only when its content differs, through a temporary file and a rename, and
keeps its timestamp otherwise. grit reads the `.xtb` files through its depfile, so a changed file
repacks the locales of its `.grd` and nothing else, and a sync that changes no translation
repacks nothing. A run takes about 2.5 seconds; the first writes 424 files (405 of
Chromium's, 19 of zelium's), the next ones none.

## The name in a translation

grit's pattern in `branding.patch` renames Chromium, Chrome and Helium where the name stands
alone, so translations need nothing for it, with two gaps:

- A name with an ending or particle glued to it: Korean "Helium에서", Finnish "Heliumin", Czech
  "Heliumu", Amharic "የHelium". `apply_i18n.py` renames those in Helium's translations (an
  ending of Zelium reads the same as Helium's: "Zelium에서", "Zeliumin"). Where Helium's
  English names nothing of Helium's own, every Helium of the translation is the browser and is
  renamed. Chromium's own translations keep their glued forms ("Chromiumin"), as before.
- The names grit keeps (Helium services, servers, partner, GitHub) it recognises by the English
  words after them. A translation has other words there, so Swedish "Helium-tjänster" becomes
  "Zelium-tjänster": in other languages the services carry the browser's name.

## zelium's own translations

`i18n/zelium/<lang>.json` maps a message name to its translation:

```json
"IDS_ZELIUM_WORKSPACE_DELETE_MESSAGE": "Удалить пространство «<ph name=\"NAME\"/>»? Это действие нельзя отменить.",
"IDS_ZELIUM_ESSENTIAL_OPEN_IN_NEW_TAB": "{NUM_TABS, plural, =1 {Открыть в новой вкладке} other {Открыть в новых вкладках}}"
```

- A placeholder is `<ph name="NAME"/>`, with the names of the English, each as often as there.
  Its content (an example, or a literal like the shortcut in `IDS_SETTINGS_ZELIUM_SIDEBAR_SHORTCUT`)
  comes from the English.
- An ICU message keeps the English's argument and form (`plural`, `select`) and its `other`
  case; the cases are the language's own (`one`, `few`, `many`).
- "Zelium" stays as it is, in Latin letters, with the language's endings after it where it
  takes them ("Zelium의", "Zelium'dan").

`i18n/zelium/source.json` holds the English each translation was made from. When a message's
English changes, the run warns and the message goes out in English in every language until it is
translated again: change the translations, then take the new English into `source.json` with
`scripts/apply_i18n.py --write-source NAME`. A new message is added the same way. A message that
has two variants (the shortcut on macOS and elsewhere, a title-case one) lists both.

Messages of Chromium and Helium that zelium's patches change in place (`defaults.patch`,
`essentials.patch`) are in the same files. `apply_i18n.py` finds them in the patches, from the
lines a hunk adds to a `.grd` or `.grdp`, and checks the tree has them as the patch does.

### Languages

cs, de, es, fr, it, ja, ko, nl, pl, pt-BR, ru, tr, uk, vi, zh-CN, zh-TW. Three more take the
translations of a close one (`ALIASES` in the script): es-419 Spain's Spanish, fr-CA France's
French, zh-HK Taiwan's Chinese. Portuguese (Portugal) does not: its words for a tab, a screen or a
download are not Brazil's, and a menu that mixes them reads worse than one in English. Every other
language gets zelium's strings in English, and Chromium's and Helium's translated. Menus and the
omnibox placeholder take zelium's short labels in these languages and English, and Chromium's
translated ones in the rest (`zelium::UsesShortMenuLabels()`, `docs/menus.md`).

To add a language: write `i18n/zelium/<lang>.json` with every name of `source.json`, and add
`<file path="resources/zelium_strings_<lang>.xtb" lang="<lang>" />` to the `<translations>` of
`chromium/chrome/app/zelium_strings.grd`. The check fails while the two don't agree. Then add its
language subtag to `kLanguages` in `zelium::UsesShortMenuLabels()`
(`chromium/chrome/browser/ui/zelium_menu_labels.h`), or its menus keep Chromium's long labels; a
language with a regional variant that has no translation (as Portuguese) is matched with its
region instead.

### Words

The same thing has one word in a language, the one Chromium's translation uses where Chromium has
the thing (tab, window, sidebar, split view, incognito, reading list).

| | Essentials | Space | Unload |
| --- | --- | --- | --- |
| cs | Oblíbené | Prostor | Uvolnit z paměti |
| de | Favoriten | Bereich | Entladen |
| es | Esenciales | Espacio | Suspender |
| fr | Essentiels | Espace | Décharger |
| it | Essenziali | Spazio | Sospendi |
| ja | お気に入り | スペース | メモリから解放 |
| ko | 즐겨찾기 | 공간 | 메모리 해제 |
| nl | Favorieten | Ruimte | Ontladen |
| pl | Ulubione | Przestrzeń | Zwolnij z pamięci |
| pt-BR | Essenciais | Espaço | Descarregar |
| ru | Избранное | Пространство | Выгрузить |
| tr | Favoriler | Alan | Bellekten çıkar |
| uk | Обране | Простір | Вивантажити |
| vi | Yêu thích | Không gian | Giải phóng |
| zh-CN | 常用 | 空间 | 卸载 |
| zh-TW | 常用 | 空間 | 卸載 |

The settings menu's groups (Browser, Look, Safety, Advanced) take words that none of their items
repeat.

## Checks

```sh
python3 scripts/apply_i18n.py --check                # zelium's translations, without a tree
python3 scripts/apply_i18n.py --tree SRC --check     # and against a tree, writing nothing
```

Helium's translations and tools come from `helium-linux/helium-chromium`. A platform that checks
out Helium elsewhere, such as helium-macos' or helium-windows' copy of the same commit, gives its
`helium-chromium` with `--helium PATH`, as `scripts/check_patches.py` takes it.

A translation fails the check when it is empty or has space at its ends, when its placeholders
are not the English's, when it has markup of its own or is no well-formed XML, when it loses the
ICU form or its `other` case, or when it drops "Zelium". Helium's translations are checked the
same way for XML and placeholders; one that fails is left out with a warning.

Verified on 2026-12-15 against a copy of the `.grd`, `.grdp` and `.xtb` files of
the main tree with this checkout's files copied in: the first run wrote 424 files, the second none
and left every timestamp; with the blocks taken out all 405 of Chromium's files equal the main
tree's. grit built `zelium_strings.grd` and `generated_resources.grd` from them with the build's
defines, without an error: `zelium_strings_ru.pak` has 122 of the 124 strings in Russian (the
other two are a URL label and a count), zh-HK and es-419 take zh-TW's and es's, pt-PT and sv stay
English; in `generated_resources_ru.pak` 250 of Helium's 284 messages are Russian (Helium has no
Russian for the rest), no string names Helium, and the patched ones ("Компактный режим", "Вернуться
на домашнюю страницу") are there. Not looked at in a running browser.

## Whether the labels fit

`scripts/check_l10n_fit.py` lays out zelium's own Settings surfaces in a headless Chromium in
English and in every language above (es-419, fr-CA and zh-HK included) and measures each label
against the room it has:

- the Settings sidebar, every item of `getZeliumAreas()` (`zelium_tabs.ts`) with Extensions and
  About, and the names of its areas: a name has 177 px beside its icon in the 248 px column (151 px
  for Extensions, which has the external-link icon too), 186 px in the 256 px drawer, and is
  measured plain and selected (bold);
- the Browser language row: whether "Browser language" stays on one line beside Relaunch and the
  280 px menu, and whether "System: <language>" fits the closed menu;
- the Appearance page: the names of the layout and colour scheme cards, and the rows
  of chips (`zelium_layout_page.html.ts`), which should stay on as many lines as in English;
- as advice, the native sidebar's labels (omnibox placeholder, a space's New Tab row and its
  creation form) against estimates of their room in a 220 px sidebar, in Noto Sans.

```sh
python3 scripts/check_l10n_fit.py                  # every language, problems only
python3 scripts/check_l10n_fit.py --locale de,ru   # some (English is always the baseline)
python3 scripts/check_l10n_fit.py --all            # every label, also those that fit
python3 scripts/check_l10n_fit.py --json           # the measurements
python3 scripts/check_l10n_fit.py --strict         # exit 1 on OVER, SEL or WRAP
```

A run takes about 5 seconds. Its table lists per surface and language the slot (the loadTimeData
key), the text, its width, its room and by how much it is over, then a count per language:

| Status | |
| --- | --- |
| OVER | cut off: an ellipsis in the sidebar, past its box elsewhere |
| SEL | cut off only while selected, in bold |
| WRAP | a card's name or the row's label on two lines, a row of chips on more than in English |
| ADV | a native label longer than English and past its estimated room (advice, never fails) |
| TIGHT | fits with less than 4 px (`--tight`) to spare |

It exits 0 unless `--strict` finds OVER, SEL or WRAP, and 2 when it cannot measure.

**The layout.** zelium's own stylesheets go in as they are: `zelium_tokens.css` with Inter from
`ui/webui/resources/inter`, `zelium_settings_menu.css`, `pref_chip.css`, `miniature_cards.css`,
`zelium_layout_page.css`, `zelium_browser_language.css`. What comes from Chromium's stylesheets
as `webui-design.patch` changes them (the nav item, the 248 px column, a card's row, the select,
the button) is copied in `MIRRORED_CSS`, and each run warns when the patch no longer has the
lines it was copied from. Each surface is laid out at 1x and at 2x and each label counts at its
widest: at 1x Chromium on Linux rounds every glyph's advance to a whole pixel, at 2x it does not,
and the same label can differ by 4 px between the two.

**The strings.** zelium's come from `i18n/zelium` as `apply_i18n.py` writes them (English where
a translation is missing or out of date). The sidebar's other names (General, Search engine,
Reset settings, About Zelium) and Relaunch are Chromium's: they are read from the
`locales/<lang>.pak` of the built tree that `--tree` names, a Chromium `src` directory, local or
`HOST:SRC` over ssh (`--out-dir` picks its build directory), and kept in
`~/.cache/zelium/check_l10n_fit.json` (`--refresh` reads them again, `--offline` never connects).
Without a pak they are measured in English, and the run says so. fr-CA and zh-HK have no pak on
Linux (Chromium lists them as extended locales), so Chromium shows fr's and zh-TW's names there,
as zelium's strings do.

**The browser and fonts.** `--chrome` picks the browser; by default `$CHROME`, then chromium,
google-chrome, helium or zelium on `PATH`, then `nixpkgs#chromium`. Where nix is, the run adds
nixpkgs' Noto and Noto CJK to the system's fonts, so Chinese, Japanese and Korean fall back past
Inter to Noto Sans CJK as on most desktops (`--font-dir`, `--no-nix-fonts`). `--html PATH` keeps
the page, to look at the copies.

On 2026-12-15 (Chromium 157 from nixpkgs, Chromium's names from the main build) all 20 languages
fit the sidebar, the Browser language row and the cards. One row of chips wraps: the address
bar's in Ukrainian, 663 px for 640 ("По центру · Скорочена URL-адреса · Перебіг завантаження ·
Індикатор масштабу"); Brazilian Portuguese's fits it by under 1 px. The tightest name in the
sidebar is German "Einstellungen zurücksetzen", 3.5 px from the edge in bold. A window too short
for the menu puts a scrollbar in the column, and with a 15 px one (`--menu-width 233`) Reset
settings is cut in de, es, es-419, fr and fr-CA. As advice, "Search with DuckDuckGo" is 11 to
22 px past its estimated room in cs, fr, pt-BR and vi, and Russian "Название пространства" 2.5 px.

On 2026-12-16 the settings column grew to 680 px with 20 px inside the cards, and the tab height
pictures became a select, so their names are no longer measured. Every row of chips fits on one
line in every language; the widest, the address bar's in Brazilian Portuguese, is 623 px. The
same day the cards went to 12 px inside with 28 px controls, and the check still reports nothing
on the pages it lays out.

The copies are not the pages themselves: a change to how settings-ui, the cards or the sidebar
are put together that leaves the copied lines alone goes unnoticed, and the native sidebar's room
is an estimate. Not compared with a running zelium.

## Limitations

- `zelium::UsesShortMenuLabels()` keeps its own list of the languages above, by their ICU
  language subtag; the check doesn't compare it with `i18n/zelium`.
- A Helium translation that is missing stays English, as in Helium.
- When Helium changes a message's English, its translation stops matching until Helium's
  `source.gen.json` and translations catch up, as in Helium; the check counts such messages
  under "other English in the tree".
