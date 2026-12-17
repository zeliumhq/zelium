# Top bar

Code in `chrome/browser/ui/views/frame/zelium/toolbar_place.h`, with no patch of its own: its pref,
its settings row and its layout are reached through hooks that earlier patches add.

A second layout for the vertical tab strip: the toolbar is a bar across the top of the window
(the strip's toggle, back, forward, reload, the address field in the middle, extensions, the app
menu and the window buttons) and the strip below it holds only tabs. The user asked for it on
2026-12-10 with a screenshot of Zen in that arrangement, which Zen calls "Multiple toolbars".
The setting is the "sidebar and top toolbar" card in Settings → Appearance → Layout, off by
default.

## It was there already

Until the collapsed strip became a rail (compact-layout.md), the toolbar went back to the top of
the window whenever the strip was collapsed: `UpdateSidebarToolbar()` reparents it between the top
container and the strip, and Helium lays the top bar out with the window buttons in it. The
setting makes `ShouldBeInSidebar()` say no for every strip. Nothing of the bar itself is new.

This is one of zelium's two layouts, "sidebar and top toolbar". The other is the toolbar in
the strip ([`compact-layout.md`](compact-layout.md)). Helium's Classic, Compact and Dynamic layouts are gone
([`sidebar-hide.md`](sidebar-hide.md)). Ctrl+S hides the strip here too. The bar stays across
the window and the tabs come as a card under it at the strip's edge. "Hide the top bar" hides
the bar, in compact mode or always, over a docked or a hidden sidebar
([`frameless.md`](frameless.md)).

## The address field in the window's middle

"Centered bar" (`zelium.centered_address_bar`, `kCenteredAddressBarPref` in `toolbar_place.h`, on
by default) keeps the address field on the window's middle line, whatever stands beside it. The
user asked for it on 2026-12-17 with a screenshot of the field off the middle ("чтобы URL-бар
сверху был всегда по центру, несмотря на то, что находится рядом с ним"), and for it to be a
setting of its own beside the one that centers the address inside the field.

- Helium's centering (`ToolbarView::GetCenteredLocationBarBounds()`, `helium.browser.
  centered_location_bar` until then) gave the field a width of the toolbar's less 5 to 12%, up to
  700 DIP, and put it on the toolbar's middle when that fitted between the buttons, else in the
  middle of the room between them: with extensions pinned on one side the field moved by half
  their width. zelium keeps the width and narrows it the same on both sides of the window's
  middle (the parent's, the top container's) until it fits between the buttons, so it never
  moves off that line. Only below the field's minimum width does it fall back to Helium's way.
- `location_bar_is_centered_` of the toolbar watches the new pref
  (`zelium::GetCenteredAddressBarPref()`); Helium's pref is "Centered URL" now, the address in
  the middle of the field, with the full URL too (`OmniboxViewViews`): an address too long for
  the field is elided at its end when unfocused, so its start, the site, stays in sight.

- The pref is `zelium.toolbar_on_top` (`zelium::kToolbarOnTopPref`), a boolean of the profile,
  not synced. Its name is in `toolbar_place.h` and not in `chrome/common/pref_names.h`, which
  most of the browser includes: a new line there rebuilds some 430 files.
- `ToolbarPlaceWatcher`, owned by the browser view, moves the toolbar when the pref changes. It
  keeps the strip region it was last told about in a `ViewTracker`: the browser view has no
  getter for it outside tests, and a window gets a new region when the strip changes its mode.
- Compact mode follows the setting. At first it ignored it, the floating strip holding the
  toolbar whatever was set; the user set both and found no toolbar where they had put it
  (2026-12-10, "в frameless mode тулбара вообще нет"). With the setting on, compact mode is
  Helium's own: the toolbar is its top chrome, which comes at the window's top edge or stays
  with "Always show the top bar", the floating strip holds tabs alone, and the page has Helium's
  rounded frame when that is on (`MultiContentsView::ShouldUseRoundedFrame()` leaves compact
  mode out only while the toolbar is in the strip). The window buttons are in the bar, as
  Helium puts them. See frameless.md for the toolbar in the strip. Since 2026-12-12 compact
  mode is the hidden sidebar, which leaves the bar in place, as "Always show the top bar" did.
- The powerbar works from either place: it takes the address field from wherever the toolbar is.

## Its metrics

The bar is laid out as the sidebar's rows are: its outermost controls, the strip's toggle at one
end and the app menu at the other, are `kSidebarEdgeInset` (8 DIP) from the window's edges, in
line with the address field, the tabs and the foot of the strip below, and its controls have
`kTopBarVerticalPadding` (5 DIP) above and below them. With 28 DIP buttons and address field it is
38 DIP tall, 42 with spacious density (32 DIP controls). Every other bar of the window is 2 DIP
taller, `GetBarHeight()` in `sidebar_metrics.h`, with 6 DIP above and below: the strip's first row
and its foot, the foot of the dots and the plus with this bar on top, and both bars with the window
buttons, in the strip and over the page ([`compact-layout.md`](compact-layout.md)). This bar was
40 DIP too until 2026-12-17, when the user asked for it 2 DIP lower ("давай сделаем топ-бар на 2
пикселя вертикально меньше, то есть уберём паддинг. 1рх сверху 1рх снизу"). Nothing has to be
level with it: the strip starts under it. The window buttons on it take its height. Helium's
toolbar keeps its own margins, 6 at the ends and 3 or 4 above and below (34 or 40 DIP), wherever
it is not beside the sidebar.

- One function gives the toolbar its interior margin, `zelium::GetToolbarInteriorMargin()`, which
  `ToolbarView::LayoutCommon()` asks in place of `TOOLBAR_INTERIOR_MARGIN` (patch
  `sidebar-toolbar`). The buttons that reach the window's edge in a maximized or fullscreen window
  (Fitts' law: the toggle or back at the leading edge, the app menu at the trailing one) take
  their extra width from it too, in `LayoutCommon()` and in `AppMenuButton`: with an inner margin
  of 8 and an extension of Helium's 6 they would stop 2 DIP short of the edge.
- The browser view sizes the top container by the toolbar's height before the toolbar lays out,
  so the margin is set as the toolbar comes to the top and as the sidebar surface comes or goes
  (`UpdateSidebarToolbar()`), not at its next layout.
- The frame's own window buttons in the bar (Linux) are as tall as the toolbar's least height, and
  grow with it.
- The bar with the window buttons that slides over the page with the toolbar in the strip is as
  tall as this bar ([`compact-layout.md`](compact-layout.md)).

The user asked on 2026-12-13 for every corner of the window to have the 8 DIP the "Only sidebar"
layout has at its top-left, the app menu at 8 by 8; the toggle of this bar was then about 6 DIP
from the window's left edge and 3 from its top.

## Verified

In the VM's sway, 1400x900, a new profile with the pref on: the bar is across the window with
the strip's toggle at its left end and the window buttons at its right, the strip below shows
two tabs and "New Tab", and Ctrl+T opens the powerbar over the page. The toggle is in the
settings page with its description (seen under KWin in a frameless window).

Flipped in the settings page of a running window there, the toolbar moves to the top at once
and back.

Compact mode with the setting, "Always show the top bar" and the rounded frame (the user's
settings), 1400x900: the bar is across the top with the window buttons in it, the page is a
card with 8 DIP around it, the strip comes at the left edge as a card under the bar with the
tabs alone, and Ctrl+T opens the powerbar with the field's place in the bar kept.

The floating card under a bar that keeps its room (the toolbar on top or the bookmarks bar
outside zen mode, "Always show the top bar" in it) starts where the page card does, right under
the bar, when the page has the rounded frame: level with it, as both are 7 DIP from the window's
other edges (`kPageCardInset`; the floating card takes it as its padding since 2026-12-17) (`vertical_tab_strip_top_padding_under_bar` in `GetZenModeLayoutState()`). It hung
6 DIP lower, Helium's frame radius less its base padding, which is room for a page without a
card (the user, 2026-12-12, "чтоб оно заподлицо прилегало по вертикали"). Without the rounded
frame it keeps that room. A bar that comes and goes in zen mode doesn't change it: the card
moves with the bar's reveal as before.

Not verified: the strip on the right, a second window, compact mode with the bar not pinned
(it comes at the top edge as Helium's does) or with the sidebar pinned, RTL.

## Not done

- The bar and the page under it look as they did with a collapsed strip in Helium's Compact
  layout. Whether the bar wants the strip's tint and the page its card there was not looked at.
- No picker with pictures of the layouts, as the tab strip's modes have.
