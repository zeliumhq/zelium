# Compact layout

zelium has no toolbar across the top of the window. The app menu, profile, navigation and the
address field sit at the top of the vertical tab strip, extensions and workspaces at its foot, and
the page takes the full height of the window. The window buttons are in the window's corner: in the strip when it
is on their side, else in a bar that opens above the page. The mockup is
[`design/compact-layout.html`](../design/compact-layout.html).

The work comes in two steps:

1. The toolbar moves into the strip (`patches/zelium/sidebar-toolbar.patch` and
   `chromium/chrome/browser/ui/views/frame/zelium/{sidebar_toolbar,window_controls}.{h,cc}`).
2. The strip gets its own tinted surface, the active tab and Essential become white cards, and the
   page becomes a card with 8 DIP margins (7 since 2026-12-17), radius 10 and a soft shadow
   (`patches/zelium/frame.patch`, the `sidebar-surface` patch until 2026-12-14,
   `zelium/sidebar_surface.{h,cc}` and
   `chromium/chrome/browser/ui/color/zelium_color_mixer.{h,cc}`).

## The strip, top to bottom

| Part | Height | Contents |
| --- | --- | --- |
| First row | 40, 44 with spacious density (`GetBarHeight()`) | app menu, the sidebar button (hides the sidebar) and the profile at the window's edge, back, forward and reload at the other end (mirrored with the strip on the right; the window buttons come before the app menu when they are in the strip) |
| Address | 32, or the location bar's own height when that is more (touch UI) | the location bar, inset by the strip's side padding |
| Gap | 8 | the Essentials grid, when it has tiles, puts its own 6 DIP inset into the gap: the tiles are 8 DIP below the field, not 14, and 8 DIP above the tabs (`kEssentialsTabsGap`) |
| Essentials and tabs | the rest | as before |
| Foot | 40, 44 with spacious density (`GetBarHeight()`), at the bottom edge | downloads, extensions, pinned actions from the left; the workspaces' dots in its middle; the workspaces' plus at the right ([`toolbar-zones.md`](toolbar-zones.md)) |

The first row and the foot are bars (`sidebar_metrics.h`): a toolbar button's height,
`kToolbarButtonHeight` (28 DIP, 32 with spacious density), plus 12 DIP, `GetBarHeight()` (40 DIP,
44 with spacious density). Inside the strip, those 12 DIP split asymmetrically into
`kSidebarEdgeInset` (8 DIP) on the outer edge and `kSidebarInnerGap` (4 DIP) on the inner edge
(`8 + 4 == 2 * kBarVerticalPadding`), keeping every corner button at a concentric 8 × 8 DIP inset
from the window's corners while pulling the first row 4 DIP above the address field and the foot
4 DIP below the tabs, in both densities. The outermost buttons, the address field and the tiles are
8 DIP from the window's edge at the sides (`kSidebarEdgeInset`): the strip's 6 of padding (8 when
spacious) and the 2 the strip is in from the window's edge (0 when spacious). The floating card's
outline is the outermost of those, which leaves 5 and 7 inside it. The window-controls bar over
the page keeps the same `GetBarHeight()` (40 / 44 DIP) centered at 6 DIP above and below, so
everything along the window's top stays level. The toolbar on top is 2 DIP lower, 5 DIP above
and below, since 2026-12-17 ([`top-bar.md`](top-bar.md)): nothing is beside it.

The vertical room went back and forth. On 2026-12-10 it was 4 at the top and the bottom, raised
to the 5 of the sides; on 2026-12-13 the window had 8 at the sides and 6 at the top and the
bottom, a 40 DIP row and the foot 2 above the bottom, and it got 2 more at each: a 44 DIP row and
a 36 DIP foot 4 above the bottom edge. Later that day 6/6, 6/4 and 8/4 were compared on
screenshots and 8/4 won (8 DIP outer,
4 DIP inner, mirrored in the foot as 4 DIP inner / 8 DIP outer): the first row stays as tall as the
toolbar on top and the window-controls bar over the page (40 DIP normal, 44 DIP spacious), while
all four outer corners stay concentric at 8 × 8 DIP. All of it is whole DIP from the strip's own
edges, so a scale factor gives the same number of pixels on every side.

The foot's buttons at both ends are 8 DIP from the window's edge as well since 2026-12-13: the
foot's start zone kept 2 DIP of spacing before its first button, which stood at 10
([`toolbar-zones.md`](toolbar-zones.md)). On KDE a screenshot shows one pixel more
at the window's left and bottom edges than inside the window, 11 and 9: the outermost column and
row are the frame's own edge line, drawn over the window's border, not room the browser view
keeps; under sway, without that line, the same layout measures 10 and 8.

## The toolbar moves, it is not rebuilt

`ToolbarView` keeps its children, its controllers and its accelerators. `UpdateSidebarToolbar()`
reparents the whole toolbar between the top container and `VerticalTabStripRegionView` with
`AddChildView(View*)`, which keeps it in the widget: the buttons never see a `RemovedFromWidget()`.
It runs when the strip changes sides, when the sidebar is hidden or put back, and when zen mode
changes. The toolbar lives in the strip only for normal browser windows with the vertical strip.
The check for a tab strip in the toolbar (Helium's Compact layout) is still there, but that layout
is gone ([`sidebar-hide.md`](sidebar-hide.md)). A hidden sidebar keeps the toolbar, see "A hidden
sidebar" below. Zen mode ("Compact mode" in the settings) keeps it in the strip, see
[`frameless.md`](frameless.md).

In the strip:

- The region lays out the toolbar over its whole area and insets the tabs by the toolbar's rows.
  A view targeter on the toolbar only takes events in those rows, so the tabs between stay
  reachable.
- The toolbar's flex layout keeps back, forward and reload in the first row. The location bar,
  the app menu, the collapse button and the profile are ignored by it and placed by
  `LayoutSidebarToolbar()`.
- The location bar is 32 DIP high in the strip. `kLocationBarHeight` stays 28: it also sizes the
  toolbar's buttons. The omnibox popup sized its cutout and the start of its rows by that
  constant; `OmniboxPopupViewViews::GetTargetBounds()` and `RoundedOmniboxResultsFrame` now add
  what the bar's real height has over it.
- The buttons after the location bar, but for the app menu and the profile, move into a
  `SidebarFoot` with a flex layout of its own. The extensions and pinned actions containers use
  animating layouts that need a flex layout parent: placed by hand they stay stuck at the width
  of one button. The app menu stays a toolbar child because `ToolbarView` finds it by its index.
  The buttons go back in their order to the foot's place, not to recorded indices: the collapse
  button moves between the first and the last place when the strip changes sides.
- The first row is the one of Zen (since 2026-12-10): the
  app menu and the collapse button at the window's edge, back, forward and reload at the other
  end, above the end of the address field. These are now the defaults of the row's two zones,
  with the profile button after the collapse button since 2026-12-18, and the user drags any of
  them elsewhere (docs/toolbar-zones.md); the app menu and the collapse
  button were placed by hand at the edge until 2026-12-11. In the top toolbar back and reload
  never give up their place, and the collapse button goes with Chromium's responsive buttons,
  which in a strip too narrow for the row put the three over the collapse button or hid it: in
  the strip the three get flex rules that let them go one by one, forward, then reload, then
  back, the collapse button one that keeps it (`SetStripFlexRules()`), and all four their own
  rules back when the toolbar returns to the top. The zone at the window's edge keeps the least
  room its buttons need, and the other gives way.
  The app menu was at the foot first, where it was out of place. Its dots lie in a row
  (`views::kMoreHorizIcon`, set in `BrowserAppMenuButton::UpdateIcon()`), in a top toolbar too.
- The app menu opens over the page (`GetSidebarToolbarMenuAnchor()`, asked by `AppMenu::RunMenu()`):
  to the right of its button with the strip on the left. Chromium opens it to the left, as from the
  far end of a top toolbar, which from the window's edge in a strip on the left is out of the
  window; with the strip on the right that stays.
- Two changes to `MenuController` keep that menu whole and in place on Wayland, where Chromium
  doesn't know where the window is on the screen: its bounds for the screen are the display's work
  area moved to (0,0), and a menu's anchor is relative to the window. It no longer cuts a menu to
  the room above or below its anchor (`CalculateBubbleMenuBounds()`), which there was the room in
  the window: the last items of the app menu were behind a scroll arrow in any window not much
  taller than the menu. The compositor, which knows the screen, flips or shrinks the menu. This
  is for every menu but context menus. And the menu of a button in the lowest quarter of its
  window asks the compositor to open upwards first (`SetAnchorParametersForItem()`): it would
  open downwards wherever the screen has room below the window. This is for the menus of buttons,
  not for context menus or comboboxes.
- Helium's "Centered address bar" moves the field in a toolbar on top and has no field to move
  in the strip, where the field is as wide as the strip. The text of the address is centered by
  another setting, "Minimal URL in the address bar" (`UpdateSteadyStateTextAlignment()`), so
  with both on by default, turning the first off changed nothing in the strip (seen
  2026-12-10). The text was then centered only with both settings on, wherever
  the field is. Since 2026-12-17 Helium's setting is "Centered URL" alone, with the full URL
  too, and the field's place in a toolbar on top is "Centered bar" ([`top-bar.md`](top-bar.md)).
  A full URL can be centered too: an unfocused field elides it at its end, so the site stays in
  sight. At first that held in the strip alone and a toolbar on top was as in Helium; the
  rule then depended on where the field was, and the field is asked while it moves: taken out
  of the powerbar's panel it loses the focus, which is when it aligns its text, and it was not
  in the strip at that moment, so the text came back centered with the setting off now
  and then (seen the same day). Seen with the setting off and
  the minimal URL on: left-aligned text in the strip and in a toolbar on top, the same pixels
  before and after the powerbar was opened and closed. The field aligns its text again when
  the pref changes; that wasn't tried in a running browser.
- The overflow button is hidden: the first row holds few buttons and the rest have rows of their
  own. `ToolbarController` is skipped.
- The frame hides its caption buttons (`OpaqueBrowserFrameView::ShouldShowCaptionButtons()`); see
  the next section for where they went.
- The empty parts of the rows stay a caption area, so the window can be dragged by them. The
  strip, not the browser view, asks the toolbar about them, after its resize area: the strip's
  edge still resizes it, and the frame still finds its resize borders there.

## The window buttons are in the window's corner

There is no title bar row left, and minimize, maximize and close belong in the window's corner
(`zelium/window_controls.{h,cc}`, with the pointer-reveal heuristics isolated and unit-tested in
`zelium/top_edge_reveal_policy.{h,cc}`). Where that is depends on the side of the strip.

### In the strip, when the strip is on the buttons' side

With the strip on the right (and the desktop's buttons on the right) the window's corner is the end
of the strip's first row, and the buttons are there all the time.

- They are 28 DIP apart, as the toolbar's buttons in that row are, and share the first row's
  8 DIP top / 4 DIP inner vertical midline so their highlights and icons line up with the toolbar
  buttons beside them. The one at the window's edge is wider by the distance of the strip's content
  from that edge: its icon is in line with the tabs below, and a click in the window's very corner
  still hits it.
- The toolbar's first row leaves them their room: `GetFirstRowEdge()` asks
  `GetWindowControlsWidthInStrip()` where the app menu may begin on that side.
- They are the same view as the bar below, a child of the browser view above the strip in the child
  order, which the browser's layout puts on the strip's corner. It has a layer because the strip has
  one, and paints nothing behind the buttons.
- The toolbar under them is empty and reports a caption area, so `BrowserView::NonClientHitTest()`
  asks `IsOverWindowControlsInStrip()` first.
- `UpdateSidebarToolbar()` runs when the strip changes sides and brings the buttons in line
  (`UpdateWindowControls()`); so do the window's bounds and show state. What neither tells about,
  the side the desktop puts its buttons on, is noticed by the next layout, which can't change views
  and posts the update.

### In a bar that slides over the page, otherwise

With the strip on the other side the corner is above the page. The buttons are in a bar there that
is closed most of the time. It opens as soon as the pointer moves up or along the edge in the top
8 DIP of the window above the page, or leaves the window over the top edge near the buttons, and
closes 600 ms after the pointer left its row, onto the page or out of the window alike. Its row is
as tall as the toolbar on top ([`top-bar.md`](top-bar.md)), `GetBarHeight()`: 40 DIP, 44 with
spacious density, the buttons' 28 DIP highlights 6 DIP from its top and bottom with normal
density. Until 2026-12-13 it was 44 DIP, the height of the toolbar's first row in the strip,
taller than the usual top toolbar. The strip's first row became as tall the
same day, and so did the bar in the strip beside it: the window buttons are level with the
strip's buttons on the window's other side, and the card's top under the open bar is level with
the top of the address field beside it.

The rules for when it opens and closes were made simpler on 2026-12-13. Until then the bar also opened for a pointer that came into the window over the top
edge and crossed the band on its way down, and closed again 450 ms later; it opened for a pointer
that left over any part of the top edge; it stayed 450 ms after the pointer left it on the page and
1000 ms after it left the window; and the pointer kept it open anywhere over the card's rounded top
and 10 DIP below that, up to 74 DIP from the window's top, so a pointer at rest there kept it until
it moved, which left it on screen for a long time for no visible reason.

- The bar slides down over the page, which stays where it is, and so does what is beside it: a
  side panel, the bookmarks bar, infobars. Until 2026-12-13 it moved all of that down as it opened.
  The browser's layout asks for the bar's bounds after it placed the strip
  (`GetWindowControlsBarLayout()`); the bar takes nothing off the area beside the strip
  (`WindowControlsBarLayout::height` is 0) and says how far its row reaches over the page
  (`overlay_height`).
- The bar and the band that opens it span the page's column alone: between the strip and a side
  panel ("Customize Zelium", bookmarks, reading list), whose header with its close button stays as
  it is at the window's top. Until 2026-12-16 the bar spanned the side panel's column too and
  opened over that header, covering its close button. The layout places the side panel after the
  bar, so it works out first what the side panel will take on its side, as it places it: its width
  times its animation value (`side_panel_room` in `CalculateProposedLayout()`), and gives the bar
  the area beside the strip less that (`page_column`). The bar's bounds and the area the reveal
  policy looks at (`TopEdgeRevealPolicy::Window::area`) are that column, so as the side panel
  slides in, is resized or slides out the bar follows the page's edge, and with the side panel
  closed it reaches the window's corner again. With the side panel on the buttons' side:
  - the buttons are at the end of the column, right beside the side panel;
  - the top edge above the side panel doesn't open the bar, nor does a pointer that comes into
    the window or leaves it over the top edge or the side edge there: those edges are the side
    panel's, as the side edge beside a strip on the buttons' side is the strip's;
  - the open bar closes for a pointer that goes onto the side panel as for one that goes onto the
    page, 600 ms after it left the row. A side panel closed with its close button slides out from
    under the pointer, and the column with the bar's row comes under it, the window's close button
    right where the pointer clicked: the bar closes at once then, without its slide
    (`TopEdgeRevealPolicy::Verdict::kHideNow`, `WindowControls::Close()`), before its buttons get
    under the pointer, so a second click doesn't close the window. A move to where the pointer
    was, which Aura sends when what is under the pointer changes, neither opens the bar nor keeps
    it (`OnPointerMove()`): until 2026-12-16 the open bar stayed for as long as the pointer rested
    there, the window's close button under it;
  - the button at the column's end gets no extra room (`GetWantedEdgeRoom()`): the page card
    reaches the side panel there, and the button's 40 DIP are above the card's edge, as the
    other buttons are. The bar's row and the side panel's frame are one surface, and the card's
    top that the bar rounds below its row ends at the side panel as the card does.

  A side panel on the strip's side, between the strip and the page, takes its room off that end
  of the column, and the buttons stay in the window's corner. Nothing of the side panel changes:
  no strip above it, no buttons in its header. With "Hide the top bar" the toolbar on top
  stops at the side panel in the same way ([`frameless.md`](frameless.md)).

  Verified on 2026-12-16 under sway, 1440x900, with "Customize Zelium" open, the
  rounded frame on and off: the pointer going up over the side panel, along the top edge above it
  and onto its close button leaves the bar closed; the top edge above the page opens it over the
  column alone, its close button about 19 DIP from the card's edge beside the side panel, the
  card's rounded corner meeting the side panel; with the side panel closed it reaches the window's
  corner again. In 40 frames of the side panel closing under the open bar the buttons follow the
  column's end, and the bar is gone in the frame where its row reaches the pointer on the side
  panel's close button. The side panel on the left (`side_panel.is_right_aligned` false) leaves
  the buttons in the window's corner and its top edge doesn't open the bar; with the sidebar on
  the right the buttons stay in its first row. Buttons on the left are covered by the unit tests
  only (`TopEdgeRevealPolicyTest`, both sides).
- Over a page card (the rounded frame) the row takes in the 7 DIP room the card keeps from the
  window's edge, so what shows of the card starts right under the row, 40 DIP down (44 with
  spacious density). Below the row the bar paints the top of the card as it is with the bar
  closed: the surface in its corners, rounded with the card's radius, the card's outline, and
  its shadow on the surface (`PaintPageCardTops()` in `sidebar_surface.cc`, one card for each
  pane of a split). The page shows as a card under the bar, as it does under the toolbar on top,
  without moving. The bar keeps the corner radius as the top bar does since 2026-12-13. The
  first version filled the corners with the surface alone, and the dark edge of the rounded
  frame was gone while the bar was open, its side shadow and outline running straight up to the
  row (seen 2026-12-13). Only the row takes the pointer (a `ViewTargeterDelegate`), not the
  rounded corners: the page under them does, and the bar closes over them as over the rest of
  the page.
  Measured (dark theme, a white page): the card's top under the open bar matches the
  closed bar's pixel for pixel from 3 px above the card's top to 31 px below it, but for the
  antialiasing of the curve. Left as it is: the card's
  shadow above its top darkens the row's lower 8 DIP a little, as it does the surface there with
  the bar closed.
  Without the rounded frame the bar is its row alone. Something between the page and the
  window's top (the bookmarks bar, an infobar) leaves the card out of it too. The card's place
  and radius come from the last layout, so a layout that moves the card under the open bar is
  followed by one that fits the bar to it (`CheckOverlayHeight()`). The first version kept the
  room under a 40 DIP row, and the page showed 8 DIP lower than the address field beside it.
- The bar slides in from above the window's top edge, the buttons with it: the view grows with
  the slide and paints itself and lays out its buttons shifted up by what is still to come.
- The bar is a child view of the browser view, above the page in the child order, with a layer
  above the page's: `Widget::ShouldDescendIntoChildForEventHandling()` gives the pointer to it
  over the page's window. It is right under the strip in the child order (`PlaceBar()`), unlike
  the bar in the strip's first row, which is over it: a hidden sidebar brought out while the bar
  is open hangs on the top of the card the bar paints (below), in the window's corner on the
  card's own corner, and is over it as it is over the card with the bar closed. With the bar over
  the strip, the card's dark outline went over the sidebar's light one along its top, and a clip
  of the sidebar's rounded shape out of the bar left its corner looking bitten (seen
  2026-12-13): the bar's soft edge and the sidebar's own were in one
  place, and the page under both showed through.
- The buttons are on the side the desktop puts the close button on, in the order of
  `WindowButtonOrderProvider`. Each takes the bar's full height and 40 DIP of its width, so the
  last one reaches into the window's corner. Over a rounded page card in a restored window (when
  `!IsMaximized()` and `GetCardsUnder().has_value()`), the button at the window's edge is wider by
  the 7 DIP (`kPageCardInset`) the page card keeps from it, so its icon is 27 DIP from the edge,
  not 20, in line with the card's side; in maximized windows or without a rounded card under the
  bar (`rounded_frame = false` or bookmarks bar above the page) `edge_room` is 0. Border and
  highlight insets convert physical side to logical leading (`on_left != IsRTL()`) so RTL windows
  keep the extra room on the outer window corner rather than between buttons.
- A hidden sidebar that is out while the bar is open moves down with it, its top level with the
  top of the card the bar rounds, 40 DIP down when the bar is open (44 with spacious density)
  (`PutStripUnderWindowControlsBar()`), and with the same radius ([`tab-rows.md`](tab-rows.md)). The page card's corner showed above the card's on
  2026-12-12, when the bar still moved the page.
- Overlay stacking goes through `zelium::RestackBrowserOverlays()` (`browser_overlays.h`), keeping
  `WindowControlsBar` under the strip when over the page, directly above the strip when `in_strip`,
  and always under `Powerbar::Panel` and `find_bar_host_view_`. The dead `!overlay` / `page_room_`
  branch from zen mode is removed, the slide animation runs on the compositor via
  `views::AnimationDelegateViews`, and `SetClipLayerToVisibleBounds(true)` (refreshed on
  `VisibilityChanged` / `AddedToWidget`) clips the bar's layer to `BrowserView`.
- The rest of the bar is a caption area: `BrowserView::NonClientHitTest()` asks
  `IsWindowControlsBarCaption()`, so the bar moves the window and takes a double click as a title
  bar does.
- An event monitor on the browser window sees the pointer over the page. A pressed mouse button
  doesn't open the bar: a text selection dragged to the top edge only passes by.
- The bar opens the way the tab strip of compact mode does at the window's side edge: one event
  in the band is enough, and there is no wait. The first version waited for the pointer to rest
  for 120 ms, so a pointer leaving the window wouldn't open it; that is the pointer one aims
  at the close button of a window that isn't maximized, which then got no bar where the strip
  beside it had opened. The window's border around the browser view, where the window is resized,
  counts as the edge next to it (`kBorderReach`).
- The move in the band has to go up (or along the very top edge when not arriving from outside,
  within `kMaxHeadingGap = 250 ms` of the previous move), ignoring zero-delta Aura moves. A pointer
  entering the window from outside over the middle of the top edge does not open the bar; one
  entering directly over the window buttons (within `kArrivalReach = 40 DIP`) opens it right away
  so approaching the close corner from another monitor or panel never locks the bar closed.
- On `kMouseExited`, a posted `CheckPointerLeft()` calls `zelium::IsPointerOverWidgetOrOwned()`
  (and is cancelled by any immediate child-window move), so moving into WebContents or an owned
  bubble never falsely triggers `LeftOverTopEdge()` or `pointer_left_`. A true exit over the top
  edge or adjacent side edge within `kCornerReach` (96 DIP) of the buttons opens the bar for 600 ms.
- The window's side edge beside the buttons counts as the top edge's end, 96 DIP down from the
  corner (`kCornerReach`): a pointer flicked at the close button from the middle of the window
  comes at the corner at an angle and leaves over the side edge below it. In the test at 45° it
  left 46 DIP below the corner, more than the bar is tall. Not with the tab strip on that side,
  whose edge it is.
- After a leave the pointer's last position says nothing until the next move (`pointer_left_`):
  it would still be in the band and the bar would stay open for good.
- The bar follows the browser view's bounds and the window's show state: maximizing from the bar
  swaps the icon and lets the bar close when the pointer is no longer on it. Minimizing and
  fullscreen close it at once.

### Both

- "Window controls", a chip under the layout pictures, turns the buttons off
  (`zelium.window_controls`, `zelium::kWindowControlsPref`, on by default, not synced): no buttons
  in the strip, no bar at the top edge, and with the toolbar on top no buttons of the frame's in
  it (`OpaqueBrowserFrameView::ShouldShowCaptionButtons()`). The window is then closed and moved
  with keys and the desktop's own ways, as tiling desktops do anyway. The chip came on 2026-12-13,
  after a third layout built for "sidebar and a bar with the window buttons" had turned out to
  be the bar at the top edge. The chip is grey with the system
  title bar, whose buttons are the desktop's. A popup's or an app's window keeps the frame's
  buttons whatever the chip says (`AreWindowControlsShown()`): it has no other way to close.
- The view is built once per window from the desktop's buttons; a change of which buttons there
  are while the browser runs shows after the toolbar next leaves the strip and comes back.
- No buttons when the frame has none of its own: with the system title bar, in fullscreen, when
  the window manager draws a title bar, or when the desktop asks for no window buttons at all
  (tiling window managers). With the toolbar back on top ("Toolbar on top") the frame shows its
  buttons again and these are gone.
- Not in the card of a hidden sidebar either, which is not the window's corner: there they are in
  the bar that opens above the page ([`sidebar-hide.md`](sidebar-hide.md)).

Verified on 2026-12-13 (sway, 1440x900, light, white page, rounded frame at the default
20 DIP window radius): with only the sidebar on the left the bar opens over the page and the page's
text stays where it was; the card's top shows at 40 DIP (the row's height then), level with the address field's row, with
both top corners rounded at 12 DIP under the bar (zoomed). With compact mode the open bar and
the hidden sidebar brought out under it are level at 40 DIP, the sidebar's card at the page card's
radius. "Window controls" off: no bar with the sidebar on the left, nothing at the end of the
sidebar's first row on the right, and no frame buttons and no room for them with the toolbar on
top; toggled from the settings page it applies at once. Not verified: a popup with the chip off
(sway tiles it, and a tiled popup has no buttons with the chip on either), the slide caught
mid-way, KDE's own corners, and a bookmarks bar under the open bar.

### On macOS

AppKit draws close, minimize and zoom itself, in a title bar over all views, so zelium draws no
buttons there. It leaves AppKit's their room and moves, hides and shows them. The code is in the
`IS_MAC` parts of `window_controls.{h,cc}` and in the `frame` patch.

- **Height.** AppKit centers its buttons in a title bar whose height it asks the browser for
  (`BrowserNativeWidgetMac::GetWindowFrameTitlebarHeight()`). With the toolbar on top that is the
  toolbar's height, 38 DIP. With the toolbar in the strip it is 44 (48 with spacious density),
  `GetTitleBarHeightInStrip()`, twice the distance from the window's top to the middle of the
  first row's buttons. Without it the height was 0, as there is neither a tab strip nor a toolbar
  on top, and the buttons were off the window's top edge. AppKit asks again when it lays the title
  bar out, so moving the toolbar between the strip and the top makes it do that.
- **Room.** The first row's near zone starts at 76 DIP (69 before macOS 26), 6 past AppKit's last
  button, where the frame reports it (`GetNativeButtons()`). In a sidebar of the default 260 DIP
  this leaves forward no room, so the row has back and reload until the sidebar is about 280 wide.
- **The strip's top.** Chromium's layout starts a vertical strip below the window buttons when no
  toolbar is above it. That is 30 DIP, with nothing but the frame's own colour over it. With the
  toolbar in the strip the layout gets no room to keep clear
  (`BrowserViewLayoutDelegateImpl::GetBrowserLayoutParams()`), and the strip starts at the
  window's top.
- **Out of the strip.** With the sidebar on the other side, or hidden, AppKit's buttons are hidden
  too, and come and go with the bar over the page (`GetFrameButtonsOpacity()`). They fade in at
  their place rather than slide. The bar also opens from above a hidden sidebar that is out:
  the buttons and the sidebar are on the same side by default, and the card would keep it closed.
- "Window controls" off hides them everywhere but in fullscreen's menu bar.

Not verified on a Mac yet.

## The sidebar surface

In a normal window (the strip docked, hidden or floating in compact mode) the chrome is one
tinted surface: the strip, the toolbar in it or above it, the bookmarks bar, a side panel's frame
and the room around the page. `zelium::UpdateSidebarSurface()` keeps a flag on the browser view;
what paints asks `zelium::UsesSidebarSurface()`. Helium's other layouts kept its flat look. They
are gone ([`sidebar-hide.md`](sidebar-hide.md)), and the flag is off only in windows that are not
normal browser windows.

Chromium paints all of that chrome through `ThemedBackground`, with the theme's toolbar or frame
colour or image. On the surface it paints `kColorZeliumSidebar` for both, so nothing has to be
recoloured view by view; a theme's images don't show there.

| Colour | From | Used for |
| --- | --- | --- |
| `kColorZeliumSidebar` | `kColorSysHeader` | the surface |
| `kColorZeliumSidebarCard` | `kColorSysBase` | the active tab, the active Essentials tile, the address field under the pointer |
| `kColorZeliumSidebarHover`, `...Selected` | the card at 50% and 70% (33% and 65% for a dark card) | a tab under the pointer, a selected tab |
| `kColorZeliumSidebarField` | between the surface and the card | the address field |
| `kColorZeliumSidebarCardEdge`, `...CardShadow` | black or white with alpha | the card's hairline and shadow; a top highlight on a dark card |
| `kColorZeliumPageOutline`, `kColorZeliumPageShadow` | black with alpha | the page card |

- Helium paints both the frame and the toolbar with the base colour, so the tint can't come from
  either. The header colour is what stock Chromium paints its frame with: neutral grey with
  Helium's grey theme, tinted once the user picks a colour in "Customize Chrome". An extension
  theme keeps its own frame and toolbar colours. Alphas, edges and shadows go by how dark the card
  or the surface is, not by the colour mode: an extension theme may be dark in light mode.
- A tab fills itself in `VerticalTabStyleViews::PaintTab()` through `zelium::PaintSidebarRow()`.
  Rows are 30 DIP and touch, so the fill leaves the row's last line free and the card's shadow goes
  there. Essentials tiles use `zelium::PaintSidebarCard()` at their full height, level with the
  plates beside them; the tile's clip cuts the shadow off and the edge stays.
- The page card needs Helium's "rounded frame" setting; without it the page fills its area as
  before. `MultiContentsView` insets a single page by 7 DIP (0 on a side with chrome attached: a
  side panel, the bookmarks bar, an infobar), `ContentsContainerView` gives it radius 10
  and the outline, and `MultiContentsBackgroundView` paints the surface and the shadow under it.
  In a split, both panes are such cards: `MultiContentsView` scales the insets the layout gives it
  from Helium's 3 DIP to 7, so the ones it animates still move smoothly, and the panes get the
  radius and the shadow. They keep Helium's outline, which marks the active pane. With nothing
  attached above the panes they get the top inset the layout leaves out because it counts on the
  toolbar there.
- Beside the strip the page, or a pane, keeps 1 DIP: with the strip's 6 DIP of padding the cards
  in the strip are 7 DIP from it, as the page is from the window's edges (`kPageCardInset`). Until
  2026-12-17 both were 8 DIP. The rounded frame is 1 px thinner since then, and the strip's
  content kept its 8 DIP from the window's edge (`kSidebarEdgeInset`, the 8/4 above). The browser's layout
  sets that room on `MultiContentsView` (`UpdatePageInsetsBesideStrip()`), because it alone knows
  when a side panel on the strip's side comes between them and takes the room away; the view is
  laid out again when the value changed. The room is outside the split drop target, which keeps
  it too.
- The strip keeps 2 DIP between its content and the window's edge
  (`GetStripRoomAtWindowEdge()`): the address field, the tiles, the tab rows and the foot are
  8 DIP from the window's edge and 7 DIP from the page. Beside a page with no card of its own,
  the rounded frame off and no split, the page is right at the strip's edge and keeps no room, so
  the strip keeps it on that side too (`GetStripRoomAtPageSide()`); until 2026-12-13 it didn't,
  and the content there was 6 DIP from the page. `UpdatePageInsetsBesideStrip()` notes whether
  the page keeps the room and lays the strip out again when that changes: the rounded frame turned
  on or off, a split started or ended, fullscreen.
- In a split the panes have the page card's outline, and the active one the quiet outline
  Chromium gives the inactive pane (`kColorMultiContentsViewInactiveContentOutline`) in place of
  the bright one. The 3 DIP highlight of a pane stays Chromium's.
- Without the rounded frame the page reaches the window's top edge, and the layout leaves out the
  separator Helium draws above the page: there is no toolbar to separate it from. The open bar
  with the window buttons brings it back.
- What is above the page changes with the bookmarks bar and an infobar.
  `MultiContentsView::IsTopChromeAttachedForBorder()` looks at the top container and the infobar
  container, and `BeforeApplyLayout()` updates the corners when the answer changed.
- The shadow is painted inside the page area, so the strip's side has only what fits in those
  2 DIP; the outline is all around. `BeforeApplyLayout()` repaints the background when a page or
  a pane is about to move: dragging a split's divider moves the panes and nothing else.
- When the flag flips (a layout change) the widget gets a `ThemeChanged()`: tabs, tiles,
  the address field and the page's background pick their colours when the theme changes or when
  they paint.

## Bubbles open toward the page

On Linux, `PlatformStyle::kAdjustBubbleIfOffscreen` is false: a bubble never mirrors its arrow to
stay on screen. From a strip at the window's left edge, the bookmark star bubble opened to the
left of the window and the profile menu below the screen. The toolbar sets
`views::kKeepAnchoredBubblesInWindowKey` (`ui/views/bubble/bubble_keep_in_window.h`) while it is in
the strip; a bubble anchored in it mirrors to stay inside the anchor's window. The profile menu
also caps its height by the room below its button except on Windows, so it measures the room
above its button too when it is kept in the window. An extension's popup sizes its page by the
room of the best corner of its button inside the window (`ExtensionPopup::GetMaxBounds()`, see
[`extensions-menu.md`](extensions-menu.md)).

## The address popup is wider than the field

The address field is about 250 DIP wide, too narrow for suggestions. With the strip on the left,
`OmniboxPopupViewViews::GetTargetBounds()` makes the popup 600 DIP wide, up to 8 DIP from the
window's right edge, and `RoundedOmniboxResultsFrame` cuts out only the location bar. The focused
location bar takes the popup's colour, so the top row reads as one wide input. A strip on the
right keeps Chromium's popup.

## A hidden sidebar

The strip has no collapsed form. Until 2026-12-10 the toolbar went back to the top of the window
when the strip collapsed, as in Zen's "Collapsed toolbar". That bar went, and for a day the collapsed strip
was a rail of icons, 42 DIP wide, that kept the toolbar and opened over the page for the pointer
and for the focus in the address field (patch `rail`, gone since 2026-12-12). Since 2026-12-11 there is no rail:
what collapsed the strip hides the sidebar, the page takes the window's width, and the
whole strip comes over the page as a card, with the first row, the address field and the foot as
they are in the docked strip. [`sidebar-hide.md`](sidebar-hide.md) has the rest.

`LayoutSidebarToolbar()` has one arrangement left. The rail's column, its two-row foot and
`IsRail()` are gone, and so is `IsAddressFocusedInStrip()`: the focus in the address field keeps a
hidden sidebar out through `ZenModeController::UpdateReveal()`, as it does in compact mode.

## The address field is the address alone

In the strip the field is some 180 DIP wide, and Chromium's icons took a third of it. As in Zen,
the field shows the address and nothing else until the user reaches for it
(`zelium/address_icons.h`, patch `sidebar-toolbar`, the `address-icons` patch until 2026-12-14):

- All icons are at the field's end. The site's icon (page info) is the last one: it is laid out
  as the first trailing decoration of `LocationBarView::Layout()` and loses its separator.
- They are in sight while the pointer is over the strip, while the focus is in the field, and
  while a bubble anchored in the field is open. `StripPointerWatcher`, a pre-target handler of
  the strip, knows the first; nothing reports a bubble closing or the focus leaving an icon, so
  while either keeps the icons in sight the watcher looks again every 150 ms. A key event in the
  strip makes it look too: Tab and F6 can put the focus on a hidden icon.
- They fade (120 ms in, 180 ms out) on layers of their own and keep their bounds while hidden,
  so what anchors to one still finds it. A hidden icon takes no pointer events. The text takes
  the room of the hidden icons.
- No search icon. While the field is edited or empty (a new tab, the empty tab, text typed) the
  site's icon is the magnifier, which says nothing of a site: `LocationBarView::Layout()` hides
  it and leaves its room to the text, and it fades in again with the site's icon once the field
  shows an address. This is since 2026-12-13. The powerbar's field keeps the magnifier at its start, and
  so does a toolbar on top, whose text the icon leads: hidden there, the text would jump sideways
  as the field went from an address to a search and back, and it would no longer line up with
  the suggestions under it.
- A centered address ("Centered URL") stays in the middle of the whole field while it fits
  beside the icons, so it doesn't move as they come and go. An address too long for that is
  elided while they are in sight. A toolbar on top does the same with Chromium's icons, the
  site's at the start and the zoom and page actions at the end: centered in the room between
  them, the text moved by half the zoom's width when a page was zoomed (seen 2026-12-12).
  `CenterAddressText()` in `zelium_address_icons_layout.cc` does it for both.
- No words at the site's icon: "Not secure", "File", the product's or an extension's name
  don't fit beside an address (`LocationIconView::GetShowText()`). For a warning (security
  level `WARNING` or `DANGEROUS`) the icon alone stays in sight without the pointer.
- A page action shown as a chip, a content setting icon (the page was let or kept from doing
  something) and "clear all" keep every icon in sight: they say something the user is to see.
- The labels on these layers are drawn without subpixel rendering, as every label over a layer
  that isn't opaque is (`Label::PaintText()`, glass.md). A field that leaves the strip gets its
  icons back without layers and with subpixel text (`ResetAddressIcon()`).
- The bookmark star is gone in every layout (`BookmarkPageActionController`). Ctrl+D and the
  menus still bookmark; the bubble was anchored to the field, not to the star.

A toolbar on top and the powerbar keep Chromium's field.

Not tried: the strip on the right, RTL, touch, a permission prompt's chip.

### A click in the strip leaves the field

A left click anywhere in the strip off the address field takes the focus out of the field, as a
click on the page does: the page gets it (`StripPointerWatcher::LeaveFieldFor()` in
`address_icons.cc`, as `Powerbar::Hide()` and Escape in the field do), and the field drops its
focus ring and its selection. Until 2026-12-13 a click on the strip's empty room left the field
focused with its text selected, as Chromium leaves its omnibox focused for a click on a tab strip.

- Wherever the click is: the room that moves the window, the room around and below the tabs, a
  tab, a tile or a button. What takes the focus itself, a text field, takes it right after.
- The room that moves the window still does. On Linux a press there reaches the views like any
  other: `views::WindowEventFilterLinux` only notes where it was and asks the desktop to move the
  window once the pointer has moved a few pixels, so the press is seen and then the move starts
  (KWin and sway alike).
- A press in the field, on its icons, or a double click or a drag that selects its text, stays
  in the field.
- The field in the strip and the one in the toolbar on top alike. Not the powerbar's, which
  closes for a press outside its card by itself.

## Tab-modal dialogs are at the top of the page

`TabModalDialogHost` hangs a dialog (a page's `alert()`, "Sign in with …", HTTP authentication)
3 DIP into the toolbar's bottom edge. A toolbar in the strip ends at the window's foot, so the
dialog was below the window with one row of its pixels in sight. With the toolbar in the strip
the dialog is 8 DIP below the top of the page (patch `frame`, the `dialog-position` patch until
2026-12-14).

## Not done yet

- The WebUI omnibox popups (behind flags) still size themselves by `kLocationBarHeight`, not by
  the 32 DIP of the bar in the strip.
- An infobar keeps the toolbar colour next to the tinted surface.
- The address field doesn't grow while typing: the popup does.
