# The extensions menu

A row of the extensions menu (the puzzle button's bubble) is 36 DIP tall, not Chromium's 44: the
user found the rows huge on 2026-12-10, with eight extensions the list alone was 352 DIP.

The height comes from `DISTANCE_EXTENSIONS_MENU_BUTTON_MARGIN` in `chrome_layout_provider.cc`,
12 in Chromium and 8 here: the row's own button is the 28 DIP extension icon with the margin less 4
above and below it. The same constant is the margin in the menu with site access controls
(`extensions_menu_main_page_view.cc`, behind a feature that is off) and in the account chooser of
"Save to Drive", which get 4 DIP tighter with it.

## Geometry

Patch `extensions` (`extensions_menu_view.cc`, `extensions_menu_item_view.cc`,
`extensions_menu_button.cc`). The menu is `ExtensionsMenuView`; `ExtensionsMenuMainPageView` belongs
to `kExtensionsMenuAccessControl`, which is off on desktop. It lines up as zelium's settings and
menus do, on a rail 12 DIP in from the card's sides (the card is 320 DIP wide):

- the title starts on the rail and its line is centred on the close button, a 28 DIP control 8 DIP
  from the card's top and right edge, rounded at 6 with the fill of a row under the pointer. The
  title row is 44 DIP
- the headings and the descriptions of the sections stand on the rail, the descriptions in the
  secondary text colour
- a row washes 4 DIP in from the card's sides, rounded at 6 so the fill is concentric with the
  card's 10, with 2 DIP between rows (`InstallRoundRectHighlightPathGenerator`). The extension's
  16 DIP icon has its ink on the rail and the name starts 40 DIP from the card's side
- the pin and the menu button are 28 DIP controls centred in the row with the same rounded fill;
  the menu button is in the close button's column, its centre 22 DIP from the card's right edge,
  and the row's own fill ends 4 DIP before the pin
- the separator runs between the rails, and "Manage extensions" is a 36 DIP row like an
  extension's, its gear's ink on the rail and its label 40 DIP in, 4 DIP above the card's bottom

Chromium put the text 20 DIP in and the icons about 27, the close button and the menu buttons on
two axes 10 DIP apart, and filled rows from edge to edge.

The pin takes the colour of the menu's other icons (`kColorExtensionMenuPinButtonIcon` in
`zelium_color_mixer.cc`) where Chromium's was the accent's blue; the glyph shows whether the
extension is pinned. A name under the pointer keeps its colour (`docs/bubbles.md`, Rows).

Seen in the VM on 2026-12-16 with one extension, dark and light: the title, the heading, the
description, the icon's ink and the gear start 12 px in, the separator ends 12 px from the right
edge, the close button's and the menu button's crosses are centred 22 px from it, the row's fill is
248 by 34 px, and the name stays 227 under the pointer in the dark theme, 158 before. Not seen: a
long list, RTL.

## Popups

Patch `extensions` (`extension_popup.cc`). An extension's popup is a bubble card rounded at 10 DIP
like the others (`docs/bubbles.md`), and the page in it is rounded with the card
(`ExtensionPopup::AddedToWidget()`). Chromium drew the popup square (`set_use_round_corners(false)`).

The page's size is capped by `ExtensionPopup::GetMaxBounds()`, read once as the popup is made.
Chromium measured the room toward the popup's arrow, assuming the bubble would mirror when it
didn't fit, which it doesn't on Linux, and gave Wayland the full 800 by 600 since the window's
place on the screen is unknown. A popup opened from the strip at the window's left edge got the
97 DIP left of its button under X11: uBlock Origin was 98 DIP wide with a horizontal scroll bar.
When the toolbar keeps its bubbles in the window (`docs/compact-layout.md`), the popup measures each
corner of its button inside the window, and the screen's work area where the platform knows it,
less the card's shadow, and takes the largest; the frame mirrors the arrow toward the same corner.
A footer button gets the room above it, a button in the first row the room below it. Outside the
strip Chromium's measure is kept.

Seen in the VM on 2026-12-16: uBlock Origin's popup from the first row is 252 by 393 px under
Wayland and X11, where X11 had 100 px with a horizontal scroll bar, and in a window 360 px tall it
ends inside the window and scrolls. Not seen: a popup from the strip's foot, which drags in the VM
can't put there.

## New extensions are not pinned

Patch `extensions` (the `extensions-not-pinned` patch until 2026-12-14). An extension the user
installs waits in this menu until the user
pins it; Chromium pins it next to the puzzle button (`kExtensionsPinnedByDefault`, a feature that
is on, and the profile's pref `extensions.pinned_by_default`, true by default). zelium registers
the pref as false, so a profile that never touched it doesn't pin, and the toggle on
chrome://extensions turns it back on for those who want it. The user asked for it on 2026-12-13:
people install many extensions, and the strip's foot fills up ("сделаем так чтоб расширения при
установке не пинились сами. чтоб человек их сам закреплял"). Extensions pinned before stay
pinned, and so do those the ExtensionSettings policy pins (`toolbar_pin`).

## No outline on hover

Patch `extensions` (the `extensions-outline` patch until 2026-12-14). Chromium draws a rounded
outline around the extensions' buttons
while one of them is hovered, pressed or focused (`ToolbarIconContainerView`'s highlight), unless
`kExtensionsMenuAccessControl` is on, which it isn't on desktop. The outline is a layer placed in
the widget's coordinates when the container's bounds change, so in the sidebar's zones it stayed
behind when the strip moved, off the buttons by some pixels. The user found it on 2026-12-13
("тут ещё какая-то непонятная обводка с экстеншенов"). The container is made without the
highlight, as the container of the pinned actions is. Not seen in the VM, which has no extension
to hover.
