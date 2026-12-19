// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_TABS_ZELIUM_HOOKS_TAB_VIEW_HOOKS_H_
#define CHROME_BROWSER_UI_VIEWS_TABS_ZELIUM_HOOKS_TAB_VIEW_HOOKS_H_

#include <optional>
#include <vector>

#include "base/functional/callback_helpers.h"
#include "chrome/browser/ui/tabs/tab_style.h"
#include "chrome/browser/ui/views/frame/zelium/hooks/tab_view_vertical_layout_hooks.h"
#include "chrome/browser/ui/views/frame/zelium/hooks/vertical_tab_style_views_hooks.h"
#include "ui/base/cursor/cursor.h"
#include "ui/base/cursor/mojom/cursor_type.mojom-shared.h"
#include "ui/gfx/geometry/point.h"

class PinnedTabContainerView;
class SplitTabView;
class TabCloseButton;
class TabIcon;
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
class KeyEvent;
class MouseEvent;
}  // namespace ui

namespace views {
class Label;
class PaintInfo;
struct ProposedLayout;
class View;
}  // namespace views

// zelium: what tab_view.cc and the files of the tab strip's views that include
// tab_view.h call of zelium's code. tab_view.h includes this header, so they
// need no include of their own. Each declaration is a copy of one in the
// header named above it, which has its documentation, and the header changes
// only when one of their signatures does.
namespace zelium {

// essentials/essentials_grid.h
void InstallEssentialsGrid(PinnedTabContainerView& container);

// essentials/essentials_tile.h
int GetEssentialTileHeight(bool collapsed);
int GetEssentialTileRadiusDelta(const views::View& tab_view);
void UpdateEssentialTile(TabView& tab_view, TabIcon& icon, bool collapsed);
void LayOutEssentialTile(const TabView& tab_view,
                         bool collapsed,
                         views::ProposedLayout& layout);
bool PaintEssentialTile(TabView& tab_view, gfx::Canvas* canvas);
bool PaintEssentialSplitTile(SplitTabView& split_view, gfx::Canvas* canvas);
bool HandleEssentialTileKey(TabView& tab_view, const ui::KeyEvent& event);

// tree/tab_tree_views.h
bool IsTabTreeRowHidden(const views::View* row);
bool IsTabTreeToggleTarget(const TabView& tab_view,
                           const gfx::Rect& icon_bounds,
                           const gfx::Point& point);
void UpdateTabTreeToggleHover(TabView& tab_view,
                              const gfx::Rect& icon_bounds,
                              std::optional<gfx::Point> point);
bool IsTabTreeToggleEvent(const TabView& tab_view,
                          const gfx::Rect& icon_bounds,
                          const ui::MouseEvent& event);
void ToggleTabTreeBranch(const TabView& tab_view);
bool PrepareTabTreeClose(const TabView& tab_view, const ui::Event& event);
[[nodiscard]] base::ScopedClosureRunner CloseTabTreeBranchesAfter(
    const TabView& tab_view);
void AddTabTreeBranchesToDrag(TabStripModel& model,
                              std::vector<tabs::TabInterface*>& tabs);
void SetTabTreeDragOrigin(const TabStripModel& model,
                          const gfx::Point& point_in_screen);
void StartTabTreeDrag(TabStripModel& model);
void UpdateTabTreeDrag(TabStripModel& model, const gfx::Point& point_in_screen);
void EndTabTreeDrag(TabStripModel& model, bool dropped);

// workspaces/pin_reset_button.h
void InstallPinResetButton(TabView& tab_view, views::Label& title);
void UpdatePinResetButton(TabView& tab_view);
void LayOutPinResetButton(const TabView& tab_view,
                          const views::View* icon,
                          const views::View* title,
                          const views::View* close_button,
                          views::ProposedLayout& layouts);

// zelium/tab_press.h
void StartTabPress(views::View& tab, const ui::MouseEvent& event);
void EndTabPress(views::View& tab);
void CancelTabPress(views::View& tab);

// zelium/tab_row_buttons.h
void StyleTabRowCloseButton(TabCloseButton& button);

// zelium/tab_style.h
bool PaintSidebarTab(gfx::Canvas* canvas,
                     const views::View& tab,
                     float radius,
                     TabStyle::TabSelectionState state,
                     double hover);
void AdjustSidebarTabColors(const views::View& tab,
                            TabStyle::TabSelectionState state,
                            bool hovering,
                            TabStyle::TabColors& colors);
int GetTabStyleRadiusDelta(const views::View& tab);

// Paints over the children of `tab_view`, whose favicon has `icon_bounds`:
// the tab tree's fold chevron and hidden tab count over a parent's favicon,
// and the attention dot and alert glyph of an Essentials tile. Defined in
// tab_hooks.cc.
void PaintTabViewOverlays(TabView& tab_view,
                          const gfx::Rect& icon_bounds,
                          const views::PaintInfo& info);

// Returns `configs`, the children of a tab row as TabViewVerticalLayout lays
// them out, with the tab row style's gap as the padding after `icon`. The
// style may change after the layout made its configs.
template <typename Configs>
Configs WithTabRowIconGap(Configs configs, const views::View* icon) {
  for (auto& config : configs) {
    if (config.view.get() == icon) {
      config.padding = GetTabRowIconGap();
    }
  }
  return configs;
}

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_TABS_ZELIUM_HOOKS_TAB_VIEW_HOOKS_H_
