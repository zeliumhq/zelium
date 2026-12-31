// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

// The layout of the toolbar in the strip and of the strip around it, the
// parts of sidebar_toolbar.h and sidebar_metrics.h that place things.

#include <algorithm>
#include <optional>

#include "chrome/browser/ui/layout_constants.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/zelium/media_player.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_metrics.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_surface.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_toolbar.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_toolbar_drag.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_toolbar_items.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_toolbar_zones.h"
#include "chrome/browser/ui/views/frame/zelium/tab_rows.h"
#include "chrome/browser/ui/views/frame/zelium/toolbar_place.h"
#include "chrome/browser/ui/views/frame/zelium/window_controls.h"
#include "chrome/browser/ui/views/frame/zelium/workspace_switcher.h"
#include "chrome/browser/ui/views/location_bar/location_bar_view.h"
#include "chrome/browser/ui/views/profiles/avatar_toolbar_button.h"
#include "chrome/browser/ui/views/tabs/essentials/essentials_grid.h"
#include "chrome/browser/ui/views/toolbar/pinned_toolbar_actions_container.h"
#include "chrome/browser/ui/views/toolbar/toolbar_view.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/size.h"
#include "ui/views/layout/layout_manager_base.h"
#include "ui/views/layout/layout_types.h"
#include "ui/views/layout/proposed_layout.h"
#include "ui/views/view.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"

namespace zelium {

using sidebar_toolbar_internal::AdoptItems;
using sidebar_toolbar_internal::ArrangeZones;
using sidebar_toolbar_internal::CanDragItemsIn;
using sidebar_toolbar_internal::FindActionsContainer;
using sidebar_toolbar_internal::FindZone;
using sidebar_toolbar_internal::GetAddressView;
using sidebar_toolbar_internal::GetBrowserViewOf;
using sidebar_toolbar_internal::GetSlot;
using sidebar_toolbar_internal::GetToolbarLayout;
using sidebar_toolbar_internal::IsAboveFootShown;
using sidebar_toolbar_internal::IsArrangedForOtherSide;
using sidebar_toolbar_internal::IsDraggingItemIn;
using sidebar_toolbar_internal::kAboveFootHeight;
using sidebar_toolbar_internal::kIgnoredBySidebarKey;
using sidebar_toolbar_internal::kZoneGap;
using sidebar_toolbar_internal::SetMenusOpenOnRelease;
using sidebar_toolbar_internal::SidebarZone;
using sidebar_toolbar_internal::Slot;
using sidebar_toolbar_internal::Zone;

namespace {

// Metrics of the toolbar in the strip, from design/compact-layout.html; those
// it shares are in sidebar_metrics.h. The first row and the foot are bars of
// GetBarHeight(), at the strip's top and bottom edges: their buttons are
// kBarVerticalPadding from those edges, and the content kSidebarEdgeInset
// from the sides. The floating strip's outline takes 1 DIP of that on every
// side. kZoneGap and kAboveFootHeight, which the drag of its items uses too,
// are in sidebar_toolbar_zones.h.
//
// Taller than LayoutConstant::kLocationBarHeight, which stays the height of
// the toolbar's buttons; the omnibox popup measures the field for its cutout.
constexpr int kAddressHeight = 32;

int GetSidePadding() {
  return GetLayoutConstant(LayoutConstant::kVerticalTabStripHorizontalPadding);
}

int GetAddressHeight(const ToolbarView& toolbar) {
  const LocationBarView* const location_bar = toolbar.location_bar_view();
  return location_bar ? std::max(kAddressHeight,
                                 location_bar->GetPreferredSize().height())
                      : 0;
}

// The first row's end at the window's edge: the window buttons when they are
// in the strip (see window_controls.h), or the strip's padding. The row's two
// zones have the rest of it.
struct FirstRowEdge {
  // The side in the toolbar's coordinates: the strip's, as the layout names
  // it.
  bool on_right = false;
  // From the toolbar's edge to where the row's zones may begin.
  int margin = 0;
};

FirstRowEdge GetFirstRowEdge(const ToolbarView& toolbar) {
  FirstRowEdge edge;
  const int padding = GetSidePadding();
  edge.margin = padding;
  if (const BrowserView* const browser_view = GetBrowserViewOf(toolbar)) {
    edge.on_right = browser_view->IsVerticalTabStripRightAligned();
    // The toolbar starts where the strip's room at the window's edge ends.
    if (const int buttons_width = GetWindowControlsWidthInStrip(*browser_view);
        buttons_width > 0) {
      edge.margin =
          std::max(padding, buttons_width - GetStripRoomAtWindowEdge(toolbar));
    }
  }
  // The row's far end keeps the strip's padding; the zones get what is left,
  // which may be nothing.
  edge.margin = std::min(edge.margin, std::max(0, toolbar.width() - padding));
  return edge;
}

// The margin of its own that the first or the last of the zone's items to
// show has toward the zone's end. A zone drops the default margin at its
// ends (SetIgnoreDefaultMainAxisMargins()) but not one a view has of its
// own, as the profile button does (ToolbarView's SetRefreshMargins()).
int GetOwnMarginAtEnd(const SidebarZone& zone, bool trailing) {
  const views::View* at_end = nullptr;
  for (const views::View* const child : zone.children()) {
    // Not an item that is dragged, which the zone lays out no more.
    if (!child->GetVisible() ||
        child->GetProperty(views::kViewIgnoredByLayoutKey)) {
      continue;
    }
    at_end = child;
    if (!trailing) {
      break;
    }
  }
  const gfx::Insets* const margins =
      at_end ? at_end->GetProperty(views::kMarginsKey) : nullptr;
  return margins ? (trailing ? margins->right() : margins->left()) : 0;
}

// The width of the zone's items as they would like to be, without such
// margins.
int GetItemsWidth(const SidebarZone& zone) {
  return std::max(0, zone.GetPreferredSize().width() -
                         GetOwnMarginAtEnd(zone, false) -
                         GetOwnMarginAtEnd(zone, true));
}

// The least width the zone's items take, as small as their flex rules let
// them be (back, forward and reload give way, see
// SetStripFlexRules()), without such margins.
int GetItemsMinimumWidth(const SidebarZone& zone) {
  return std::max(0, zone.GetMinimumSize().width() -
                         GetOwnMarginAtEnd(zone, false) -
                         GetOwnMarginAtEnd(zone, true));
}

// Gives the zone the room from `x` on for its items, and past both ends of
// it what those margins take: the items are then at the ends of the room.
void SetItemsBounds(SidebarZone& zone, int x, int y, int width, int height) {
  const int leading = GetOwnMarginAtEnd(zone, false);
  zone.SetBounds(x - leading, y,
                 width + leading + GetOwnMarginAtEnd(zone, true), height);
}

}  // namespace

gfx::Insets GetSidebarToolbarInsets(const views::View& toolbar) {
  const auto* const toolbar_view = views::AsViewClass<ToolbarView>(&toolbar);
  if (!toolbar_view || !IsToolbarInSidebar(&toolbar)) {
    return gfx::Insets();
  }
  const int top =
      GetBarHeight() + GetAddressHeight(*toolbar_view) + kSidebarAddressGap;
  const int bottom = GetBarHeight() +
                     (IsAboveFootShown(*toolbar_view) ? kAboveFootHeight : 0);
  return gfx::Insets::TLBR(top, 0, bottom, 0);
}

gfx::Insets LayOutStripAroundToolbar(const views::View& region,
                                     bool right_aligned,
                                     const views::View* pinned_tabs,
                                     views::ProposedLayout& layout,
                                     gfx::Rect& available) {
  const int essentials_grid_inset =
      HasEssentialsTiles(pinned_tabs) ? kEssentialsGridInset : 0;
  const int edge_room = GetStripRoomAtWindowEdge(region);
  const int page_room = GetStripRoomAtPageSide(region);
  const gfx::Insets edge_insets =
      gfx::Insets::TLBR(0, right_aligned ? page_room : edge_room, 0,
                        right_aligned ? edge_room : page_room);
  available.Inset(edge_insets);
  if (views::View* const toolbar = FindSidebarToolbar(region)) {
    gfx::Rect toolbar_bounds(layout.host_size);
    toolbar_bounds.Inset(edge_insets);
    layout.child_layouts.push_back(
        {.child_view = toolbar, .visible = true, .bounds = toolbar_bounds});
    const gfx::Insets toolbar_insets = GetSidebarToolbarInsets(*toolbar);
    // The grid's own room goes into the gap below the address field, so the
    // tiles are that gap from the field and not the two added up.
    const int grid_room = std::min(essentials_grid_inset, kSidebarAddressGap);
    available.Inset(gfx::Insets::TLBR(
        std::max(0, toolbar_insets.top() - grid_room - available.y()), 0,
        std::max(0, toolbar_insets.bottom() -
                        (layout.host_size.height() - available.bottom())),
        0));
    // The media player is right above the toolbar's foot, and the tabs end
    // above it.
    PlaceSidebarMediaPlayer(region, layout, available);
    return edge_insets;
  }
  if (essentials_grid_inset > 0) {
    // With nothing above them the tiles are as far from the strip's top as
    // from its sides and from each other, see docs/tab-rows.md.
    available.Inset(gfx::Insets::TLBR(
        GetEssentialTileExpandedGap() - essentials_grid_inset - available.y(),
        0, 0, 0));
  }
  // The workspaces' foot of their own goes where the toolbar's foot would:
  // across the same room, a bar at the strip's bottom edge rather than above
  // the bottom padding the region keeps around its content area, so its
  // buttons are as far from that edge as the toolbar's are. The tabs end
  // above it, which takes that padding's place.
  if (views::View* const foot = FindWorkspaceFoot(region);
      foot && foot->GetVisible()) {
    const int foot_y = layout.host_size.height() - GetBarHeight();
    gfx::Rect foot_bounds(0, foot_y, layout.host_size.width(), GetBarHeight());
    foot_bounds.Inset(edge_insets);
    layout.child_layouts.push_back(
        {.child_view = foot, .visible = true, .bounds = foot_bounds});
    available.set_height(
        std::max(0, std::min(available.bottom(), foot_y) - available.y()));
  }
  // The media player is right above that foot, or at the bottom of the
  // tabs' room without one, and the tabs end above it.
  PlaceSidebarMediaPlayer(region, layout, available);
  return edge_insets;
}

int GetSidebarFootReservedHeight(const views::View& region) {
  int foot = 0;
  if (const views::View* const toolbar = FindSidebarToolbar(region)) {
    foot = GetSidebarToolbarInsets(*toolbar).bottom();
  } else if (const views::View* const workspace_foot =
                 FindWorkspaceFoot(region);
             workspace_foot && workspace_foot->GetVisible()) {
    foot = GetBarHeight();
  }
  const int player = GetSidebarMediaPlayerReservedHeight(region);
  if (player > 0 && foot == 0) {
    // Without a foot the player is above the region's bottom padding.
    foot = GetLayoutConstant(
        LayoutConstant::kVerticalTabStripUncollapsedVerticalPadding);
  }
  return foot + player;
}

int GetBarHeight() {
  return GetLayoutConstant(LayoutConstant::kToolbarButtonHeight) +
         2 * kBarVerticalPadding;
}

const char* GetCenteredAddressBarPref() {
  return kCenteredAddressBarPref;
}

gfx::Insets GetToolbarInteriorMargin(const views::View& view) {
  const gfx::Insets helium =
      GetLayoutInsets(LayoutInset::TOOLBAR_INTERIOR_MARGIN);
  const views::Widget* const widget = view.GetWidget();
  const BrowserView* const browser_view =
      widget ? BrowserView::GetBrowserViewForNativeWindow(
                   widget->GetNativeWindow())
             : nullptr;
  const ToolbarView* const toolbar =
      browser_view ? browser_view->toolbar() : nullptr;
  if (!toolbar || !toolbar->Contains(&view) || IsToolbarInSidebar(toolbar) ||
      !UsesSidebarSurface(browser_view)) {
    return helium;
  }
  return gfx::Insets::VH(kTopBarVerticalPadding, kSidebarEdgeInset);
}

gfx::Insets PrepareSidebarToolbarLayout(ToolbarView& toolbar,
                                        const gfx::Insets& interior_margin) {
  if (!IsToolbarInSidebar(&toolbar)) {
    return interior_margin;
  }

  // A button the toolbar got while in the strip joins its zone.
  // Where the user has it once a drag is over: the zones have the drag's
  // slot among their children meanwhile. The near zone's order turns round
  // when the strip changes sides.
  const bool adopted = AdoptItems(toolbar);
  if ((adopted || IsArrangedForOtherSide(toolbar)) &&
      !IsDraggingItemIn(&toolbar)) {
    ArrangeZones(toolbar);
  }
  // Chromium's container of the pinned buttons keeps those that show for a
  // while, as that of an open side panel. With none it takes no room in its
  // zone, nor the spacing around it.
  if (PinnedToolbarActionsContainer* const actions =
          FindActionsContainer(toolbar);
      actions && views::IsViewClass<SidebarZone>(actions->parent())) {
    const bool empty = std::ranges::none_of(
        actions->children(),
        [](const views::View* child) { return child->GetVisible(); });
    if (actions->GetProperty(views::kViewIgnoredByLayoutKey) != empty) {
      actions->SetProperty(views::kViewIgnoredByLayoutKey, empty);
      if (empty) {
        actions->SetBoundsRect(gfx::Rect());
      }
    }
  }
  // Where items can be dragged, a press on the menus' buttons may become a
  // drag. At every layout, as the toolbar moves into the strip and out.
  SetMenusOpenOnRelease(toolbar, CanDragItemsIn(toolbar));

  // The zones have the buttons, and LayoutSidebarToolbar() places the zones
  // and what else the toolbar has. The flex layout is left with nothing.
  const views::LayoutManagerBase& layout = GetToolbarLayout(toolbar);
  const std::optional<size_t> address_index =
      toolbar.GetIndexOf(GetAddressView(toolbar));
  for (size_t i = 0; i < toolbar.children().size(); ++i) {
    views::View* const child = toolbar.children()[i];
    const bool ignore =
        GetSlot(toolbar, child, i, address_index) != Slot::kOverflow;
    if (child->GetProperty(views::kViewIgnoredByLayoutKey) != ignore) {
      // The flex layout may have hidden the app menu or the collapse button
      // for lack of room before the toolbar moved here. Views that hid
      // themselves stay hidden.
      if (ignore && child->GetVisible() != layout.CanBeVisible(child)) {
        child->SetVisible(layout.CanBeVisible(child));
      }
      child->SetProperty(kIgnoredBySidebarKey, ignore);
      child->SetProperty(views::kViewIgnoredByLayoutKey, ignore);
    }
  }
  return gfx::Insets::TLBR(0, toolbar.width(),
                           std::max(0, toolbar.height() - GetBarHeight()), 0);
}

void LayoutSidebarToolbar(ToolbarView& toolbar) {
  if (!IsToolbarInSidebar(&toolbar)) {
    return;
  }

  const int padding = GetSidePadding();
  const int width = toolbar.width();
  // The first row and the foot are bars at the strip's top and bottom edges.
  const int bar_height = GetBarHeight();
  const views::View* const address_view = GetAddressView(toolbar);
  for (views::View* const child : toolbar.children()) {
    if (child == address_view) {
      child->SetBounds(padding, bar_height, std::max(0, width - 2 * padding),
                       GetAddressHeight(toolbar));
    }
  }

  SidebarZone* const top_near = FindZone(toolbar, Zone::kTopNear);
  SidebarZone* const top_far = FindZone(toolbar, Zone::kTopFar);
  SidebarZone* const foot_start = FindZone(toolbar, Zone::kFootStart);
  SidebarZone* const foot_center = FindZone(toolbar, Zone::kFootCenter);
  SidebarZone* const foot_end = FindZone(toolbar, Zone::kFootEnd);
  const FirstRowEdge edge = GetFirstRowEdge(toolbar);
  const int foot_top = toolbar.height() - bar_height;

  const auto items_width = [](const SidebarZone& zone, int available) {
    return std::clamp(GetItemsWidth(zone), 0, std::max(0, available));
  };

  // The first row: the far zone is as wide as its items, at the row's end
  // away from the window's edge, and the near zone has what is left but the
  // gap between them, its items at the window's edge. The near zone, which
  // has the app menu, the collapse button and the profile unless the user
  // moved them, keeps the least room its items need first; the far zone's
  // give way.
  const int row_start = edge.on_right ? padding : edge.margin;
  const int row_end =
      std::max(row_start, width - (edge.on_right ? edge.margin : padding));
  const int row_width = row_end - row_start;
  int near_least = top_near ? GetItemsMinimumWidth(*top_near) : 0;
  // A protected profile can use the space of the Forward button to show
  // its interface. Leave room for Back and Reload on the other side.
  if (const auto* avatar = toolbar.avatar_toolbar_button();
      top_near && avatar && avatar->parent() == top_near &&
      avatar->GetVisible() &&
      avatar->GetProperty(sidebar_toolbar_internal::kStripFlexKey)) {
    const int room = row_width - kZoneGap - 2 * (kSidebarButtonSize + 4);
    if (const int preferred = GetItemsWidth(*top_near); preferred <= room) {
      near_least = std::max(near_least, preferred);
    }
  }
  int far_width = 0;
  if (top_far) {
    far_width = items_width(
        *top_far, row_width - (near_least > 0 ? near_least + kZoneGap : 0));
    top_far->SetMainAxisAlignment(edge.on_right ? views::LayoutAlignment::kStart
                                                : views::LayoutAlignment::kEnd);
    SetItemsBounds(*top_far, edge.on_right ? row_start : row_end - far_width, 0,
                   far_width, bar_height);
  }
  if (top_near) {
    const int far_room = far_width > 0 ? far_width + kZoneGap : 0;
    top_near->SetMainAxisAlignment(edge.on_right
                                       ? views::LayoutAlignment::kEnd
                                       : views::LayoutAlignment::kStart);
    SetItemsBounds(*top_near, edge.on_right ? row_start + far_room : row_start,
                   0, std::max(0, row_end - row_start - far_room), bar_height);
  }

  // The row above the foot: its items in the middle, none unless the user
  // dragged some there. Where it would be also when it has nothing to show,
  // so an item dragged there finds it (ResolveSlot()).
  if (SidebarZone* const above_foot = FindZone(toolbar, Zone::kAboveFoot)) {
    above_foot->SetMainAxisAlignment(views::LayoutAlignment::kCenter);
    const int above_width =
        items_width(*above_foot, std::max(0, width - 2 * padding));
    SetItemsBounds(*above_foot, (width - above_width) / 2,
                   foot_top - kAboveFootHeight, above_width, kAboveFootHeight);
  }

  // The foot: its end zone as wide as its items, at the right; its middle
  // zone's items in the middle of the strip, as the row above has its own;
  // and the start zone's items from the left up to the gap, as in the first
  // row. The outermost items are at the strip's edge inset, as the first
  // row's are, and the zones that show something keep kZoneGap between
  // them. The middle's items move towards the end, off the strip's middle,
  // rather than over the start's, and when the three no longer fit, the
  // start's items give way first, down to the least room they take, then the
  // middle's, and the end zone's last. Without anything in the middle the
  // start zone has all the room up to the end zone's gap.
  const int foot_left = padding;
  const int foot_right = std::max(foot_left, width - padding);
  const int end_width =
      foot_end ? items_width(*foot_end, foot_right - foot_left) : 0;
  const int end_room = end_width > 0 ? end_width + kZoneGap : 0;
  if (foot_end) {
    foot_end->SetMainAxisAlignment(views::LayoutAlignment::kEnd);
    SetItemsBounds(*foot_end, foot_right - end_width, foot_top, end_width,
                   bar_height);
  }
  // Where the start zone's room ends.
  int start_right = foot_right - end_room;
  if (foot_center) {
    const int start_most = foot_start ? GetItemsWidth(*foot_start) : 0;
    const int start_least =
        foot_start ? std::min(GetItemsMinimumWidth(*foot_start), start_most)
                   : 0;
    const int start_gap = start_most > 0 ? kZoneGap : 0;
    // The room of the start's items and the middle's together.
    const int room = std::max(0, start_right - foot_left - start_gap);
    const int center_width = items_width(*foot_center, room - start_least);
    const int start_width =
        std::min(start_most, std::max(0, room - center_width));
    const int center_x =
        std::clamp((width - center_width) / 2,
                   foot_left + start_width + start_gap,
                   foot_left + start_gap + room - center_width);
    foot_center->SetMainAxisAlignment(views::LayoutAlignment::kCenter);
    SetItemsBounds(*foot_center, center_x, foot_top, center_width, bar_height);
    if (center_width > 0) {
      start_right = center_x - start_gap;
    }
  }
  if (foot_start) {
    foot_start->SetMainAxisAlignment(views::LayoutAlignment::kStart);
    SetItemsBounds(*foot_start, foot_left, foot_top,
                   std::max(0, start_right - foot_left), bar_height);
  }
}

}  // namespace zelium
