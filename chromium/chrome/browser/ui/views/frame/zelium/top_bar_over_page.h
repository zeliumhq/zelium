// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_TOP_BAR_OVER_PAGE_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_TOP_BAR_OVER_PAGE_H_

class BrowserView;

// zelium: "Hide the top bar" (kTopBarHidePref, see sidebar_hide.h) hides
// the toolbar on top, always or in compact mode, and the window's top edge
// brings it back. The bar slides down over the page, which stays where it is
// with the bar hidden, as the bar with the window buttons of "Only sidebar"
// slides over the page (window_controls.h). For that the top container has a layer
// and is above the page and the floating sidebar, under the find bar
// (BrowserViewParts::PlaceTopContainer()). The page card keeps its place, its
// rounded top as far from the window's top as its sides are from the sides,
// and the bar slides over it: the card's corners don't move with the bar (the
// user, 2026-12-17: "чтобы этот rounded corner не двигался вместе с
// топ-баром, а чтоб топ-бар на него наезжал"). The window buttons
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

// Whether the top bar of `browser_view` slides over the page: it hides
// (IsTopBarHidden()) and the toolbar is in the top container, not in the
// sidebar. False for null.
bool IsTopBarOverPage(const BrowserView* browser_view);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_TOP_BAR_OVER_PAGE_H_
