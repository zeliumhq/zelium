# The extensions menu

A row of the extensions menu (the puzzle button's bubble) is 36 DIP tall, not Chromium's 44: the
user found the rows huge on 2026-12-10, with eight extensions the list alone was 352 DIP.

The height comes from `DISTANCE_EXTENSIONS_MENU_BUTTON_MARGIN` in `chrome_layout_provider.cc`,
12 in Chromium and 8 here. The pin and the menu button of a row are a 20 DIP icon with that
margin around it (44, now 36, square); the row's own button is the 28 DIP extension icon with the
margin less 4 above and below it. The same constant is the margin in the menu with site access
controls (`extensions_menu_main_page_view.cc`, behind a feature that is off) and in the account
chooser of "Save to Drive", which get 4 DIP tighter with it.

Seen in the VM with one extension: the row's highlight is 36 px tall. "Manage extensions" below
the separator keeps its own 44. Not seen: a long list, the pinned state's icon, RTL.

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
