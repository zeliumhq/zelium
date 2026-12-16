// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_TABS_ZELIUM_STRIP_MOTION_H_
#define CHROME_BROWSER_UI_VIEWS_TABS_ZELIUM_STRIP_MOTION_H_

namespace gfx {
class Animation;
class Rect;
class SlideAnimation;
}  // namespace gfx

namespace views {
struct ProposedLayout;
class View;
}  // namespace views

// zelium: how the rows of the vertical tab strip move when its layout
// changes, for TabCollectionAnimatingLayoutManager. See docs/strip-motion.md.
namespace zelium {

// Sorts the rows of `layout`, of a vertical container, from the top down by
// their middles. MoveClosingRowTarget() needs a starting layout in that order.
void SortRowsByY(views::ProposedLayout& layout);

// Moves `target_bounds`, what the closing `row` of a vertical container
// shrinks to, to where its run of closing rows ends up between the layouts
// `start` and `target`. Rows closing together, like a tab tree branch,
// collapse onto the place of the row after them, instead of each shrinking
// where it was while the rows below slide over them. Rows that aren't shown
// at the start count for nothing.
void MoveClosingRowTarget(const views::ProposedLayout& start,
                          const views::ProposedLayout& target,
                          const views::View* row,
                          gfx::Rect& target_bounds);

// Sets `animation` up for the spring: time that goes by evenly, for as long
// as the spring takes to come to rest.
void PrepareStripSpring(gfx::SlideAnimation& animation);

// How far a critically damped spring let go has come at the current value of
// `animation`, the part of its time that went by: 0 to 1. It leaves at once,
// is fastest after an eighth of the time and comes to rest without going past
// the end.
double SpringProgress(const gfx::Animation& animation);

// Brings the hover in `host`'s widget up to date with where its views are once
// the layout pass under way is over, as a move of a still pointer would. The
// layout of a container whose rows close calls it with every frame, so the row
// that slides under the pointer shows its close button as it gets there and
// the next click closes it. Nothing happens when the pointer is not on `host`.
void RefreshHoverAfterLayout(views::View* host);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_TABS_ZELIUM_STRIP_MOTION_H_
