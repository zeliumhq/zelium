# Fullscreen

Patch `frame` (the `fullscreen-sidebar` patch until 2026-12-14), code in
`chrome/browser/ui/views/frame/zelium/fullscreen.{h,cc}`.

A window with the sidebar stays as it is in fullscreen (F11): the sidebar, the toolbar, the
bookmarks bar and the workspaces stay where they were, and the page keeps its rounded frame. The
one thing fullscreen changes is that compact mode (the hidden sidebar) drops the rounded frame
there, so the page fills the screen and the sidebar comes over it from the edge. Helium hid all
of the browser's chrome in any fullscreen, the sidebar with it (seen 2026-12-13).

A page's own fullscreen (a video's, the Fullscreen API's) and an extension's still hide
everything, from a window that is fullscreen already too: entering it in an F11 window hides the
chrome, and leaving it brings it back.

In compact mode a page that leaves its fullscreen gives the window back with the sidebar hidden
at once. Until 2026-12-15 the docked sidebar showed at the window's edge and slid out of the
window over 260 ms every time, as a YouTube video left fullscreen: reproduced with "Only sidebar"
and `requestFullscreen()` / `exitFullscreen()`.

## How

Chromium has the switch already, for Mac's "Always Show Toolbar in Full Screen":
`BrowserFrameView::ShouldHideTopUIInFullscreen()`, which Mac's frame answers with its toolbar
style and every other frame with true. Through
`BrowserWindowFullscreenController::ShouldHideUIForFullscreen()` it decides
`WindowFeatureController::IsFullscreen()`, and with it whether the tab strip, the toolbar and the
location bar are supported, the bookmarks bar's state, the commands that focus the toolbar and
the button that comes at the screen's top to leave fullscreen (`FullscreenControlHost`), which a
window that keeps its toolbar doesn't need.

- `BrowserFrameView::ShouldHideTopUIInFullscreen()` asks `zelium::ShouldHideTopUIInFullscreen()`:
  true without the sidebar layout (a popup, an app, Helium's toolbar tab strip) and in a page's or
  an extension's fullscreen, as Mac's `fullscreen_utils::IsInContentFullscreen()` has it, false
  otherwise. It reads the sidebar layout from `VerticalTabStripStateController` and the browser's
  type, not from `BrowserView::ShouldDrawVerticalTabStrip()`, which asks the window's features and
  so this function again: that would recurse.
- `BrowserViewLayoutDelegateImpl::GetBrowserWindowState()` reports a fullscreen window that keeps
  its top UI as maximized, so the tabbed layout makes no fullscreen case of it (separators, the
  strip's top corner, a split's top inset, the top container's background). Mac's own state for
  its toolbar comes first with the toolbar on top.
- `MultiContentsView::ShouldUseRoundedFrame()` drops the frame in fullscreen only when
  `zelium::DropsRoundedFrameInFullscreen()` says so: with the top UI hidden, and in compact mode
  (`zelium::IsSidebarHidden()`), which turns the frame off and on as the sidebar is hidden and put
  back in fullscreen (`BrowserViewParts::UpdateSidebarHidden()` updates the page's border).
- A page that enters or leaves its fullscreen in a window that is fullscreen already changes no
  window state: `ExclusiveAccessContextImpl::UpdateUIForTabFullscreen()` refreshes the sidebar
  and the toolbar's place (`ZenModeController::UpdateState()`, which zelium's sidebar parts
  hook; Helium's zen mode itself is never on, see [`frameless.md`](frameless.md)), the page's frame
  (`MultiContentsView::OnFullscreenStateChanged()`), and the bookmarks bar and the commands
  (`FullscreenController::FullscreenTopUIStateChanged()`), as Mac's frame does for its toolbar
  style. `FullscreenController` calls it after it set the tab that has the fullscreen, and after
  it let go of it when the page leaves.
- A page's fullscreen draws no strip, so `BrowserViewParts::UpdateSidebarHidden()` finds the
  sidebar not hidden there, and finds it hidden again when the page leaves. That looked like
  Ctrl+S on a docked sidebar, which slides out of the window first
  ([`sidebar-hide.md`](sidebar-hide.md)). The slide is only for a strip that was drawn the last
  time it looked (`strip_drawn_`), so the one coming back from the page's fullscreen is hidden at
  once.

What stays fullscreen's: no window buttons (`FrameDrawsTitleBar()` in `window_controls.cc`; macOS
is below), and the toolbar's outermost buttons reach the screen's edges as in a maximized window. The cards keep
the radius the Corner Radius setting gives them in a window (`window_corners.h`): until 2026-12-14
a fullscreen window, like a maximized one, held them at Helium's 10 DIP at most, so F11 changed
their corners. The page keeps its 8 DIP card room from the screen's
edges, as from a maximized window's.

On macOS Helium puts window buttons of its own into the toolbar of a fullscreen window. They are in
the first row of a docked sidebar on their side, or in the toolbar on top, level with its buttons.
With the sidebar hidden or on the other side there is no place for them, and AppKit shows the
window's own with the menu bar (`ShowsFrameButtonsInFullscreen()`).

## Not done

- In a page's fullscreen the toolbar leaves the strip for the top container, as it did in every
  fullscreen before (`ShouldBeInSidebar()` goes by `ShouldDrawVerticalTabStrip()`), and comes back
  as the page leaves it.
- Not verified on a build yet.
