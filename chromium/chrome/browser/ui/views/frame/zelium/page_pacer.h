// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_PAGE_PACER_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_PAGE_PACER_H_

#include <optional>

#include "base/time/time.h"
#include "ui/gfx/geometry/outsets.h"

class ContentsContainerView;
class MultiContentsView;

namespace views {
struct ProposedLayout;
}  // namespace views

// zelium: how the page is resized while side chrome slides beside it: the
// docked sidebar as it is hidden and put back (sidebar_hide.h), and a side
// panel as it opens and closes. See docs/sidebar-hide.md.
//
// Chromium on Linux and Windows gives the page a new width in every frame of
// such a slide (browser_animations::PanelAnimationType::
// kContinuousFrameResize, which Helium has everywhere). A page whose renderer
// takes longer than a frame to lay it out at a new width falls behind: it
// lays the page out again and again for widths that are gone by the time it
// is done, the slide stutters as the browser waits for the processor with
// it, and the side of the page the chrome leaves shows the page's background
// until the renderer catches up.
//
// So the page gets fewer widths, and is laid out wider than its room in
// between, cut to the room (ContentsContainerView::SetTargetContentBounds()).
// What it has of width beyond its room is on its right in the window, the
// side a frame the page drew for an earlier width ends on wherever that is:
// its left edge, where its frames start, follows the room's as the room's
// does, and no frame of the page shows anywhere but where it was drawn for.
//
// The page gets a new width in a frame only when its renderer has laid it
// out at the width before (content::RenderWidgetHostObserver::
// RenderWidgetHostDidUpdateVisualProperties(), which comes once it has
// committed that width), so a fast renderer follows the room frame by frame
// or every other one, and a slower one in steps. A renderer that takes
// longer than GetResizeBudget() for one width can't follow the room:
//
// - As side chrome comes and the room narrows, the page gets the width of
//   its room each time. Held, it keeps its width for the rest of the slide,
//   cut as the room narrows, and is laid out once more as the slide ends.
// - As side chrome leaves and the room widens, the page gets the width the
//   room will have while the frame for it is on screen: from the speed the
//   room grows at, as that changes, and the time the renderer took to answer
//   the last width, so it covers its room until the next one comes and a
//   page centred in it moves with the room. Held, it gets the width it ends
//   with at once, and not another: kept at its width, it would soon be
//   narrower than its room.
//
// A slide turned round goes on from the width the page has: one that leaves
// widens it from there, one that comes narrows it in steps, and a page
// already held stays held.
//
// What the renderer showed carries over to the page's next slide, on its
// WebContents for as long as the same renderer draws it. A page held in one
// slide is held from the first frame of the next, so a heavy page is laid out
// once per slide and never mid-slide for a width the room leaves at once. A
// fast one starts with the time it took to answer, for its first lead.
namespace zelium {

// The longest a page's renderer may take to lay the page out at a new width,
// from the layout that gives it the width to its answer, for the page to get
// the next width during the slide: two and a half frames of the display the
// window is on, and no less than 25 ms. A renderer answers a frame or two
// after the width when it isn't busy.
base::TimeDelta GetResizeBudget(float refresh_rate);

// Tells `contents`, from the browser's layout, what slides beside its page in
// this layout: the docked sidebar, as GetSidebarDockMotion() tells, with
// `sidebar_room` the width the page leaves it now, and a side panel, with
// `side_panel_room` the width it takes from the page now, the room around it
// included, and `side_panel_closing` whether it is closing. Each is nullopt
// when it doesn't slide. Lays `contents` out again when that changed.
void UpdatePageSlide(MultiContentsView& contents,
                     std::optional<int> sidebar_room,
                     std::optional<int> side_panel_room,
                     bool side_panel_closing);

// From MultiContentsView::BeforeApplyLayout(), for each page of `contents`:
// how far `container`'s page reaches beyond the room `layout` gives the
// container, for ContentsContainerView::SetTargetContentBounds(); nullopt
// when it is laid out in its room. Watches the page's renderer meanwhile.
std::optional<gfx::Outsets> PaceSlidingPage(
    MultiContentsView& contents,
    ContentsContainerView& container,
    const views::ProposedLayout& layout);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_PAGE_PACER_H_
