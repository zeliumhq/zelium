# The extensions menu

A row of the extensions menu (the puzzle button's bubble) is 36 DIP tall, not Chromium's 44: the
user found the rows huge on 2026-12-10, with eight extensions the list alone was 352 DIP.

The height comes from `DISTANCE_EXTENSIONS_MENU_BUTTON_MARGIN` in `chrome_layout_provider.cc`,
12 in Chromium and 8 here: the row's own button is the 28 DIP extension icon with the margin less 4
above and below it. The same constant is the margin in the menu with site access controls
(`extensions_menu_main_page_view.cc`, behind a feature that is off) and in the account chooser of
"Save to Drive", which get 4 DIP tighter with it.

## Geometry

Patch `extensions` (`extensions_menu_view.{h,cc}`, `extensions_menu_item_view.cc`,
`extensions_menu_button.cc`). The menu is `ExtensionsMenuView`; `ExtensionsMenuMainPageView`
belongs to `kExtensionsMenuAccessControl`, which is off on desktop. It is a card 268 DIP wide
(Chromium's was 320) that starts with the list, and it lines up as zelium's settings and menus
do, on a rail 12 DIP in from the card's sides:

- no title and no close button: the menu closes as the other toolbar bubbles do, on a click
  outside it or Escape, and "Extensions" stays its accessible name
  (`GetAccessibleWindowTitle()`; Chromium's returned nothing, since its title was spoken)
- a row washes 4 DIP in from the card's sides, rounded at 6 so the fill is concentric with the
  card's 10, with 2 DIP between rows (`InstallRoundRectHighlightPathGenerator`). The first row's
  fill starts 4 DIP under the card's top as the last one's ends 4 DIP over its bottom. The
  extension's 16 DIP icon has its ink on the rail and the name starts 40 DIP from the card's side
- the pin and the menu button are 28 DIP controls centred in the row with the same rounded fill,
  side by side, the menu button's fill ending 4 DIP from the card's right edge as the rows' fills
  and "Manage extensions" do on both sides, so every fill in the menu is concentric with the card.
  The menu button's dots are centred 18 DIP from the edge, their ink ends 16.5 DIP from it; a
  28 DIP square can't put that 3 DIP glyph on the 12 DIP rail inside the card. The row's own fill
  ends 4 DIP before the pin. At 268 DIP a name has 160 DIP before it elides, well past "uBlock
  Origin"
- the separator runs between the rails, and "Manage extensions" is a 36 DIP row like an
  extension's, its gear's ink on the rail and its label 40 DIP in, 4 DIP above the card's bottom.
  With no extension in the menu there is no separator over it

Chromium put the text 20 DIP in and the icons about 27, the close button and the menu buttons on
two axes 10 DIP apart, and filled rows from edge to edge. Until 2026-12-16 the menu had the title
"Extensions" with a close button, 44 DIP, over the list, and for a while that day the menu button
ended 8 DIP from the card's right edge, 4 DIP inside the fills of the rows and of "Manage
extensions": its dots' ink 20.5 DIP from the edge against the icons' 12 on the left, and its fill
not concentric with the card's corners. The user caught it on a screenshot.

Seen in the VM on 2026-12-16 with uBlock Origin at 1440x900, dark and light: the card is 268 px
inside its border and 86 px tall, the row's fill is 34 px tall from 4 px under the card's top and 4
px in from its sides, the icon's and the gear's ink start 12 px in and the names' ink 41 (the
labels' 40 plus the glyphs' bearing), the separator ends 12 px from either side, and the menu
button's dots are centred 22 px from the right edge. The pin's ink is 14 px tall and 10 wide beside
the dots' 12; unpinned it is the muted outline. Not seen: an extension that requests access, a long
list, a long name, RTL.

Seen again in the VM on 2026-12-16 at 1440x900 after the menu button moved, on Helium's dark theme
(the card `#1A1C1C`) and on zelium's: the menu button's fill is 28 px square from 236 to 264 px,
4 px from the right edge, as "Manage extensions" fills from 4 to 264 px and the row's own fill
starts 4 px in; the dots are centred 18 px from the right edge and their ink ends 16.7 px from it.
The pinned pin is `#E3E2E2` on both themes, the names' colour; on Helium's theme it was Google's
`#7296FC` before. The icon's and the gear's ink still start 12 px in. A badge doesn't move the
icon (`IconWithBadgeImageSource::Draw()` centres the 16 DIP picture whatever it paints over it);
none was seen, uBlock Origin shows no count on a blank page.

## One list

The extensions are one list in the order of their names. Chromium sorted them into three groups by
their access to the site in the tab, each under a heading and two lines about it: "Full access",
"These extensions can see and change information on this site." over uBlock Origin, and "No access
needed" with its own two lines over the rest. With one extension that was 60 DIP of text over a
36 DIP row, and it told nothing to act on; each row's tooltip still says what the extension can
do on the site.

Only the extensions that request access stand apart (`kWithheld` and `kActiveTab`, Chromium's
"Access requested"): first, under that label alone, muted on the rail on a 28 DIP line, with a
hairline after them when other extensions follow. Clicking one of them still grants it access.
Without such an extension the menu has no label at all. The extensions that have access and those
that need none share `has_access_` (`GetSectionForSiteInteraction()`), so they sort together;
`cant_access_` stays empty, and `Update()` moves an item when its section, not its kind of access,
changes.

## The pin

The pin shows the state, not the action (`ExtensionMenuItemView::UpdatePinButton()`): a pinned
extension has Material's "keep" filled, in the text's colour (`kColorExtensionMenuPinButtonIcon` in
`zelium_color_mixer.cc`) on every theme, one that isn't pinned has its outline in the menu's muted
colour (`kColorMenuItemForegroundSecondary`), which takes the pinned colour under the pointer. The
text's colour is the theme's own, so Helium's grey theme and the themes the user picks take it as
zelium's does (`docs/themes.md`); until 2026-12-16 only zelium's theme set it, and the user found
the pin in Google's blue (`#7296FC` on Helium's dark theme) on a screenshot. The filled
glyph is `keep.icon` without the hole inside, a path in `extensions_menu_item_view.cc`. It is drawn
at 18 DIP in its 28 DIP control, where the menu's icons are 20, so its ink is 14 DIP tall, between
the menu button's 12 DIP of dots and the extension's 16 DIP icon; at 20 it was 15 and the heaviest
mark in the row. Chromium showed a struck-out pin while pinned, 16 DIP of ink in the accent's blue,
and the outline in the icons' colour otherwise, so the brightest glyph in the row meant "unpin". A
pin the ExtensionSettings policy forces is the filled glyph, disabled.

A name under the pointer keeps its colour (`docs/bubbles.md`, Rows).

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
