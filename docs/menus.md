# Menus

Patch `tab-ux` (the `menus` patch until 2026-12-14), with new files
`ui/views/controls/menu/menu_icons.{h,cc}` and
`chrome/browser/ui/tabs/zelium/tab_menu_icons.{h,cc}`.

Chromium's native menus (the page's context menu, a tab's, the address field's, and every other
Views menu) take the look of Sonora's: a card with a hairline, rows with an outline icon before
the label, the check of a box or radio item at the row's end. The user asked for it on 2026-12-13,
the design to be taken whole from Sonora ("поменяй дефолтные хромиум контекстные меню на красивые
с иконками. укради полностью из соноры дизайн"). The reference is Sonora's `ui::Menu`
(`crates/ui/src/menu.rs`) with Sonora's default appearance: dark, 14 DIP text and the "Rounded"
corners of 10 DIP. Until the user asked for Sonora's corners on 2026-12-13 ("сделай закругления как
в соноре тоже. ближе к ней сделай") the menus took the theme's fallback, "Subtle" at 6 DIP, and
spacing worked out from Tailwind's rem of 16.

## Geometry

The numbers were measured on a screenshot of a context menu of Sonora's debug build at scale 1.
Sonora sets a rem to its text size, 14 DIP, so `p_1` is 3.5 DIP, `px_3` 10.5 and `gap_2` 7, and
GPUI rounds them to whole pixels. `MenuConfig::InitPlatform()` (`menu_config_linux.cc`) holds them:

- the card is rounded at 10 DIP, with a 1 DIP hairline inside its edge and 3 DIP of padding inside
  that, so rows start 4 DIP in from every side (`menu_horizontal_border_size`,
  `rounded_menu_vertical_border_size`)
- text is the system font at 13 DIP whatever its size on the desktop, a row 30 DIP tall, 2 DIP
  between rows
- an icon is 14 DIP, 8 DIP in from the row's edge, with 7 DIP to the label
- a row's hover fill is rounded at 6 DIP, the card's 10 less the 4 DIP the rows stand inside its
  edge, so the two curves are concentric, as Sonora's `tucked()` radius is
- a separator is a 1 DIP line in the hairline's colour with 3 DIP above it and 4 below, inset
  8 DIP from the row's sides, so it lines up with the icons
- the ink of a submenu's arrow, a check and a shortcut ends about 9 DIP from the row's edge, as
  the ink of the icons at the start begins about 9 DIP from the other
- a submenu opens 80 ms after the pointer comes onto its row, not Chromium's 400 (`show_delay`):
  Sonora opens one at once, and 80 ms still lets the pointer cross a row without opening it
- the shadow is elevation 4, a small one like Sonora's `shadow_md`, for menus and submenus alike

Sonora's rows are 29 DIP with their content 10.5 DIP in from the sides. On 2026-12-13 the user
asked for the same space at the sides as above and below ("сделай одинаковые паддинги сверху и
снизу во всем меню. то бишь уменьшить горизонтальные чтобы были как вертикальные"), so the rows
are a pixel taller and the 14 DIP icon stands 8 DIP from every edge of its row.

Two things stay apart from Sonora's. Its text is the Inter it embeds, which the desktop may not
have, and the menus keep the system font; the user chose on 2026-12-14 to keep it, and Zelium's
palette, rather than bundle Inter. Sonora's 14 DIP is set in Inter, and the desktop's fonts (Noto
Sans on KDE, DejaVu Sans elsewhere) are wider, so at 14 they read a size larger than the rest of
Zelium. The menus take 13 DIP, the size of the tabs, the sidebar, the address field and the WebUI
menus. Its card is 82% opaque over a blur of what is under it, and a menu here is a window of its
own, which cannot blur what is behind it, so the card is opaque, as Sonora's is with blur turned
off.

The hairline is drawn by `MenuCardBackground` in `menu_scroll_view_container.cc`, which replaces
the bubble's background: the fill, then a stroke in `kColorMenuBorder`. The bubble border itself
draws only the shadow. The card is drawn in the canvas's pixels, read from its matrix: its edges
are rounded to whole pixels and the stroke is 1 DIP rounded to whole pixels, a half rounded down
as GPUI rounds Sonora's (1 pixel at 1×, 1.25× and 1.5×, 2 at 2×), so the hairline stays sharp at a
fractional scale.

`MenuItemView::PaintBackground()` draws the hover fill itself, anti-aliased, where
`NativeTheme::PaintMenuItemBackground()` left the corners stepped. Under the GTK or Qt theme the
native theme still paints it.

Arrows and checks are lucide glyphs in a 14 DIP box at the row's end, and their ink does not fill
the box: the chevron's ends 4.7 DIP inside it, the check's 1.75. Each box moves out by that much
less 1 DIP, rounded (`GetInkTrim()`), 4 DIP for the arrow and 1 for the check, so their ink ends
where a shortcut's does. In RTL the layout mirrors the box and the arrow flips with it.

A check sits where a submenu's arrow does, and a radio item shows the same check while it is
chosen and nothing otherwise, as Sonora draws one "✓" for both. A box or radio item therefore no
longer takes a column at the start of the menu, and its icon stands in the column of the other
icons (`menu_item_view.cc`, `submenu_view.cc`). The width of the check counts towards the row's
trailing text, so a label never runs under it.

## Shortcuts

A shortcut is drawn as its keys rather than as Chromium's text ("Alt+Left Arrow"), which made
some menus wide. The user asked on 2026-12-13 for icons in place of key names ("не пиши left arrow
в шорткатах. надо иконки для этого использовать"). Keys with a symbol on keyboards are lucide icons
at 12 DIP: Shift (⇧), the arrows, Enter, Backspace, Tab and Space. Ctrl, Alt and Super stay words,
as Windows and Linux keyboards print them and as Sonora names them on Linux. The Mac's ⌃ and ⌥
mean nothing there. The words are Chromium's own `IDS_APP_*_KEY`, so they are translated, and
other keys take the name Chromium gives them ("Z", "F5", "Esc"). Keys stand 4 DIP apart with no
"+" between them: "Ctrl ⇧ V", "Alt ←". `GetShortcutKeys()` in `menu_item_view.cc` builds them
from the item's accelerator, and the item's trailing width counts them.

The column is quieter than the labels and lines up with them (2026-12-14):

- names are the label's font at 12 DIP, regular (the label's weight where that is lighter), in
  `muted_foreground`, and they stand on the label's baseline rather than centred on their own
- the icons of keys are 12 DIP, centred on the height of the names' capitals. Lucide leaves up to
  2 DIP of empty box beside an icon's ink, so each icon is trimmed to about 1 DIP on either side,
  the room a letter keeps (`GetInkTrim()`), and the gap between keys looks the same whether a key
  is a word or an icon
- the colour stays muted under the pointer; Chromium turned it into the selected colour. On a
  fill the GTK or Qt theme or a delegate picks, which may be strong, it still does
- the column stands 24 DIP after the longest label, not 8, so labels and shortcuts read as two
  columns (`SubmenuView::CalculatePreferredSize()`). A menu with only checks and arrows keeps 8

## Shorter labels

Some of Chromium's labels name what the menu already says, or carry user text. The user asked on
2026-12-13 to shorten them ("в этом меню вообще надо подрезать этот текст ... например просто
'Manage search...' пройдись по другим широким меню и почини такие места"). Zelium's own strings
(`IDS_ZELIUM_MENU_*`) take their place:

- address field: "Manage search…", and "Paste and go" or "Paste and search" without the up to
  50 letters of the clipboard they quoted
- page: "Open link in incognito", "Translate selection", "Search image", "Search part of page",
  "Search video frame", "Create QR code", "Copy link to highlight"
- tab: "Move to another window", "Move to new window", "Add to reading list", "Add to new
  group", "Add to group", "Add to split view", "Split with current tab", "Move into split view",
  without the "tab" or "tabs" Chromium's carry

The strings have no translations yet, so `zelium::UsesShortMenuLabels()`
(`chrome/browser/ui/zelium_menu_labels.h`) applies them only while the browser speaks English. In
another language a menu keeps Chromium's translated labels rather than turn English. The labels
that quote a selection in the page's menu ("Search with …", "Go to …") already cut it at 24
letters and stay.

## Colours

Without a theme the user picked, the same condition as Zen's default colours elsewhere
(`zelium_color_mixer.cc`), menus take Sonora's palette in dark and light: `popover` for the card,
`border` for the hairline and separators, `secondary_hover` under the pointer, `secondary_active`
on a highlighted item, `popover_foreground` for text and icons, `muted_foreground` for what is
disabled and for shortcuts, which stay muted under the pointer. An extension, GTK or Qt theme
keeps Chromium's menu colours, which follow it, with Sonora's geometry. `kColorMenuBackground`
also colours the renderer's `<select>` popups, so they follow.

## Icons

The icons are lucide's, the set Sonora uses, at its stroke of 2 on a 24 unit canvas.
`menu_icons.cc` holds them as `gfx::VectorIcon` paths, converted from lucide-static 1.91.0's SVGs
by `scripts/menu_icons.py`: every element becomes absolute commands of one stroked path, and a
shorthand curve gets its reflected control point written out. Rendered back to SVG, every icon
matched the original pixel for pixel. To add an icon, add it to the script's `ICONS` and run it on
the package's `icons` folder, as its docstring shows. Vector icons have mitred joins where lucide's are round, which at 14 DIP is a tenth of a
pixel. Back, forward, undo, redo and the submenu arrow flip in RTL. Lucide's licence is
`LUCIDE_LICENSE` next to them.

Being vector icons, a menu item recolours them as it does Chromium's own: muted while disabled.
Icons, checks and arrows take the label's colour, in every state, as Sonora's do. Chromium drew
them in a lighter colour derived from the label's (`CalculateColors()`), which greyed the icon
of the row under the pointer.

Each menu puts the icons on its own items after it is built, by command:

- the page's menu at the end of `RenderViewContextMenu::InitMenu()`: navigation, save, print,
  cast, translate, view source and inspect; open link in a new tab, window, incognito or split,
  save and copy link; the image, video and audio items; the editing items; search and go to; the
  spelling items and writing direction
- a tab's menu in `TabMenuModel`'s constructor, through `zelium::SetTabMenuIcons()`, the menu of
  normal tabs, Essentials and workspace items alike. Pin and mute show what they will do: a pin
  or a crossed pin, a speaker or a muted one. "Remove from Essentials" keeps the danger colour
- a text field's own items (undo, cut, copy, paste, delete, select all, emoji) in
  `Textfield::UpdateContextMenuContents()`, and the address field's items (paste and go, send to
  your devices, manage search engines, always show full URLs) in `AddOmniboxSpecificItems()`.
  "Paste and go" is a dynamic item whose model asks its delegate for the icon, so
  `OmniboxContextMenuMixin` answers `GetIconForCommandId()`. That is a change to a header some
  45 files include, the one place this patch adds to a header

A mapped command replaces the icon Chromium gives it, so a menu never mixes Material and lucide.
Items Zelium has no icon for keep theirs or have none, such as extension items with their own
icons, and the items of submenus.

Not done from Sonora's menus: the hover fill fading out after the pointer leaves and a row shrinking
while it is pressed.
