// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_FULLSCREEN_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_FULLSCREEN_H_

class BrowserView;

// zelium: a window with the sidebar layout stays as it is in fullscreen
// (F11): the sidebar, the toolbar and the bookmarks bar stay where they were,
// laid out as in a maximized window, and the page keeps its rounded frame but
// in compact mode (a hidden sidebar). Only a page's own fullscreen (a video's,
// the Fullscreen API's) and an extension's hide them, as Mac's "Always Show
// Toolbar in Full Screen" does. Helium hid everything in any fullscreen, and
// the sidebar with it ("сайдбар в фуллскрине не работает вообще. оно в
// принципе не должно никак менять лейаут кроме отключения rounded frame если
// включен compact mode", the user, 2026-12-13). See docs/fullscreen.md.
namespace zelium {

// Whether `browser_view`'s window hides its top UI, the tab strip, the
// toolbar and the bookmarks bar, while it is fullscreen; what
// BrowserFrameView::ShouldHideTopUIInFullscreen() answers on Linux, and so
// BrowserWindowFullscreenController::ShouldHideUIForFullscreen() and with it
// WindowFeatureController::IsFullscreen(). True in a page's or an extension's
// fullscreen, and in a window without the sidebar layout, as Helium had it;
// false otherwise. It reads nothing that asks about fullscreen in turn:
// BrowserView::ShouldDrawVerticalTabStrip() goes through it.
bool ShouldHideTopUIInFullscreen(BrowserView& browser_view);

// Whether the fullscreen of `browser_view`'s window takes the page's rounded
// frame away (MultiContentsView::ShouldUseRoundedFrame()): with the top UI
// hidden, and in compact mode, where the page fills the screen and the hidden
// sidebar comes over it. A window that keeps its sidebar keeps the frame
// otherwise, as when it is maximized.
bool DropsRoundedFrameInFullscreen(BrowserView& browser_view);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_FULLSCREEN_H_
