// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/frame/zelium/sidebar_toolbar_zones.h"

#include <algorithm>
#include <memory>
#include <vector>

#include "cc/paint/paint_flags.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/layout_constants.h"
#include "chrome/browser/ui/view_ids.h"
#include "chrome/browser/ui/views/chrome_layout_provider.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/zelium/powerbar.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_metrics.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_toolbar.h"
#include "chrome/browser/ui/views/frame/zelium/workspace_switcher.h"
#include "chrome/browser/ui/views/location_bar/location_bar_view.h"
#include "chrome/browser/ui/views/profiles/avatar_toolbar_button.h"
#include "chrome/browser/ui/views/toolbar/overflow_button.h"
#include "chrome/browser/ui/views/toolbar/pinned_action_toolbar_button.h"
#include "chrome/browser/ui/views/toolbar/pinned_toolbar_actions_container.h"
#include "chrome/browser/ui/views/toolbar/toolbar_view.h"
#include "third_party/skia/include/core/SkRRect.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/color/color_provider.h"
#include "ui/events/event.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/size_f.h"
#include "ui/views/controls/highlight_path_generator.h"
#include "ui/views/layout/flex_layout.h"
#include "ui/views/layout/layout_manager.h"
#include "ui/views/layout/layout_manager_base.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/view_targeter.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"

namespace zelium::sidebar_toolbar_internal {

namespace {

// The space between a zone's items: the toolbar's own in the first row.
int GetZoneSpacing(Zone zone) {
  switch (zone) {
    case Zone::kTopNear:
    case Zone::kTopFar:
      return GetLayoutConstant(LayoutConstant::kToolbarIconDefaultMargin);
    case Zone::kFootStart:
    case Zone::kFootCenter:
    case Zone::kFootEnd:
    case Zone::kAboveFoot:
      return kSidebarFootItemSpacing;
  }
}

// Whether `view` is a button that may be dragged while it is disabled, as
// forward is most of the time. See SidebarZone::TargetForRect().
bool IsMovableWhenDisabled(const views::View* view) {
  switch (view->GetID()) {
    case VIEW_ID_BACK_BUTTON:
    case VIEW_ID_FORWARD_BUTTON:
    case VIEW_ID_RELOAD_BUTTON:
    case VIEW_ID_HOME_BUTTON:
      return true;
    default:
      return false;
  }
}

}  // namespace

DEFINE_UI_CLASS_PROPERTY_KEY(bool, kIgnoredBySidebarKey, false)

BrowserView* GetBrowserViewOf(const views::View& view) {
  const views::Widget* const widget = view.GetWidget();
  return widget ? BrowserView::GetBrowserViewForNativeWindow(
                      widget->GetNativeWindow())
                : nullptr;
}

SidebarZone::SidebarZone(Zone zone, PinnedToolbarActionsContainer* actions)
    : zone_(zone), spacing_(GetZoneSpacing(zone)) {
  actions_.SetView(actions);
  auto* const flex = SetLayoutManager(std::make_unique<views::FlexLayout>());
  flex->SetOrientation(views::LayoutOrientation::kHorizontal)
      .SetCrossAxisAlignment(views::LayoutAlignment::kCenter)
      .SetCollapseMargins(true)
      // Every zone has its items at its very ends: the room the strip's
      // layout gives a zone is the room of its items, at the strip's edge
      // inset (SetItemsBounds()).
      .SetIgnoreDefaultMainAxisMargins(true)
      .SetDefault(views::kMarginsKey, gfx::Insets::VH(0, spacing_));
  // Shift the cross-axis center toward the inner edge by half of
  // (kSidebarEdgeInset - kSidebarInnerGap) = 2 DIP: toolbar buttons sit
  // kSidebarEdgeInset (8 DIP) from the outer edge and kSidebarInnerGap
  // (4 DIP) from the inner neighbor while taller items like WorkspaceSwitcher
  // (30 DIP) still stay unclipped and share the same vertical midline.
  constexpr int kVerticalShift = kSidebarEdgeInset - kSidebarInnerGap;
  switch (zone) {
    case Zone::kTopNear:
    case Zone::kTopFar:
      flex->SetInteriorMargin(gfx::Insets::TLBR(kVerticalShift, 0, 0, 0));
      break;
    case Zone::kFootStart:
    case Zone::kFootCenter:
    case Zone::kFootEnd:
      flex->SetInteriorMargin(gfx::Insets::TLBR(0, 0, kVerticalShift, 0));
      break;
    case Zone::kAboveFoot:
      break;
  }
  SetEventTargeter(std::make_unique<views::ViewTargeter>(this));
  SetProperty(views::kViewIgnoredByLayoutKey, true);
}

SidebarZone::~SidebarZone() {
  RestorePinnedButtons();
}

void SidebarZone::RestorePinnedButtons() {
  auto* const actions =
      static_cast<PinnedToolbarActionsContainer*>(actions_.view());
  if (!actions) {
    return;
  }
  // The toolbar's zones; only this one once it left the toolbar.
  std::vector<views::View*> zones;
  if (parent()) {
    for (views::View* const child : parent()->children()) {
      if (views::IsViewClass<SidebarZone>(child)) {
        zones.push_back(child);
      }
    }
  } else {
    zones.push_back(this);
  }
  for (views::View* const zone : zones) {
    // Picked first: each one returned leaves the zone's children.
    std::vector<PinnedActionToolbarButton*> buttons;
    for (views::View* const child : zone->children()) {
      if (auto* const button =
              views::AsViewClass<PinnedActionToolbarButton>(child)) {
        buttons.push_back(button);
      }
    }
    for (PinnedActionToolbarButton* const button : buttons) {
      ReturnToolbarButtonToActionsContainer(*actions, *button);
    }
  }
}

void SidebarZone::ViewHierarchyChanged(
    const views::ViewHierarchyChangedDetails& details) {
  views::View::ViewHierarchyChanged(details);
  if (details.child == this && details.is_add) {
    toolbar_observation_.Reset();
    toolbar_observation_.Observe(details.parent);
  }
}

void SidebarZone::OnViewHierarchyWillBeDeleted(views::View* observed_view) {
  toolbar_observation_.Reset();
  RestorePinnedButtons();
}

views::View* SidebarZone::GetDisabledItemAt(const gfx::Point& point) const {
  for (views::View* const child : children()) {
    if (child->GetVisible() && !child->GetEnabled() &&
        IsMovableWhenDisabled(child) &&
        child->GetMirroredBounds().Contains(point)) {
      return child;
    }
  }
  return nullptr;
}

const views::FlexLayout& SidebarZone::layout() const {
  return *static_cast<const views::FlexLayout*>(GetLayoutManager());
}

void SidebarZone::SetMainAxisAlignment(views::LayoutAlignment alignment) {
  auto* const flex = static_cast<views::FlexLayout*>(GetLayoutManager());
  if (flex->main_axis_alignment() != alignment) {
    flex->SetMainAxisAlignment(alignment);
  }
}

bool SidebarZone::aligned_to_end() const {
  return layout().main_axis_alignment() == views::LayoutAlignment::kEnd;
}

bool SidebarZone::DoesIntersectRect(const views::View* target,
                                    const gfx::Rect& rect) const {
  // `rect` is where things are on screen, mirrored in RTL.
  return std::ranges::any_of(children(), [&](const views::View* child) {
    return child->GetVisible() && child->GetMirroredBounds().Intersects(rect);
  });
}

views::View* SidebarZone::TargetForRect(views::View* root,
                                        const gfx::Rect& rect) {
  views::View* const target =
      views::ViewTargeterDelegate::TargetForRect(root, rect);
  return target && target->parent() == this && !target->GetEnabled() &&
                 IsMovableWhenDisabled(target)
             ? this
             : target;
}

bool SidebarZone::OnMousePressed(const ui::MouseEvent& event) {
  return GetDisabledItemAt(event.location()) != nullptr;
}

BEGIN_METADATA(SidebarZone)
END_METADATA

ItemPlace::ItemPlace(views::View* item, Zone home_zone)
    : home_zone_(home_zone) {
  item_.SetView(item);
  SetVisible(false);
  SetProperty(views::kViewIgnoredByLayoutKey, true);
}

ItemPlace::~ItemPlace() = default;

BEGIN_METADATA(ItemPlace)
END_METADATA

ItemSlot::ItemSlot(const views::View& item)
    : plate_(views::HighlightPathGenerator::GetRoundRectForView(&item).value_or(
          gfx::RRectF(gfx::RectF(gfx::SizeF(item.size())),
                      ChromeLayoutProvider::Get()->GetCornerRadiusMetric(
                          views::Emphasis::kHigh,
                          item.size())))) {
  SetPreferredSize(item.size());
  if (const gfx::Insets* const margins = item.GetProperty(views::kMarginsKey)) {
    SetProperty(views::kMarginsKey, *margins);
  }
  SetCanProcessEventsWithinSubtree(false);
}

ItemSlot::~ItemSlot() = default;

void ItemSlot::OnPaint(gfx::Canvas* canvas) {
  const ui::ColorProvider* const colors = GetColorProvider();
  if (!colors) {
    return;
  }
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setColor(colors->GetColor(kColorToolbarInkDropHover));
  canvas->sk_canvas()->drawRRect(static_cast<SkRRect>(plate_), flags);
}

BEGIN_METADATA(ItemSlot)
END_METADATA

const views::View* GetAddressView(ToolbarView& toolbar) {
  const views::View* const location_bar = toolbar.location_bar_view();
  if (location_bar && location_bar->parent() != &toolbar) {
    if (const views::View* const placeholder =
            GetPowerbarPlaceholder(toolbar)) {
      return placeholder;
    }
  }
  return location_bar;
}

Slot GetSlot(ToolbarView& toolbar,
             const views::View* child,
             size_t child_index,
             std::optional<size_t> address_index) {
  if (views::IsViewClass<SidebarZone>(child) ||
      views::IsViewClass<ItemPlace>(child)) {
    return Slot::kOwn;
  }
  if (IsWorkspaceSwitcherPart(child)) {
    return Slot::kSpaces;
  }
  if (child == GetAddressView(toolbar)) {
    return Slot::kAddress;
  }
  if (child->GetID() == VIEW_ID_APP_MENU) {
    return Slot::kAppMenu;
  }
  if (child == toolbar.avatar_toolbar_button()) {
    return Slot::kAvatar;
  }
  // The collapse button follows the app menu when the strip is on the right.
  if (child->GetID() == VIEW_ID_COLLAPSE_VERTICAL_TABS_BUTTON) {
    return Slot::kCollapse;
  }
  if (child == toolbar.overflow_button()) {
    return Slot::kOverflow;
  }
  return address_index && child_index > *address_index ? Slot::kFootItem
                                                       : Slot::kTopItem;
}

const views::LayoutManagerBase& GetToolbarLayout(const ToolbarView& toolbar) {
  return *static_cast<const views::LayoutManagerBase*>(
      toolbar.GetLayoutManager());
}

SidebarZone* FindZone(const ToolbarView& toolbar, Zone zone) {
  for (views::View* const child : toolbar.children()) {
    if (auto* const candidate = views::AsViewClass<SidebarZone>(child);
        candidate && candidate->zone() == zone) {
      return candidate;
    }
  }
  return nullptr;
}

bool CanBeVisibleInParent(const views::View& view) {
  const views::View* const parent = view.parent();
  const views::LayoutManager* const layout =
      parent ? parent->GetLayoutManager() : nullptr;
  return layout ? static_cast<const views::LayoutManagerBase*>(layout)
                      ->CanBeVisible(&view)
                : view.GetVisible();
}

PinnedToolbarActionsContainer* FindActionsContainer(
    const ToolbarView& toolbar) {
  for (views::View* const child : toolbar.children()) {
    if (auto* const actions =
            views::AsViewClass<PinnedToolbarActionsContainer>(child)) {
      return actions;
    }
    if (!views::IsViewClass<SidebarZone>(child)) {
      continue;
    }
    for (views::View* const item : child->children()) {
      if (auto* const actions =
              views::AsViewClass<PinnedToolbarActionsContainer>(item)) {
        return actions;
      }
    }
  }
  return nullptr;
}

bool IsLaidOut(const views::View& child) {
  return child.GetVisible() &&
         !child.GetProperty(views::kViewIgnoredByLayoutKey);
}

bool IsAboveFootShown(const ToolbarView& toolbar) {
  const SidebarZone* const zone = FindZone(toolbar, Zone::kAboveFoot);
  return zone && std::ranges::any_of(zone->children(), [](const views::View*
                                                              child) {
           return IsLaidOut(*child) && child->GetPreferredSize().width() > 0;
         });
}

}  // namespace zelium::sidebar_toolbar_internal
