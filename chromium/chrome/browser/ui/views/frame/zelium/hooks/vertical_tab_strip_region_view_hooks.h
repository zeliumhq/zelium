// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_VERTICAL_TAB_STRIP_REGION_VIEW_HOOKS_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_VERTICAL_TAB_STRIP_REGION_VIEW_HOOKS_H_

#include <memory>
#include <optional>

#include "chrome/browser/ui/views/frame/zelium/hooks/common_hooks.h"
#include "ui/gfx/geometry/insets.h"

class BrowserView;
class TabStripModel;
class TabStripRegionView;

namespace gfx {
class Point;
class Rect;
}  // namespace gfx

namespace views {
struct ProposedLayout;
class View;
}  // namespace views

// zelium: what vertical_tab_strip_region_view.cc calls of zelium's code,
// besides common_hooks.h, which this includes and which says why. Each
// declaration is a copy of one in the header named above it, which has its
// documentation.
namespace zelium {

// media_player.h
std::unique_ptr<views::View> CreateSidebarMediaPlayer(
    views::View* region,
    BrowserView& browser_view);

// sidebar_context_menu.h
void InstallSidebarContextMenu(TabStripRegionView& region,
                               BrowserView& browser_view);

// sidebar_hide.h
bool IsSidebarHidden(const BrowserView* browser_view);
float GetSidebarCardLook(const BrowserView* browser_view);

// sidebar_toolbar.h
views::View* FindSidebarToolbar(const views::View& region);
gfx::Insets GetSidebarToolbarInsets(const views::View& toolbar);
std::optional<bool> IsSidebarToolbarCaption(const views::View& region,
                                            const gfx::Point& point);
gfx::Insets LayOutStripAroundToolbar(const views::View& region,
                                     bool right_aligned,
                                     const views::View* pinned_tabs,
                                     views::ProposedLayout& layout,
                                     gfx::Rect& available);
int GetSidebarFootReservedHeight(const views::View& region);

// sidebar_surface.h
void RepaintCornersInStrip(views::View& region);

// floating_strip_shadow.h
void UpdateFloatingStripShadow(views::View& strip,
                               views::View& window_area,
                               bool floating,
                               int corner_radius);

// glass_material.h
void UpdateFloatingStripGlass(views::View& strip, bool floating);

// workspace_switcher.h
std::unique_ptr<views::View> CreateWorkspaceFoot(views::View* region,
                                                 TabStripModel* model);

// zen_mode_reveal.h
void RefreshZenModeReveal(BrowserView& browser_view);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_VERTICAL_TAB_STRIP_REGION_VIEW_HOOKS_H_
