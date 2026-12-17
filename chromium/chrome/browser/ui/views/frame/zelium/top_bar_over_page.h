// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_TOP_BAR_OVER_PAGE_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_TOP_BAR_OVER_PAGE_H_

class BrowserView;

namespace gfx {
class Rect;
}  // namespace gfx

namespace views {
class View;
}  // namespace views

// zelium: "Hide the top bar" (kTopBarHidePref, see sidebar_hide.h) hides
// the toolbar on top, always or in compact mode, and the window's top edge
// brings it back. The bar slides down over the page, which stays where it is with
// the bar hidden, as the bar with the window buttons of "Only sidebar" slides
// over the page (window_controls.h). For that the top container has a layer
// and is above the page and the floating sidebar, under the find bar
// (BrowserViewParts::PlaceTopContainer()). Under the bar's lower edge a view
// of its own paints the top of the page card that shows there: rounded, with
// its outline and its shadow, as the card looks under a toolbar that keeps
// its room. It takes no events: the page under it does. The window buttons
// are zelium's, in the room the toolbar leaves them, and slide with it
// (GetWindowControlsOnTopBarLayout() in window_controls.h); the frame's are
// not shown. Like that bar, the top bar lies over the page's column alone,
// beside a side panel, whose header with its close button it would cover:
// the layout leaves the side panel out of the top container's width, the
// buttons at its end, its corner on that side is square, and the top edge
// above a side panel that slides out doesn't bring it
// (BrowserViewParts::RevealFromCursor()); an open one keeps it out. See
// docs/frameless.md.
namespace zelium {

// Whether the top bar of `browser_view` slides over the page: it hides with
// the sidebar (IsTopBarHidden()) and the toolbar is in the top container,
// not in the sidebar. False for null.
bool IsTopBarOverPage(const BrowserView* browser_view);

// Adds the view that paints the page card's top under the top bar, right
// above the top container among the browser view's children
// (BrowserOverlayRole::kTopBarCardTops, see browser_overlays.h), or takes it
// away when `over_page` is false. For BrowserViewParts::PlaceTopContainer().
void UpdateTopBarCardTops(BrowserView& browser_view, bool over_page);

// The view that paints the page card's top under the top bar of
// `browser_view`, and in `bounds` its place in the browser view below the bar
// at `top_bar`; null when there is none. `strip_bounds` is the place of the
// sidebar that floats over the page, empty without one: the sidebar is under
// the bar too, and nothing is painted over it. For the browser's layout.
views::View* GetTopBarCardTops(BrowserView* browser_view,
                               const gfx::Rect& top_bar,
                               const gfx::Rect& strip_bounds,
                               gfx::Rect& bounds);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_TOP_BAR_OVER_PAGE_H_
