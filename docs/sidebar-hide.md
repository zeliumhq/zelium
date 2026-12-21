# Hidden sidebar

Patch `frame` (the `sidebar-hide` patch until 2026-12-14),
`chrome/browser/ui/views/frame/zelium/sidebar_hide.h`.

zelium has two layouts, and both have the sidebar: the toolbar in the strip ("only sidebar", the
default, [`compact-layout.md`](compact-layout.md)), or the toolbar in a bar across the top of the
window ("sidebar and top toolbar", `zelium.toolbar_on_top`, [`top-bar.md`](top-bar.md)). Helium's
Classic, Compact and Dynamic layouts are gone, and so is the collapsed strip, the rail of icons.
What collapsed the strip hides the sidebar now: the page takes its room, and the strip comes over
the page when it is wanted.

It follows Zen's layout picker, which has those two cards, since 2026-12-11. Once the rail is
gone Ctrl+S hides the whole sidebar, as in Arc and Zen: the sidebar goes, the page takes the full
width, the sidebar slides out over the page at the window's edge, and Ctrl+S again puts it back.

## Only sidebar layouts

- `HeliumLayoutStateController::GetBrowserLayout()` answers Vertical whatever
  `helium.browser.layout` holds, and everything that asks Helium for the layout goes through it.
  `VerticalTabStripStateControllerImpl` read the pref itself and takes the strip for vertical
  now. `SetVerticalTabsEnabled(false)` does nothing.
- A profile that had another layout gets Vertical written to the pref when a window opens, and
  `SetBrowserLayout()` writes Vertical whatever it is asked for. The browser doesn't need that.
  The settings page reads the pref itself.
- The tab strip's and the toolbar's context menu had Helium's "Browser layout" submenu with the
  four layouts and "Tabs on right side". The four are gone, and "Tabs on right side" is an entry
  of the menu itself.
- The four "Switch to … layout" commands are no longer offered on the shortcuts page. A shortcut
  a profile already has for one does nothing that shows.
- Ctrl+S and its name on the shortcuts page depended on the layout pref. They depend on
  `helium.settings.behavior.vertical_collapse_shortcut` alone: with it off, Ctrl+S saves the
  page.
- The picker in the settings is the settings page's ([`webui-design.md`](webui-design.md)): two
  cards for `zelium.toolbar_on_top`. A third, "Sidebar and navigation bar", with back, forward and
  reload in a bar above the page (`zelium.navigation_on_top`), was there for one build on
  2026-12-12: it came of a misunderstanding. What was wanted was the window buttons in a bar
  over the page, which the bar that slides in at the top edge is, with the "Window controls"
  chip ([`compact-layout.md`](compact-layout.md)). The pref is no longer registered.

## Hidden, not collapsed

`zelium.sidebar_hidden` is a boolean pref of the profile, off by default and not synced: compact
mode. It holds for every window of the profile and over a restart. Ctrl+S, the sidebar button (in
the strip's first row, or at the start of the bar on top) and the commands "Toggle vertical tabs"
and "Toggle compact mode" flip it, all through `chrome::ToggleCollapseVerticalTabs()`, which calls
`zelium::ToggleSidebar()`. The "Compact mode" row of the settings page is the pref itself
([`frameless.md`](frameless.md)). Whether compact mode hides the sidebar, the top bar or both is
for two other settings ("What compact mode hides", below); by default it hides the sidebar alone.

A hidden strip has no width in the window. The page, the bookmarks bar and a bar on top span the
window. The strip is still there: it floats over the page as a card, as far from the window's
edges as the page card (7 DIP; Helium's 8 without the rounded frame), with the shadow of compact mode's card, and slides in from its edge of the window in
200 ms.

| What | Brings the hidden strip |
| --- | --- |
| The pointer on the strip's edge of the window (6 DIP, and the window's border) | yes, at once, with "expand on hover" on (`vertical_tabs.expand_on_hover`, on by default) |
| The same with "expand on hover" off | no |
| The pointer at that edge on a bar across the top (the toolbar on top, the bookmarks bar, the open bar with the window buttons) | no: the bar's own buttons are at that edge |
| Ctrl+L, or anything else that focuses the address field | yes, when the toolbar is in the strip. It stays while the field has the focus |
| A bubble that asks the toolbar for its anchor (Ctrl+D, translate, passwords), the app menu and the profile menu from the keyboard | yes, when the toolbar is in the strip. It stays while the bubble or the menu is open |
| "Customize Chromium" in the side panel | yes, when the toolbar is in the strip |
| The sidebar's own menu, a right click on its empty room ([`menus.md`](menus.md)) | it stays while the menu is open |
| Ctrl+T | no: the powerbar opens in the middle of the window ([`powerbar.md`](powerbar.md)) |
| Ctrl+S, the sidebar button | the strip comes back docked |

The card leaves 150 ms after the pointer left it, 1000 ms after the pointer left the window, and
when the window loses the activation, unless one of the rows above keeps it. With the toolbar on
top the card holds the tabs alone and hangs under the bar, and only the edge, Ctrl+S and the
button bring it.

- The window buttons are never in a floating strip. With the toolbar in the strip they are in the
  bar that opens above the page at the window's top edge, on either side
  ([`compact-layout.md`](compact-layout.md)). With the toolbar on top they are in that bar.
- The sidebar button is in the card's first row and docks the strip. Its tooltip is Chromium's
  "Expand tabs" there and "Collapse tabs" on a docked strip: zelium's own strings have no
  translations, and these have.
- Hiding the sidebar with the focus in the strip's address field gives the page the focus. The
  field would keep the card out, and on a new tab the focus is there before the user did
  anything.
- A link that opens a tab while the strip is out of sight shows Helium's "new tab" toast, as in
  compact mode.
- The card is resized at its inner edge and keeps the strip's one width.

## How it is done

Helium's zen mode ("Frameless mode" in Helium) already floats the strip over the page, slides it in
from the window's edge and takes it away again ([`frameless.md`](frameless.md)), and zelium already
keeps that strip out for the focus in the address field, for bubbles and for the app menu. A hidden
sidebar is the same strip without the rest of zen mode. So there is no second mechanism:

- `zelium::BrowserViewParts` keeps `sidebar_hidden_`: the pref is set, the window draws a
  vertical strip and zen mode is off. `UpdateSidebarHidden()` works it out when the pref changes
  and from `ZenModeController::UpdateState()`, which runs for zen mode, fullscreen and a new
  window. When it changed, the strip's reveal animation is set to 0 (or left alone with the
  pointer on the strip) or to 1, and the toolbar, the window buttons and the layout follow.
- Where `ZenModeController` asks `enabled_` before it shows or hides the side chrome, it asks
  for either: the event monitor, `UpdateRevealFromCursor()`, `UpdateReveal()`,
  `GetSideChromeRevealRatio()`, the focus and activation observers, `AppMenuShown()`,
  `SetFocusToLocationBar()` and `RevealZenModeSideChromeImmediately()`. Outside zen mode the top
  chrome is always revealed and takes no precedence over the strip.
- The browser's layout floats the strip when zen mode does or the sidebar is hidden
  (`GetZenModeLayoutState()`), which gives the card its bounds, its style and its shadow, keeps
  the page from making room for it and puts it under a bar on top. With the toolbar in the strip
  and zen mode off the card is as far from the top as from the sides: Helium's smaller distance
  is for a card under a toolbar.
- Hiding and putting back slide, as a side panel does (`ACCEL_45_DECEL_88`, matching
  `SidePanelAnimations` under `kContinuousFrameResize`, driven at the compositor's frame rate via
  `BrowserAnimationController` and `zelium::ZeliumSidebarAnimations` instead of a bare 60 Hz
  `gfx::SlideAnimation`), since 2026-12-13. It takes 260 ms
  (`ZeliumSidebarAnimations::kSlideDurationMs`), a quarter less than the side panel's 350, which it
  had at first: the same day the sidebar's opening and closing were made 25 % faster, while the card
  that compact mode and a hidden sidebar bring out over the page under the pointer keeps its pace:
  that reveal is Helium's `kRevealAnimationDuration`, 200 ms, in `zen_mode_controller.cc`, and
  unchanged. `ZeliumSidebarAnimations::kSidebarDock` carries `kStripReveal` and `kPageRoom` with
  `Transition::kStartAtOldValue`, and `zelium::GetSidebarDockMotion()` feeds them to the layout
  (along with `MultiContentsView::SetIsAnimatingContent()` and animated width for `bookmark_bar` /
  `top_container_separator`). Hiding, the docked strip slides out of the window's edge (clipped to
  `BrowserView` via `VerticalTabStripRegionView`'s permanent `SetClipLayerToVisibleBounds(true)` so
  nothing leaks into KDE/CSD shadow bands), the page inset beside the strip eases continuously from
  1 DIP to 7 DIP (`UpdatePageInsetsBesideStrip()`), and once out a posted `UpdateSidebarHidden()`
  marks the sidebar hidden while suppressing immediate re-reveal under the pointer that clicked the
  toggle button until the pointer leaves the former strip area or the window. Putting back from a
  revealed floating card morphs bounds, corner radius, shadow opacity, page-side inset, and top
  padding smoothly from the card (`GetSidebarCardMorph()` / `GetSidebarCardLook()`) into the docked
  column without a frame-0 jump. Reversing mid-slide transitions smoothly from the current values.
  How the page beside the slide is resized is in "The page while side chrome slides" below.
  No slide for a hidden window, in zen mode, with animations turned off, or when the top bar hides
  or comes back with the sidebar. No slide either for a strip the window did not draw the last time
  `UpdateSidebarHidden()` looked (`BrowserViewParts::strip_drawn_`), as when a page leaves its
  fullscreen: the page's fullscreen draws no strip, so the sidebar is not hidden there, and when the
  strip comes back it is hidden at once, without a docked sidebar sliding out of the window first
  ([`fullscreen.md`](fullscreen.md)). BrowserView's destructor clears the slide (`StopDockSlide()`).
- `zelium::IsSidebarFloating()` is the one question for what differs between a docked strip and
  a card: the window buttons (`window_controls.cc`), the strip's room at the window's edge
  (`sidebar_surface.cc`), the button's tooltip.
- A strip that is all out of the window keeps bounds next to the window's edge, and Helium counts
  8 DIP around the strip as the strip. In compact mode that only widens the edge. With "expand
  on hover" off it would bring the strip anyway, so outside zen mode the strip's bounds count
  only while some of it is in sight.

## The page while side chrome slides

Chromium on Linux and Windows gives the page a new width in every frame of a side panel's slide
(`browser_animations::PanelAnimationType::kContinuousFrameResize`, which Helium's
`disable-side-panel-flyover.patch` sets on every platform), and the sidebar's slide did the same.
A page whose renderer takes longer than a frame to lay itself out at a new width falls behind: it
is laid out again for widths that are already gone, the slide stutters, and the edge the chrome
leaves shows the page's background until the renderer catches up. Heavy pages and a laptop that
saves power show it most.

Since 2026-12-21 the page gets fewer widths, beside the sidebar's slide and a side panel's alike
(`zelium/page_pacer.{h,cc}`). In between it is laid out wider than its room and cut to it, with
the clip Chromium has for `kClipAndSingleReflow` (`ContentsContainerView::SetTargetContentBounds()`),
which `MultiContentsView::BeforeApplyLayout()` now takes from `zelium::PaceSlidingPage()` while
that type is not in force. The type stays as Helium has it: it also picks the side panel's curve
and durations.

- The browser's layout tells `zelium::UpdatePageSlide()` what slides: the width the page leaves
  the docked sidebar as `GetSidebarDockMotion()` moves it, and the side panel's room with the
  padding around it and whether the panel is closing.
- Narrowing or widening, the page gets a new width only once its renderer has answered the one
  before:
  `content::RenderWidgetHostObserver::RenderWidgetHostDidUpdateVisualProperties()`, which comes
  after the renderer has laid the page out at that width and committed it. So a new width never
  goes out while one is on its way, and a fast renderer follows the room every frame or two. One
  that takes longer than `GetResizeBudget()` (two and a half frames of the display, and no less
  than 25 ms) for a width is held for the rest of the slide. A tab switched to mid-slide starts
  over with its own renderer.
- The page keeps what its renderer showed for the next slide: the time it took to answer its last
  width, on its `WebContents` with the renderer it was measured on (`RendererPace`), so a
  navigation that brings another renderer starts over. A page held in one slide is held from the
  first frame of the next one. Before, a heavy page got a width a few pixels off its own in the
  first frames of every slide in which the sidebar came back, laid itself out at that width for
  as long as the whole slide takes, while the slide ran, and then again at the end. Now it is
  laid out once, as the slide ends. A slide that leaves gives it the width it ends with at once
  and measures it again, so a page that got light, as one that finished loading, is followed
  again from its next slide. A fast page starts with the time its renderer took, for the lead of
  its first width. `--disable-features=ZeliumRememberRendererPace` measures every slide afresh.
- While something comes and the page narrows, each new width is its room's. Held, the page keeps
  its width, cut as the room narrows, and is laid out once more as the slide ends.
- While everything that slides leaves and the page widens, each new width is the one the room
  will have while the renderer's frame for it is on screen: the room's speed, and how that speed
  changes, over the time the renderer took to answer the last width (a frame before its first
  answer) and two frames more. So the page covers its room until the next width comes, and its
  left edge stays at the room's: a page centred in its room glides with the chrome, slightly
  ahead of it while the room grows fastest. The widths go no further than the one the page ends
  with: its room, the room of what leaves, and what the page card's insets gain once nothing is
  attached on that side (`zelium::GetPageWidthGainedWithout()`, from what
  `UpdatePageInsetsBesideStrip()` was given). A page without a card (`helium.browser.rounded_frame`
  off) gains Chromium's 1 DIP separator on that side instead. Until 2026-12-21 that DIP was left
  out, so the page got a width one DIP short of its end and was laid out once more as the slide
  ended. Panes of a split share the gain as they share the
  width, which can be a pixel off: such a pane is laid out once more at the end. Held, the page
  gets that end width at once and no other. It can't keep its width as it can while narrowing:
  the room outgrows it within a frame or two, and a page never narrower than its room would then
  get each of the room's widths.
- As pacing first came in (2026-12-21), a widening page was laid out at its end width in the
  first frame, wider than its room by all the room the chrome was about to leave. A fast renderer
  drew that width a frame or two later, and a page centred in its room, as `example.com` or
  GitHub, jumped away from the chrome by half the chrome's width before the chrome had moved,
  then slid back with it.
- What the page has beyond its room is on its right in the window, in a right-to-left language
  too: the frames its renderer drew for an earlier width start at the page's left edge, which
  stays at the room's. A panel or sidebar coming from the left pushes the page; one from the right
  covers it. Where the room grows faster than the renderer's frames come, the page shows its own
  background at its right edge (the gutter Chromium draws past a frame drawn for a narrower page)
  until the next frame arrives, and a held page that widens shows it until its one frame at the
  end width arrives.
- Turned round mid-slide (`Transition::kStartAtOldValue`), the page goes on from the width it has
  and from rest: the speed the room shrank at doesn't count towards how fast it grows. A held page
  stays held.
- The page card's corners follow the cut. cc puts circular corners on a layer's clip rect, and the
  squircle mask draws its shape there too (`views::SquircleMask`, [`squircles.md`](squircles.md)),
  repainted as `ContentsContainerView::UpdateContentsClip()` changes the clip.
- Where the sidebar does not slide (above), and where a side panel opens or closes without its
  animation, the layout reports nothing sliding and the page is laid out in its room as before.

Run under sway at 1440x900, scale 1.25, 60 Hz, on 2026-12-21, with a page of 1500 justified
cards and a table that takes 80 to 140 ms to lay out, the sidebar hidden and put back three
times with Ctrl+S, with and without the page card:

- Put back, with `ZeliumRememberRendererPace` off: two layouts per slide, one for a width 3 px
  off the page's own in the slide's first frames and one as it ends, and frames of the browser
  28 to 31 ms apart while the first ran. On: one layout as the slide ends, from the first time
  the sidebar comes back, and no frame further apart than 17 ms.
- Hidden: two layouts per slide with it off. On, two in the first slide, which measures the
  renderer, and one from the second, at the width the page ends with. Without the card that
  width was one DIP short before the separator was counted, and the page was laid out a third
  time as the slide ended.
- Frames of the browser stay 16 ms apart through every slide but for one 21 to 29 ms gap at a
  resize. The headless output leaves gaps that long without any resize too.

Not seen run: either slide with power saving, a split, a side panel on the left, the sidebar on
the right, RTL. These were read in the code only.

## The strip never collapses

`VerticalTabStripStateControllerImpl` drops every request to collapse (`RequestCollapse(true)`,
`SetCollapsed(true)`), also the state of a window restored from a session and the profile's
`vertical_tabs.collapsed_state`: a window that was a rail comes back docked. Chromium's and
Helium's code for the collapsed strip stays in place and is not reached: the icon-only tabs,
"expand on hover" of a collapsed strip, the collapse animation. zelium's own went: the rail's
column and two-row foot in `sidebar_toolbar.cc`, and the focus in the address field opening a
rail (`IsAddressFocusedInStrip()`, patch `rail`, which this patch took back until the series dropped it on 2026-12-12).

A drag of the strip's inner edge stops at the least width, 160 DIP. It used to collapse the strip
below 101.

`vertical_tabs.expand_on_hover` keeps its name and its setting. It used to open a rail to the
pointer and now decides whether the window's edge brings a hidden sidebar.

## Compact mode

Since 2026-12-12 "Compact mode" on the settings page is this state: its switch is
`zelium.sidebar_hidden`, and Helium's zen mode is never on ([`frameless.md`](frameless.md)).

### What compact mode hides

Since 2026-12-17 the sidebar and the top bar each have a setting under "Compact mode": "Hide the
sidebar" and "Hide the top bar", each Never, In compact mode or Always, so that a sidebar can stay
while the top bar hides.

- The prefs are `zelium.sidebar_hide` and `zelium.top_bar_hide` (`kSidebarHidePref`,
  `kTopBarHidePref` in `sidebar_hide.h`), integers of the profile with the values of
  `zelium::HideMode`: 0 never, 1 in compact mode, 2 always. The sidebar's is 1 by default, so
  compact mode does what it did; the top bar's is 0. Not synced.
- `zelium.sidebar_hidden` stays compact mode itself: Ctrl+S, the sidebar button and the
  sidebar's menu turn it on and off. `UpdateSidebarHidden()` works out each part from its
  setting and compact mode (`IsHiddenBy()`), so "Always" hides a part with compact mode off and
  "Never" keeps it with compact mode on. The top bar hides only in the layout that has one.
- Ctrl+S doesn't turn compact mode on while neither part is set to "In compact mode"
  (`ToggleSidebar()`), and the settings page greys "Compact mode" then; both still turn it off. The sidebar button and the "Hide sidebar" entry of
  the sidebar's menu are there only while the sidebar is set to "In compact mode"
  (`CompactModeHidesSidebar()`): with "Never" or "Always" they would do nothing to it.
- A docked sidebar under a hidden top bar stays where it is while the bar slides over the page,
  and doesn't float: `IsSidebarFloating()` and the layout's `floating_vertical_tab_strip` ask for
  zen mode or the hidden sidebar, not for the top bar.
- "Hide the top bar too" (`zelium.hide_top_bar`, a boolean, [`frameless.md`](frameless.md)) is
  read once: a profile that had it on gets the top bar "In compact mode", and the old pref is
  cleared (`BrowserViewParts::MoveHideTopBarToTopBarHide()`).
Before, zen mode had a hidden sidebar of its own: docked with "Always show the sidebar"
(`helium.browser.zen_mode_sidebar_pinned`) and floating without it, with Ctrl+S flipping that pin,
the page without its rounded frame, and `zelium.sidebar_hidden` not looked at.

## Verified

A build compiled and linked with this patch. The build ran in a headless
sway (1400x900, Wayland, GPU), with a profile of its own, through `steam-run`, on 2026-12-11. The
pointer was set by `swaymsg`, the keys came from `wtype`. Seen there:

- A new profile opens in the sidebar layout with the toolbar in the strip.
- Ctrl+S hides the strip and the page takes the window's width. Ctrl+S again docks it.
- With the strip hidden, the pointer at the window's left edge brings the strip as a card 8 DIP
  from the window's edges, with its shadow and the sidebar button in its first row. It leaves
  once the pointer is back over the page.
- The pref holds over a restart: the window came back with the strip hidden.
- With `zelium.toolbar_on_top` on, Ctrl+S hides the tabs alone. The bar stays across the window
  with the close button at its end, the card hangs under the bar, and Ctrl+S docks the strip
  again.
- With the card brought out by the pointer, Ctrl+L puts the focus in its address field and typing
  lands there.

Not as written above, in that session:

- Ctrl+L with the strip out of sight did not bring it. The card started to come and went again,
  and what was typed next did not reach the field.
- With the card out, Ctrl+L and some typing in the field, the card left once the pointer went
  back over the page, and the field showed the page's address again.
- Ctrl+T opened no powerbar, also with the strip docked.
- After a restart with the strip hidden, the "Restore pages?" bubble of a crashed session stood
  at the window's top right corner and did not bring the strip. With the toolbar on top it was
  at the app menu. Why was not looked at: the bubble shows while the window opens.

Zen mode in the same session (`helium.browser.zen_mode` set in the profile) did the same for
the first two, so this is not the hidden sidebar's own: the code path is shared. Whether it is
this headless sway (the window there may not be active, see frameless.md) or a fault of the build
was not found. On a desktop where the window is active it needs looking at again.

Not seen run: bubbles of the toolbar with the strip hidden (Ctrl+D, the app menu from the keyboard,
the profile menu), the window buttons in the bar that opens above the page (sway asks for none),
"expand on hover" off, the strip on the right, the toast for a link opened in a new tab, a profile
that had Classic, Compact or Dynamic, the context menu of the tab strip and the shortcuts page,
RTL, X11. These were read in the code only.

## Not done

- The Essentials grid and the tree keep their code for an icon-only strip
  (`essentials_grid.cc`, `essentials_tile.cc`, the tree's "no indentation unless expanded"),
  which nothing asks for any more.
- A side panel on the strip's side takes the corner radius of a panel beside a docked strip while
  the sidebar is hidden (`side_panel.cc` asks about zen mode only).
- Bubbles of toolbar buttons that do not ask the toolbar for their anchor, such as a finished
  download's, were not looked at with the strip hidden. They behave as in compact mode.
