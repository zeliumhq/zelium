// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_TABS_TREE_TAB_TREE_VIEWS_H_
#define CHROME_BROWSER_UI_VIEWS_TABS_TREE_TAB_TREE_VIEWS_H_

#include <optional>
#include <vector>

#include "base/functional/callback_helpers.h"
#include "chrome/browser/ui/tabs/tree/tab_tree_model.h"
#include "chrome/browser/ui/tabs/vertical_tab_strip_state_controller.h"
#include "ui/gfx/geometry/point.h"

class TabStripCollectionController;
class TabStripModel;
class TabView;

namespace gfx {
class Canvas;
class Rect;
}  // namespace gfx

namespace tabs {
class TabInterface;
}  // namespace tabs

namespace ui {
class Event;
class MouseEvent;
}  // namespace ui

namespace views {
struct ProposedLayout;
class View;
}  // namespace views

// Hooks that show zelium's tab tree in the vertical tab strip. Rows are
// TabViews and SplitTabViews; group rows are not part of the tree.
namespace zelium {

// Horizontal space per tree level, and the deepest level that still indents.
inline constexpr int kTabTreeIndent = 16;
inline constexpr int kTabTreeMaxIndentedDepth = kTabTreeMaxDepth;

// How far a vertical tab strip row moves right for its depth.
int GetTabTreeRowIndent(const views::View* row,
                        tabs::VerticalTabStripCollapseState collapse_state);

// Places `row` of a tab group in the vertical strip, which the group laid out
// at `bounds`: moves it right by its depth in the tree, narrower by as much
// when `width_bounded`. Returns true for a row of a collapsed branch, which it
// adds to `layouts` itself, with no height and visible only while it shrinks
// away.
bool PlaceTabTreeRow(views::View* row,
                     tabs::VerticalTabStripCollapseState collapse_state,
                     bool width_bounded,
                     gfx::Rect& bounds,
                     views::ProposedLayout& layouts);

// Whether a tab strip row is in a collapsed branch or is the window's empty
// tab, which no strip shows.
bool IsTabTreeRowHidden(const views::View* row);

// Whether a hidden row is still shrinking away as its branch folds; it stays
// visible until then.
bool IsTabTreeRowFolding(const views::View* row);

// Paints the fold chevron over the favicon of a parent tab while the pointer
// is on it, and the number of hidden tabs on the favicon of a collapsed one.
void PaintTabTreeDecorations(TabView& tab_view,
                             const gfx::Rect& icon_bounds,
                             gfx::Canvas* canvas);

// Whether `point` is on the favicon of a parent tab, which folds or unfolds
// its branch when clicked.
bool IsTabTreeToggleTarget(const TabView& tab_view,
                           const gfx::Rect& icon_bounds,
                           const gfx::Point& point);

// Shows the fold chevron while the pointer, at `point` in `tab_view`, is on
// the favicon of a parent tab; nullopt when the pointer has left the tab.
void UpdateTabTreeToggleHover(TabView& tab_view,
                              const gfx::Rect& icon_bounds,
                              std::optional<gfx::Point> point);

// Whether `event` is a plain left click on the favicon of a parent tab, which
// folds or unfolds its branch instead of selecting the tab.
bool IsTabTreeToggleEvent(const TabView& tab_view,
                          const gfx::Rect& icon_bounds,
                          const ui::MouseEvent& event);

// Folds or unfolds the branch below the tab of `tab_view`.
void ToggleTabTreeBranch(const TabView& tab_view);

// Called when the close button of `tab_view` is pressed by `event`. A right
// click (the vertical strip's close buttons take it) closes the tab with the
// branch below it; returns false if the tab shouldn't close at all.
bool PrepareTabTreeClose(const TabView& tab_view, const ui::Event& event);

// Closes the branches that close with the tab of `tab_view` when the returned
// runner goes away, right after the tab, so that they leave in one animation.
[[nodiscard]] base::ScopedClosureRunner CloseTabTreeBranchesAfter(
    const TabView& tab_view);

// Tab drags in the vertical tab strip of `model`, see TabTreeModel. Dragged
// tabs take their branches along, and moving the pointer sideways moves them a
// level in or out.

// Adds the branches below `tabs` to a drag of `tabs` that may start. A group
// the branches fill is dragged as a group, as if its tabs were selected.
void AddTabTreeBranchesToDrag(TabStripModel& model,
                              std::vector<tabs::TabInterface*>& tabs);
// Where the pointer was pressed for that drag, in `model`'s strip.
void SetTabTreeDragOrigin(const TabStripModel& model,
                          const gfx::Point& point_in_screen);
void StartTabTreeDrag(TabStripModel& model);
void UpdateTabTreeDrag(TabStripModel& model, const gfx::Point& point_in_screen);
// `dropped` is false when the tabs left for another window.
void EndTabTreeDrag(TabStripModel& model, bool dropped);

// Keeps the vertical tab strip `tab_strip_view` in sync with the tree of its
// window's tabs: relayout on changes, animated folds, and guide lines along
// the branches. `controller` animates the strip's layout.
void InstallTabTreeViewController(views::View* tab_strip_view,
                                  TabStripCollectionController* controller);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_TABS_TREE_TAB_TREE_VIEWS_H_
