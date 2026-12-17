# Hidden sidebar

Patch `frame` (the `sidebar-hide` patch until 2026-12-14),
`chrome/browser/ui/views/frame/zelium/sidebar_hide.h`.

zelium has two layouts, and both have the sidebar: the toolbar in the strip ("only sidebar", the
default, [`compact-layout.md`](compact-layout.md)), or the toolbar in a bar across the top of the
window ("sidebar and top toolbar", `zelium.toolbar_on_top`, [`top-bar.md`](top-bar.md)). Helium's
Classic, Compact and Dynamic layouts are gone, and so is the collapsed strip, the rail of icons.
What collapsed the strip hides the sidebar now: the page takes its room, and the strip comes over
the page when it is wanted.

The user asked for it on 2026-12-11 with a screenshot of Zen's layout picker, which has those
two cards ("а ещё убираем компактный лейаут в режиме сайдбара, и все остальные дефолтные лейауты
кроме сайдбарных. только эти два оставляем. и на ctrl s теперь не сворачивается в компактный
режим"), and said what Ctrl+S does once the rail is gone: "Прячет сайдбар целиком. Как в Arc и
Zen: сайдбар исчезает, страница на всю ширину, у края окна он выезжает поверх страницы.
Повторный Ctrl+S возвращает его на место."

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
  2026-12-12: it came of a misunderstanding. The user had asked for the window buttons in a bar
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
  and from `BrowserView::UpdateZenModeState()`, which runs for zen mode, fullscreen and a new
  window. When it changed, the strip's reveal animation is set to 0 (or left alone with the
  pointer on the strip) or to 1, and the toolbar, the window buttons and the layout follow.
- Where `BrowserView` asked `zen_mode_enabled_` before it showed or hid the side chrome, it asks
  for either: the event monitor, `UpdateZenModeRevealFromCursor()`, `UpdateZenModeReveal()`,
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
  `gfx::SlideAnimation`); the user asked for it on 2026-12-13 ("сделай пожалуйста анимацию compact
  mode? вот чтоб была как анимация, когда сайдбар от экстеншена справа из экрана вылезает или
  закрывается"). It takes 260 ms (`ZeliumSidebarAnimations::kSlideDurationMs`), a quarter less
  than the side panel's 350, which it had at first: the user asked the same day for the sidebar's
  opening and closing to be 25 % faster ("ускорить глобальную анимацию открытия сайдбара на
  25%"), and for the card that compact mode and a hidden sidebar bring out over the page under the
  pointer to keep its pace ("для выезда плавующей карточки compact mode не ускоряй"): that reveal
  is Helium's `kZenModeRevealAnimationDuration`, 200 ms, in `browser_view.cc`, and unchanged.
  `ZeliumSidebarAnimations::kSidebarDock` carries `kStripReveal` and `kPageRoom` with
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
  No slide for a hidden window, in zen mode, with animations turned off, or when the top bar hides or
  comes back with the sidebar. No slide either for a strip the window did not draw the last time
  `UpdateSidebarHidden()` looked (`BrowserViewParts::strip_drawn_`), as when a page leaves its
  fullscreen: the page's fullscreen draws no strip, so the sidebar is not hidden there, and when
  the strip comes back it is hidden at once, without a docked sidebar sliding out of the window
  first ([`fullscreen.md`](fullscreen.md)). BrowserView's destructor clears the slide
  (`StopDockSlide()`).
- `zelium::IsSidebarFloating()` is the one question for what differs between a docked strip and
  a card: the window buttons (`window_controls.cc`), the strip's room at the window's edge
  (`sidebar_surface.cc`), the button's tooltip.
- A strip that is all out of the window keeps bounds next to the window's edge, and Helium counts
  8 DIP around the strip as the strip. In compact mode that only widens the edge. With "expand
  on hover" off it would bring the strip anyway, so outside zen mode the strip's bounds count
  only while some of it is in sight.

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
sidebar" and "Hide the top bar", each Never, In compact mode or Always. The user asked for it
after wanting a sidebar that stays and a top bar that hides ("у меня есть идея разделить, в
принципе, компакт мод на отдельные дропдауны для сайд-бара и топ-бара, чтобы можно было выбирать:
1. не скрывать 2. скрывать в compact mode 3. скрывать всегда").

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

Build 8 of the queue compiled and linked with this patch. The packed build ran on the owner's
desktop in a headless sway of `gui`'s (1400x900, Wayland, GPU), with a profile of its own, through
`steam-run`, on 2026-12-11. The pointer was set by `swaymsg`, the keys came from `wtype`. Seen
there:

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
