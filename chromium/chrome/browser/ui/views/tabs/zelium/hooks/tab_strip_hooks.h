// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_TABS_ZELIUM_HOOKS_TAB_STRIP_HOOKS_H_
#define CHROME_BROWSER_UI_VIEWS_TABS_ZELIUM_HOOKS_TAB_STRIP_HOOKS_H_

#include <vector>

#include "base/containers/span.h"
#include "ui/gfx/geometry/rect.h"

class PinnedTabContainerView;
class TabStripCollectionController;

namespace gfx {
class Animation;
class SlideAnimation;
}  // namespace gfx

namespace tabs {
enum class VerticalTabStripCollapseState;
}  // namespace tabs

namespace views {
struct ProposedLayout;
class ScrollView;
class SizeBounds;
class View;
}  // namespace views

// zelium: what tab_collection_animating_layout_manager.cc and the files that
// include its header through the headers of the tab containers (their layouts
// and tab_strip_view.cc) call of zelium's code.
// tab_collection_animating_layout_manager.h includes this header, so they need
// no include of their own. Each declaration is a copy of one in the header
// named above it, which has its documentation, and the header changes only
// when one of their signatures does.
namespace zelium {

// essentials/essentials_grid.h
int GetEssentialsBottomPadding(const views::View* container,
                               bool collapsed,
                               int helium_padding);
int GetEssentialsMaxColumns(int row_width);
int GetEssentialsColumns(base::span<const int> item_slots, int max_columns);
int GetEssentialsGridGap(tabs::VerticalTabStripCollapseState collapse_state);
int GetEssentialsGridMinimumHeight(
    const views::View& host,
    tabs::VerticalTabStripCollapseState collapse_state,
    int helium_min_height);
void OnEssentialsGridLaidOut(const PinnedTabContainerView& container,
                             const views::SizeBounds& size_bounds,
                             tabs::VerticalTabStripCollapseState collapse_state,
                             std::vector<gfx::Rect> drop_slots);

// tree/tab_tree_views.h
int GetTabTreeRowIndent(const views::View* row,
                        tabs::VerticalTabStripCollapseState collapse_state);
bool PlaceTabTreeRow(views::View* row,
                     tabs::VerticalTabStripCollapseState collapse_state,
                     bool width_bounded,
                     gfx::Rect& bounds,
                     views::ProposedLayout& layouts);
bool IsTabTreeRowFolding(const views::View* row);

// zelium/strip_motion.h
void SortRowsByY(views::ProposedLayout& layout);
void MoveClosingRowTarget(const views::ProposedLayout& start,
                          const views::ProposedLayout& target,
                          const views::View* row,
                          gfx::Rect& target_bounds);
void PrepareStripSpring(gfx::SlideAnimation& animation);
double SpringProgress(const gfx::Animation& animation);
void RefreshHoverAfterLayout(views::View* host);

// Sets up the vertical tab strip `tab_strip_view` before any of its rows
// exist: the tab tree, rows that `controller` animates on a spring, and a
// smooth glide of the mouse wheel in `scroll_view`, the scroll view of its
// unpinned tabs. Defined in tab_hooks.cc.
void SetUpVerticalTabStrip(views::View* tab_strip_view,
                           TabStripCollectionController* controller,
                           views::ScrollView* scroll_view);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_TABS_ZELIUM_HOOKS_TAB_STRIP_HOOKS_H_
