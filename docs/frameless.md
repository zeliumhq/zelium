# Compact mode

The settings call it "Compact mode" since 2026-12-13; it was "Frameless mode", Helium's name, until
the user asked for the new one ("переименуй frameless mode в compact mode"). The chip, the
"Toggle compact mode" shortcut and the accessibility toast's description say so (patch
`defaults`, the `compact-mode` patch until 2026-12-14, for Helium's strings); in the code it is the
hidden sidebar and zen mode, as before.
This page keeps its name.

## Compact mode is the hidden sidebar

Since 2026-12-12 "Compact mode" on the settings page is the hidden sidebar of Ctrl+S
([`sidebar-hide.md`](sidebar-hide.md)): its chip reads and writes `zelium.sidebar_hidden`, and
Helium's zen mode (`helium.browser.zen_mode`) is never on. The user asked for it: "а frameless
mode это разве не ctrl + s? разве это не один и тот же стейт? … глянь как он работает. может
просто миррорить ctrl + s?"

The two were nearly one state. With the toolbar in the strip both float the strip over the page,
bring it at the window's edge and open the bar with the window buttons at the top edge. What told
them apart only confused, as seen in the VM before the change:

- The chip turned the rounded frame off with "Rounded frame" still lit: the page reached the
  window's edges.
- Two more chips, "Always show the sidebar" and "Always show the top bar", came in under the
  pointer, and the setting "Show the hidden sidebar at the window's edge" went grey and on.
- Ctrl+S and the sidebar button pinned zen mode's sidebar in place of hiding it, and the pinned
  sidebar kept the page square against it. Turning compact mode off brought back what Ctrl+S had
  left before, hidden or docked.

Now:

- `HeliumLayoutStateController::IsZenModeEnabled()` answers false, so nothing of Helium's zen mode
  runs. Its pref still hides the sidebar: a profile that had zen mode on, or a sync that sets it,
  gets the sidebar hidden and the pref cleared, when a window opens and whenever the pref is set
  (`zelium::BrowserViewParts::MoveZenModeToHiddenSidebar()`).
- Helium's command for zen mode (`IDC_TOGGLE_ZEN_MODE`, "Toggle compact mode" on the shortcuts
  page) hides and shows the sidebar as Ctrl+S does.
- The settings page has the one chip. "Always show the sidebar" is the chip off. "Always show the
  top bar" had no state left to belong to and is gone with zen mode's pins, and so is
  Ctrl+Shift+L's command for it, which stays disabled. "Show the hidden sidebar at the window's
  edge" is the user's own setting again. The layout pictures draw the hidden sidebar as a card
  over the page, which keeps the rounded frame when that is on.
- Given up with zen mode: a toolbar on top that hides until the top edge, and a page without its
  rounded frame while the frame is on. With the toolbar on top a hidden sidebar leaves the bar in
  place, which is how the user had it (compact mode, "Sidebar and top toolbar" and "Always show
  the top bar").

Verified under KWin in the VM, 2026-12-12: a profile with zen mode on opened with the sidebar
hidden, the page in its rounded frame and the pref cleared; the chip hides and docks the sidebar,
and is lit and unlit as the card's sidebar button hides and docks it; no chip comes or goes; the
layout pictures draw the card over the page. Not verified: a shortcut set for "Toggle compact
mode", a sync, a policy that sets zen mode (it is left alone, so that each new window does not
hide the sidebar again).

## Hide the top bar

Patch `frame` (the `hide-top-bar` patch until 2026-12-14). "Hide the top bar" hides the bar across
the top, and the top edge of the window brings it back as the side edge brings the sidebar. Until
2026-12-17 it was the chip "Hide the top bar too", next to "Compact mode", which hid the bar with
the sidebar; now it is a setting of its own, Never, In compact mode or Always
([`sidebar-hide.md`](sidebar-hide.md), "What compact mode hides"). The user asked for it on
2026-12-12 ("да, делай тогда Hide the top bar too"),
after the chip had been explained to them: with compact mode being the hidden sidebar, nothing
was left to hide the top.

- The pref is `zelium.top_bar_hide` (`zelium::kTopBarHidePref`), a `zelium::HideMode` of the
  profile, Never by default and not synced. Until 2026-12-17 it was `zelium.hide_top_bar`, a
  boolean that did something only with the sidebar hidden. It does something only with the
  toolbar on top ([`top-bar.md`](top-bar.md)). "Only sidebar" has no bar across the top; its bar
  with the window buttons opens at the top edge anyway. The setting stays where it is in both
  layouts and is grey where it does nothing.
- `zelium::BrowserViewParts::top_bar_hidden()` is that state, worked out with the hidden
  sidebar's from the prefs alone (`UpdateSidebarHidden()`), as the toolbar may not have moved yet
  when the layout changes. The two are apart: the top bar hides over a docked sidebar, and
  BrowserView's reveal of the top chrome runs while either hides (`hides_chrome()`).
- What hides is what zen mode hid at the top, and it is driven the same way: BrowserView's top
  chrome (`zen_top_chrome_animation_`, the toolbar on top and the bookmarks bar).
  `BrowserView::IsZenModeEnabledForLayout()` and `GetTopChromeRevealRatio()` answer as in zen
  mode while the top bar hides, so the layout slides the top chrome and the card hangs from the
  window's top. The rest of zen mode stays off: the strip is the hidden sidebar's, and the page
  keeps its rounded frame (`MultiContentsView::ShouldUseRoundedFrame()` leaves zen mode's own out
  only), and the sidebar button stays (`ToolbarView::UpdateVerticalTabsCollapseButton()` hid it in
  zen mode with the strip unpinned).
- The toolbar on top slides over the page, which stays where it is, and the window buttons come
  down with it. Until 2026-12-13 the bar pushed the page down as it came, as zen mode does, and
  the frame faded its own window buttons in at their place, which Helium does in zen mode
  (`OpaqueBrowserFrameView::SetCaptionButtonsOpacity()`), not the window manager. The user asked
  for the bar not to move the page ("сделай пожалуйста так чтоб выдвигание top toolbar тоже не
  сдвигало контент") and for the buttons to come with it. `zelium::IsTopBarOverPage()`
  (`top_bar_over_page.h`) is this case: the top bar hides and the toolbar is on top. With the
  toolbar in the strip the bar at the top is the one with the window buttons, which was over the
  page already (compact-layout.md).
  - The layout gives the page the room it has with the bar hidden (`CalculateProposedLayout()`),
    and the split's inset with it. The top container gets a layer and goes above the page among
    the browser view's children, under the find bar (`BrowserViewParts::PlaceTopContainer()`),
    so it is also above the page's web contents, whose native window stacks in that order.
  - The page card keeps its place and its own rounded top, and the bar slides over it. Until
    2026-12-17 a view under the bar's lower edge (`TopBarCardTops`) painted the card's top there,
    rounded, with its outline and its shadow, so the card's corners came down with the bar. The
    user found that ugly ("чтобы этот rounded corner не двигался вместе с топ-баром, а чтоб
    топ-бар на него наезжал"), and the view is gone. A floating sidebar still moves down under
    the open bar.
  - The card is as far from the window's top as from its sides: Helium's 4 DIP strip of the top
    container above the page (`AdjustTopContainerForZenMode()`, Linux only) is not kept under this
    bar, and the page starts at the top container's top. With the strip a maximized window had
    12 DIP above the card and 8 at the sides (the user's screenshot, 2026-12-17).
  - The window buttons are in the room the toolbar leaves at its end, a child of the top
    container (`WindowControlsBar::SetOnTopBar()`), on the toolbar's background, and the frame's
    own stay hidden. They are as tall as the toolbar and as wide as the room allows, up to their
    usual width. The background's corner at the window's edge is the window's where the browser
    view reaches the window's top, as the top container's is
    (`ConfigureTopContainerBackground()`), so a window with rounded corners keeps that one.
  - Like the bar with the window buttons ([`compact-layout.md`](compact-layout.md)), the top bar
    lies over the page's column alone and stops at a side panel, whose header with its close
    button it covered until 2026-12-16. The layout takes what the side panel takes on its side,
    as it places it, off the top container's width (`side_panel_room` in
    `CalculateProposedLayout()`), as Chromium lays its toolbar out beside a side panel that is as
    tall as the toolbar. The toolbar is narrower while a side panel is open, the window buttons
    are at its end beside the side panel, and its corner there is square, the top container's
    (`ConfigureTopContainerBackground()`) and the buttons' (`UpdateTopBarCorners()`). The room
    the frame asks for at the window's corner (`trailing_exclusion` with the buttons on the right)
    comes with the top bar's end: `BrowserLayoutParams::InsetHorizontal()` takes it off with the
    side panel's width, which would let the toolbar fill the column and leave the buttons no
    room, so the layout puts it back on that side. A side panel keeps the top bar out as zen mode
    keeps its top chrome for one (`BrowserView::HasOpenBubbleFromTopContainer()`); while it slides
    out, the top edge above it doesn't bring the bar (`BrowserViewParts::RevealFromCursor()`).
    Verified on 2026-12-16 in the VM under sway with "Customize Zelium" open: the toolbar ends at
    the side panel with the window buttons, its corner there square, the side panel's header as
    it is; a click on the side panel's close button lets the top bar slide away while the side
    panel slides out, before the bar's close button gets to the resting pointer.

  Verified on 2026-12-13 in the VM under sway, toolbar on top and the sidebar hidden: in 15 frames
  of the bar opening the page's heading stays at the same height; the buttons come down with the
  toolbar on its colour; the pointer over one shows its highlight and tooltip, and a click on
  close closes the window; the chip turns the mode off and on in place; the floating sidebar opens
  over the page as before. Under nested KWin the bar opens over the page in the same way, with the
  desktop's close button alone. Not verified: a window with rounded corners, which neither sway
  nor the nested KWin gave, so the rounded corner under the buttons is not seen yet.
- `zelium::BrowserViewParts::RevealFromCursor()` reveals the top chrome at the top edge. With the
  toolbar on top it comes before the strip, as in zen mode, since its sidebar button is at the
  strip's edge; with the toolbar in the strip the strip comes first.
- Ctrl+L, the bookmark bubble of Ctrl+D and the rest that ask the toolbar on top for an anchor
  bring the bar at once and let it go when nothing holds it
  (`zelium::RevealZenModeSideChromeImmediately()`, which does that for the strip too).
- The floating card is 8 DIP from the window's top with the toolbar in the strip, under the bar
  once it is open; with the toolbar on top it moves with the bar as in zen mode.

Verified on 2026-12-12 in the VM, with the toolbar on top and with the navigation layout that was
there for a build (sidebar-hide.md): the bar hides with
the chip and opens at the top edge, the hidden sidebar keeps its button, and Ctrl+L (under sway;
keys don't reach the browser in nested KWin) brings the toolbar on top with the address selected
and lets it go when the field loses focus.

The rest of this page is zen mode as it was. Its code stays, not reached, and much of it is the
hidden sidebar's too: what keeps the strip in sight, the bar with the window buttons, the card's
shadow and width.

## Zen mode, as it was

Helium's "Frameless mode" (zen mode in the code) hides the browser's chrome until the pointer is at
a window edge. In Helium the left edge brings the tab strip as a card over the page and the top
edge brings the toolbar. With "Toolbar on top" that is what zelium does too (`top-bar.md`).
Otherwise zelium's toolbar is in the strip (`compact-layout.md`), and the rest of this page is
about that:

| Where the pointer is | What comes |
| --- | --- |
| The strip's edge of the window | the whole strip as a card over the page: first row, address field, Essentials, tabs, foot |
| The top edge | the bar with the window buttons, which also moves the window; under it the bookmarks bar, when that is on |
| Elsewhere | nothing: the page has the window, up to its edges |

"Always show the sidebar" docks the strip. "Always show the top bar" keeps the bar with the window
buttons open (and the bookmarks bar under it). The user asked for this mode on 2026-12-10
("и дальше делай frameless режим").

How it is done:

- `ShouldBeInSidebar()` and `ShouldUseSurface()` no longer leave zen mode out: the toolbar stays in
  the strip, unless the user put it on top, and the strip keeps its tinted surface. Helium already floats an expanded strip as it
  is (`BrowserView::UpdateZenModeTabStripCollapse()`).
- Two things show at the top edge, and they are driven apart. Helium's top chrome is the top
  container (`zen_top_chrome_animation_`, `reveal_top`), which with the toolbar in the strip holds
  the bookmarks bar at most. The bar with the window buttons is zelium's own
  (`window_controls.cc`), with its own timers that follow the same rule as the strip's: an edge
  shows its chrome at once, also to a pointer that leaves the window over it, and the strip goes
  1000 ms after the pointer left the window. Both come from the top edge, so they look like one.
  Since 2026-12-13 the bar goes sooner, 600 ms after the pointer left its row, out of the window
  too ([`compact-layout.md`](compact-layout.md)).
- What kept Helium's top chrome in sight keeps the strip in sight when the toolbar is in it
  (`BrowserView::UpdateZenModeReveal()`): a focused address field, the open app menu, and a bubble
  anchored in the toolbar (`zelium::BrowserViewParts::HasOpenBubbleFromToolbar()`: page info, an
  extension's popup, the profile menu). An open side panel reveals nothing: there is no toolbar
  beside it.
- A hidden strip can't anchor anything, so what is about to show at the toolbar shows the strip
  first, at once and laid out (`zelium::RevealZenModeSideChromeImmediately()`): Ctrl+L
  (`SetFocusToLocationBar()`), the app menu from the keyboard (`ShowAppMenu()`), and every bubble
  that asks the toolbar for its anchor (`ToolbarView::GetBubbleAnchor()`: the bookmark bubble of
  Ctrl+D, translate, passwords). Without this such a bubble anchored to the top container and
  opened at the window's top edge with no strip in sight. The avatar button's menu from the
  keyboard does the same (`ShowAvatarBubbleFromAvatarButton()`). If nothing came to hold the strip,
  it leaves again: after Helium's hover grace period a timer looks at the pointer, as a move of
  the pointer would. A bubble that takes longer than that to show loses the strip.
- A window that loses the activation hides its chrome, as in Helium, but not within the call
  (`BrowserView::OnWidgetActivationChanged()`): a timer of no delay does. A window that has the
  activation again by then, or gets it back, is asked where the pointer is instead: a bubble that
  closed with the pointer at rest elsewhere used to leave the strip it had kept, until the pointer
  moved. A bubble takes the activation while it is being shown, before it is visible
  (`DesktopWindowTreeHostPlatform::Show()` activates, then shows the content window), so the check
  for an open bubble missed it and the strip left under the bubble it had just opened, to come
  back with the next move of the pointer. The user saw it with the extensions button
  (2026-12-10). On Wayland every bubble of an active window does that
  (`WaylandWindow::ActivateBubble()`); both are read from the source, and the nested KWin below
  agrees. It did not show in the VM: sway's window there is not active, so nothing was
  deactivated, and nothing of this runs there.
- A pointer that leaves the window lets the chrome go after 1000 ms, as Zen does and the user
  asked for (2026-12-10); Helium waits 3000 (`kZenModeCursorExitGracePeriod`). Before this it
  could stay for good: "когда выводишь мышь за край окна через левый край, то открывается
  сайдбар, и не пропадает до тех пор, пока не зайти курсором на окно или не убрать с него
  фокус". Helium took the pointer for inside the window whenever the last place known was, and
  on Wayland a leave has no place: the last one known is where the pointer went out, the strip's
  edge, which shows the strip and stops the timer. Now the screen is asked after the event
  whether the pointer is over the window or something it owns (a bubble, a menu), as the window
  still has the pointer while the event is dispatched
  (`WaylandEventSource::OnPointerFocusChanged()`), and a pointer that left is nowhere until it
  moves in the window again (`zelium::BrowserViewParts::pointer_left_window()`,
  `GetCursorLocationInBrowserView()`). The screen is asked every time the place is wanted, not
  once at the leave: a pointer that went into a menu of the window and out of that sends this
  window nothing more, and the strip would stay when the menu closes (found in review, not
  tried in the VM). The 6 DIP outside the window's edge still count as the
  edge, as in Helium: a pointer at rest on the window's resize border keeps the strip.
- While the side panel shows "Customize Chromium", the strip stays in sight when the toolbar is
  in it (`zelium::IsCustomizingToolbar()`), so that what the panel pins and unpins is seen; the
  user asked for it (2026-12-10). `toolbar_customization.cc` watches the side panel's view and
  what it shows and has the browser view look again (`zelium::RefreshZenModeReveal()`).
- The strip comes first under the pointer (`UpdateZenModeRevealFromCursor()`). Helium gave the top
  chrome the first say, and its hover area reaches down over the strip's first row. The open bar
  with the window buttons is the exception: the strip's edge of the window does not bring the
  strip from there, or reaching for the button in the window's corner would
  (`zelium::IsOverWindowControlsBar()`).
- The window buttons are never in a floating strip, which is not the window's corner
  (`WindowControls::GetStripState()`): they are in the bar on either side. In a docked strip on
  their side they are in its first row as usual.
- The bar spans the window over a floating strip, so the layout puts the strip under the open bar
  (`browser_view_tabbed_layout_impl.cc`, where the bar is placed), as Helium puts it under its top
  container. The bar does not open while the pointer is above a strip that is out, or above the
  room between it and the window's edge: the pointer there is on its way to the strip's first row.
- The open bar stays while the pointer is on the bookmarks bar under it
  (`WindowControls::WantsBar()`), in every mode: the bar closing moved the bookmarks up from
  under the pointer.
- "Always show the top bar" (`StripState::pinned`): the bar is open without the pointer and
  nothing closes it. In a docked strip on their side the buttons are in the strip and there is no
  bar to keep.
- Helium keeps a 4 DIP strip of the top container above the page while its toolbar is hidden
  (`AdjustTopContainerForZenMode()`). With the toolbar in the tab strip there is nothing it stands
  for, and it made the page jump when the pointer reached the top edge; it is gone there, and
  under the top bar that slides over the page (above).
- `BrowserView::GetClientAreaTop()` is 0 with the toolbar in the strip. It was the toolbar's top,
  which in a floating strip is below the window's edge: the top pixels of the window buttons in
  the bar moved the window in place of pressing the button. For the same reason
  `NonClientHitTest()` leaves out the horizontal tab strip's branch then: zen mode calls that strip
  visible while the vertical one is hidden, and its first two rows of pixels at the window's top
  went to the frame.
- Helium hides the sidebar button of a floating strip (`ToolbarView::
  UpdateVerticalTabsCollapseButton()`), so the card's first row has the app menu alone at the
  window's edge. Docked, the button is back. It and Ctrl+S flip "Always show the sidebar", so the
  button unpins the sidebar here where it hides it outside compact mode. A sidebar hidden outside
  compact mode is not looked at in it, see [`sidebar-hide.md`](sidebar-hide.md).
- Compact mode with the toolbar in the strip has no rounded page card
  (`MultiContentsView::ShouldUseRoundedFrame()`), so a docked strip in compact mode has the
  page square against it. With the toolbar on top the frame is Helium's.

- The card casts a shadow on the page (`zelium/floating_strip_shadow.cc`; the user asked for it on
  2026-12-10, "добавь тень для плавающей карточки сайдбара"). Helium's strip has a
  `ShadowFrameView` that nothing turns on, and it would not do: its shadow is inside the strip's
  layer, which the strip clips to what of itself is in sight while it slides in. The shadow is a
  layer of its own in the strip's `LayerRegion::kBelow`, so it is right under the strip's layer and
  follows the strip's bounds. It is a `ui::Decoration` shadow (a nine-patch, as the shadows of
  Chromium's bubbles are) of elevation 12: the key shadow 12 DIP down and 24 wide, the ambient one
  12 wide all around at 40% of the colour, `kColorZeliumFloatingStripShadow` (black at 50% on a
  dark surface, 25% on a light one). The inside of the card is not drawn, as the card's background
  may be translucent. The hole's corners are as far along the edges as the card's squircle corners
  reach (docs/squircles.md). The shadow is whole from the card's first column in the window on, and off
  while the card is all outside it.
- The shadow's clip is its own. The layer in the strip's region is a clip layer as large as the
  browser view, which masks to its bounds, with the shadow's layer in it: on Wayland the widget
  reaches past the window's edge, into the room for the window's own shadow, and the card is 7 DIP
  from that edge while the shadow reaches 24. But a view that clips its layer to its visible
  bounds, which the floating strip does, gives that clip rect, in its own coordinates, to every
  layer in its regions (`View::UpdateLayerClipForVisibleBounds()`), and takes it away when the
  view is all in sight: right for an ink drop the size of the view, wrong for a layer that is
  elsewhere. While the card slid in, that clip cut most of the shadow away, and the whole shadow
  came at once when the card was all in the window, which is what the user saw ("тень очень
  странно резко появляется при анимации появления сайдбара", 2026-12-10). The shadow is the clip
  layer's `ui::LayerDelegate` and clears the clip rect whenever one is set. A first guess, that a
  painted layer was rastered late, was wrong: the nine-patch showed the same cut. The browser
  view's bounds are observed too, as the window may be resized with the strip keeping its bounds.

Verified in the VM (sway, Wayland, 2026-12-10), light and dark: the card on either side with its
shadow over a light and a dark page; Ctrl+L, Ctrl+D and Alt+F with the card hidden; an extension's
popup from the card's foot; the bar on the top edge, the card under the open bar, no bar from above
the card; a click on the top pixel row of the close button in the bar; "Always show the top bar"
with and without the bookmarks bar; "Always show the sidebar" and back; the docked strip collapsed
with the toolbar on the top edge (before the strip lost its collapsed form). Frame by frame, the
card sliding in and out on the right: the shadow whole (top, side, foot) from the first frame to
the last.
In a KWin nested in the VM's sway (kwin_wayland 6.3.6, started on the machine itself, as it is not
in gui's image; 2026-12-10), where the window is active: before the fix a click on the extensions
button sent the card away under the opening menu, and the next move of the pointer brought it
back. After it the card stays through the click, frame by frame, and with the pointer moved away
over the page; so with the profile menu and the page info bubble. A click on the page closes the
bubble, and the card leaves with the pointer at rest. Not verified there: anything from the
keyboard (Ctrl+D, Ctrl+L: the keys did not reach the browser through the nested compositor), a
window that loses the activation to another window, X11.

Also there, with a window of 868x658 that leaves room around it on the screen: a pointer taken out
over the left edge shows the card, which is there 0.3 s and 0.8 s later and gone after 1.5 s.
With "Customize Chromium" open the card stays with the pointer over the page, and it leaves once
the panel is closed. A pointer flicked out over the top edge (steps of 120 DIP, none of them in
the band) opens the bar with the window buttons, which is there 0.75 s later and gone after
1.65 s; so does a flick at 45° at the top right corner, which leaves over the right edge 46 DIP
below it, and the bar stays with the pointer back on the close button. A pointer that drifts in
the middle of the window and is gone (4 DIP steps), and one that leaves over the right edge
halfway down, open nothing. Not verified there: a pointer that goes into a bubble or a menu of
the window, a switch from one side panel to another, the strip on the right, window buttons on
the left, RTL, the bookmarks bar's part of the top chrome, a real mouse (the pointer was set by
`swaymsg`, one event a step).
Not verified: that the shadow stays inside the window where the widget is larger than it (sway
gives the window no room for a shadow of its own; KWin does), maximized windows, RTL, window
buttons on the left, fullscreen, drags of tabs out of the card.

The address field floats in the middle of the window for a new tab, see powerbar.md; for the
tab's own address it is edited in the strip. A bubble that doesn't take the focus and isn't
asked for at the toolbar (a toast) doesn't show the strip.

The floating strip's content is 6 DIP from both of its sides. Docked, the strip keeps 2 DIP more
at the window's edge, so its content is as far from that edge as the page card is from the
strip (`GetStripRoomAtWindowEdge()`); in the floating card that read as a lopsided margin, which
the user pointed out on 2026-12-10, and the card has no window edge beside it. A pinned sidebar
is a column of the window and keeps the room. Measured under KWin in the VM: 6 and 6.

The card is resized at its inner edge as the docked strip is (`ShouldShowResizeArea()` let no
floating strip be resized; the one that only expands while hovered still isn't). The width is the
strip's one width: the card keeps it when it comes back and when the sidebar is pinned. Two
things differ from the docked strip:

- The card stays while its edge is dragged (`UpdateZenModeReveal()` asks the strip's state
  for `IsResizing()`). The pointer is ahead of the edge once the width has reached its limit, or
  out of the window, and neither is over the card.
- Dragged below its least width (160) the card stops there. So does the docked strip, which
  has no collapsed form to snap to ([`sidebar-hide.md`](sidebar-hide.md)).

Tried in the VM under sway with a virtual pointer: the card's edge follows the pointer, stops at
the width of 400 with the pointer 190 DIP ahead and at 160 with the pointer inside the card,
keeps the width it has when the button is let go, hides 1 s later and comes back that wide. `swaymsg seat cursor set` doesn't tell the program where
the pointer is while a button is held; `igui drag` and `gui-pointer` do. Not tried: the strip on
the right, RTL, a touch drag, the arrow keys on the focused resize area.
