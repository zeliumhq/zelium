// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/frame/zelium/sidebar_toolbar.h"

#include <algorithm>
#include <array>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/memory/raw_ref.h"
#include "base/no_destructor.h"
#include "build/build_config.h"
#if BUILDFLAG(IS_LINUX)
#include "chrome/browser/net/zelium_profile_network.h"
#endif
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/view_ids.h"
#include "chrome/browser/ui/views/frame/browser_frame_view.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/browser_widget.h"
#include "chrome/browser/ui/views/frame/custom_corners_background.h"
#include "chrome/browser/ui/views/frame/top_container_view.h"
#include "chrome/browser/ui/views/frame/vertical_tab_strip_region_view.h"
#include "chrome/browser/ui/views/frame/zelium/address_icons.h"
#include "chrome/browser/ui/views/frame/zelium/powerbar.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_surface.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_toolbar_drag.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_toolbar_items.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_toolbar_motion.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_toolbar_zones.h"
#include "chrome/browser/ui/views/frame/zelium/toolbar_place.h"
#include "chrome/browser/ui/views/frame/zelium/top_bar_over_page.h"
#include "chrome/browser/ui/views/frame/zelium/window_controls.h"
#include "chrome/browser/ui/views/frame/zelium/workspace_switcher.h"
#include "chrome/browser/ui/views/infobars/infobar_container_view.h"
#include "chrome/browser/ui/views/toolbar/overflow_button.h"
#include "chrome/browser/ui/views/toolbar/pinned_action_toolbar_button.h"
#include "chrome/browser/ui/views/toolbar/pinned_toolbar_actions_container.h"
#include "chrome/browser/ui/views/toolbar/toolbar_view.h"
#include "components/prefs/pref_change_registrar.h"
#include "components/prefs/pref_service.h"
#include "ui/actions/actions.h"
#include "ui/base/class_property.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/background.h"
#include "ui/views/bubble/bubble_keep_in_window.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/resize_area.h"
#include "ui/views/layout/animating_layout_manager.h"
#include "ui/views/layout/flex_layout.h"
#include "ui/views/layout/flex_layout_types.h"
#include "ui/views/layout/layout_manager_base.h"
#include "ui/views/layout/layout_types.h"
#include "ui/views/view.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/view_targeter.h"
#include "ui/views/view_targeter_delegate.h"
#include "ui/views/view_tracker.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"

// The toolbar's way into the strip and back, and what the rest of the browser
// asks of it (sidebar_toolbar.h). Its parts are in sidebar_toolbar_zones.h
// (the zones and what the strip adds to the toolbar), sidebar_toolbar_items.h
// (which item is in which zone), sidebar_toolbar_motion.h and
// sidebar_toolbar_drag.h (the drag of the items), and its layout is in
// sidebar_toolbar_layout.cc.

namespace zelium {
class ToolbarPlaceWatcher;
}  // namespace zelium

DEFINE_UI_CLASS_PROPERTY_TYPE(zelium::ToolbarPlaceWatcher*)

namespace zelium {

using sidebar_toolbar_internal::AbortItemDrag;
using sidebar_toolbar_internal::AdoptItems;
using sidebar_toolbar_internal::ArrangeZones;
using sidebar_toolbar_internal::AttachItemDragger;
using sidebar_toolbar_internal::CanBeVisibleInParent;
using sidebar_toolbar_internal::ClearItemTransform;
using sidebar_toolbar_internal::DetachItemDragger;
using sidebar_toolbar_internal::DropDraggedItem;
using sidebar_toolbar_internal::FindActionsContainer;
using sidebar_toolbar_internal::FindZone;
using sidebar_toolbar_internal::IsDraggingItemIn;
using sidebar_toolbar_internal::ItemPlace;
using sidebar_toolbar_internal::kIgnoredBySidebarKey;
using sidebar_toolbar_internal::kStripFlexKey;
using sidebar_toolbar_internal::kTopToolbarFlexKey;
using sidebar_toolbar_internal::kZones;
using sidebar_toolbar_internal::SetMenusOpenOnRelease;
using sidebar_toolbar_internal::SetOpensOnRelease;
using sidebar_toolbar_internal::SidebarZone;
using sidebar_toolbar_internal::Zone;
using sidebar_toolbar_internal::ZoneMotion;

namespace {

DEFINE_UI_CLASS_PROPERTY_KEY(bool, kToolbarInSidebarKey, false)
// Index of the toolbar among the top container's children, to put it back.
DEFINE_UI_CLASS_PROPERTY_KEY(int, kTopContainerIndexKey, 0)

// The toolbar spans the whole strip but only its rows take events: the tabs
// between them stay reachable.
class SidebarToolbarTargeterDelegate : public views::ViewTargeterDelegate {
 public:
  bool DoesIntersectRect(const views::View* target,
                         const gfx::Rect& rect) const override {
    const gfx::Insets insets = GetSidebarToolbarInsets(*target);
    const gfx::Rect top(0, 0, target->width(), insets.top());
    const gfx::Rect foot(0, target->height() - insets.bottom(), target->width(),
                         insets.bottom());
    return rect.Intersects(top) || rect.Intersects(foot);
  }
};

SidebarToolbarTargeterDelegate& GetTargeterDelegate() {
  static base::NoDestructor<SidebarToolbarTargeterDelegate> delegate;
  return *delegate;
}

// The toolbar `view` is in, or is; null when it is in none.
ToolbarView* FindToolbarOf(views::View* view) {
  for (; view; view = view->parent()) {
    if (auto* const toolbar = views::AsViewClass<ToolbarView>(view)) {
      return toolbar;
    }
  }
  return nullptr;
}

// The toolbar's own child with `id`. Not View::GetViewByID(), which looks
// through the location bar and the zones too.
views::View* FindToolbarChild(const ToolbarView& toolbar, int id) {
  const auto child = std::ranges::find_if(
      toolbar.children(),
      [id](const views::View* candidate) { return candidate->GetID() == id; });
  return child == toolbar.children().end() ? nullptr : child->get();
}

// Ends what the strip does with `button`, one of Chromium's pinned buttons,
// and takes back what it set on it, see ReturnToolbarButtonToActionsContainer()
// in sidebar_toolbar.h. Leaves the button where it is and returns its parent.
views::View* ReleaseFromStrip(PinnedActionToolbarButton& button) {
  views::View* const parent = button.parent();
  // A drag of it ends while it still is in its zone, with its slot there.
  DropDraggedItem(button);
  ToolbarView* const toolbar = FindToolbarOf(parent);
  if (toolbar) {
    if (ZoneMotion* const motion = ZoneMotion::GetIfExists(*toolbar)) {
      motion->Forget(&button);
    }
  }
  // Only what is set: a cleared property tells the button's observers all
  // the same, and the top toolbar's removal of a button comes here too.
  ClearItemTransform(button);
  if (button.GetProperty(views::kViewIgnoredByLayoutKey)) {
    button.ClearProperty(views::kViewIgnoredByLayoutKey);
  }
  if (button.GetProperty(kIgnoredBySidebarKey)) {
    button.ClearProperty(kIgnoredBySidebarKey);
  }
  // Chromium gives its pinned buttons no flex rule of their own, see
  // GetPinnedButtonFlex(). One the top toolbar had was kept as the button
  // joined its zone, as SetStripFlexRules() keeps those of the others.
  if (const views::FlexSpecification* const flex =
          button.GetProperty(kTopToolbarFlexKey)) {
    button.SetProperty(views::kFlexBehaviorKey, *flex);
    button.ClearProperty(kTopToolbarFlexKey);
  } else if (button.GetProperty(views::kFlexBehaviorKey)) {
    button.ClearProperty(views::kFlexBehaviorKey);
  }
  if (button.GetProperty(kStripFlexKey)) {
    button.ClearProperty(kStripFlexKey);
  }
  SetOpensOnRelease(&button, false);
  if (views::IsViewClass<SidebarZone>(parent)) {
    // The zone's layout may have hidden it for lack of room. A button that
    // hid itself stays hidden.
    button.SetVisible(CanBeVisibleInParent(button));
    // Its zone is narrower without it.
    if (toolbar) {
      toolbar->InvalidateLayout();
    }
  }
  return parent;
}

// Puts the items back where their places are among the toolbar's children
// and the pinned buttons into Chromium's container, and removes what the
// strip added to the toolbar.
void ReturnItems(ToolbarView& toolbar) {
  AbortItemDrag(toolbar);
  ZoneMotion::For(toolbar).Stop();

  // Before the zones go, which give nothing back themselves (SidebarZone):
  // Chromium's container owns them, in its own order. Every pinned button a
  // zone has, not only those of the actions still pinned, which the
  // container's lists may point to too, and those still pinned in the order
  // of Chromium's list.
  if (PinnedToolbarActionsContainer* const actions =
          FindActionsContainer(toolbar)) {
    std::vector<PinnedActionToolbarButton*> buttons;
    for (const Zone zone : kZones) {
      if (SidebarZone* const view = FindZone(toolbar, zone)) {
        for (views::View* const child : view->children()) {
          if (auto* const button =
                  views::AsViewClass<PinnedActionToolbarButton>(child)) {
            buttons.push_back(button);
          }
        }
      }
    }
    for (PinnedActionToolbarButton* const button : buttons) {
      ReturnToolbarButtonToActionsContainer(*actions, *button);
    }
    size_t index = 0;
    for (const actions::ActionId id : actions->PinnedActionIds()) {
      views::View* const button = actions->GetButtonFor(id);
      if (button && button->parent() == actions) {
        actions->ReorderChildView(button, index++);
      }
    }
    actions->ClearProperty(views::kViewIgnoredByLayoutKey);
    // They are there at once, as the toolbar moves at once.
    actions->GetAnimatingLayoutManager()->ResetLayout();
  }

  std::vector<ItemPlace*> places;
  std::vector<views::View*> own;
  for (views::View* const child : toolbar.children()) {
    if (auto* const place = views::AsViewClass<ItemPlace>(child)) {
      places.push_back(place);
    } else if (views::IsViewClass<SidebarZone>(child) ||
               IsWorkspaceSwitcherPart(child)) {
      own.push_back(child);
    }
  }
  const auto to_toolbar = [&toolbar](views::View* item, size_t index) {
    if (views::IsViewClass<SidebarZone>(item->parent())) {
      item->SetVisible(CanBeVisibleInParent(*item));
    }
    toolbar.AddChildViewAt(item, index);
  };
  for (ItemPlace* const place : places) {
    if (views::View* const item = place->item()) {
      // The workspaces' dots and plus are the strip's: the top toolbar has
      // none, and AddZones() makes new ones.
      if (IsWorkspaceSwitcherPart(item)) {
        item->parent()->RemoveChildViewT(item);
      } else {
        to_toolbar(item, toolbar.GetIndexOf(place).value());
      }
    }
    toolbar.RemoveChildViewT(place);
  }
  for (views::View* const view : own) {
    // Nothing of the toolbar's goes with a zone.
    while (!view->children().empty()) {
      views::View* const child = view->children().front();
      if (IsWorkspaceSwitcherPart(child)) {
        view->RemoveChildViewT(child);
      } else {
        to_toolbar(child, toolbar.children().size());
      }
    }
    toolbar.RemoveChildViewT(view);
  }
}

bool ShouldBeInSidebar(BrowserView& browser_view) {
  // The toolbar tab strip is checked too: switching to it from the vertical
  // strip reaches the browser view before the vertical strip goes away.
  if (!browser_view.GetIsNormalType() ||
      !browser_view.ShouldDrawVerticalTabStrip() ||
      browser_view.ShouldDrawToolbarTabStrip() ||
      !browser_view.toolbar()->location_bar_view()) {
    return false;
  }
  // The user's choice of a bar across the top of the window. In compact
  // mode too, where the bar is Helium's top chrome: at the top edge, or
  // always with "Always show the top bar". See docs/top-bar.md.
  if (browser_view.GetProfile()->GetPrefs()->GetBoolean(kToolbarOnTopPref)) {
    return false;
  }
  // A hidden sidebar keeps it and comes over the page with it, see
  // sidebar_hide.h.
  return true;
}

// In the top toolbar back and reload never give up their place, and the
// collapse button goes with the rest of Chromium's responsive buttons when
// the toolbar is short of room. In the strip the collapse button is what
// closes the strip, and it keeps its place; a row too narrow for all its
// buttons lets back, forward and reload go one by one: forward, then reload,
// then back.
void SetStripFlexRules(ToolbarView& toolbar, bool in_strip) {
  const auto give_way = [](int order) {
    return views::FlexSpecification(
               views::LayoutOrientation::kHorizontal,
               views::MinimumFlexSizeRule::kPreferredSnapToZero,
               views::MaximumFlexSizeRule::kPreferred)
        .WithOrder(order);
  };
  // The layout gives room to lower orders first.
  const std::array<std::pair<int, views::FlexSpecification>, 5> rules = {{
      {VIEW_ID_COLLAPSE_VERTICAL_TABS_BUTTON,
       views::FlexSpecification(views::LayoutOrientation::kHorizontal,
                                views::MinimumFlexSizeRule::kPreferred,
                                views::MaximumFlexSizeRule::kPreferred)},
      {VIEW_ID_BACK_BUTTON, give_way(1)},
      {VIEW_ID_RELOAD_BUTTON, give_way(2)},
      {VIEW_ID_FORWARD_BUTTON, give_way(3)},
      // Keep the profile button accessible on narrow strips. Show the
      // complete interface name when it fits, otherwise just the avatar.
      {VIEW_ID_AVATAR_BUTTON,
       views::FlexSpecification(views::LayoutOrientation::kHorizontal,
                                views::MinimumFlexSizeRule::kPreferredSnapToMinimum,
                                views::MaximumFlexSizeRule::kPreferred)
           .WithOrder(2)},
  }};
  for (const auto& [id, rule] : rules) {
    if (id == VIEW_ID_AVATAR_BUTTON) {
#if BUILDFLAG(IS_LINUX)
      const auto* browser = sidebar_toolbar_internal::GetBrowserViewOf(toolbar);
      if (in_strip &&
          (!browser || !ProfileNetwork::IsProtected(browser->GetProfile()))) {
        continue;
      }
#else
      continue;
#endif
    }
    views::View* const button = FindToolbarChild(toolbar, id);
    if (!button) {
      continue;
    }
    if (!in_strip) {
      if (!button->GetProperty(kStripFlexKey)) {
        continue;
      }
      button->ClearProperty(kStripFlexKey);
      // A button that had no rule of its own goes back to the layout's.
      if (const views::FlexSpecification* const flex =
              button->GetProperty(kTopToolbarFlexKey)) {
        button->SetProperty(views::kFlexBehaviorKey, *flex);
        button->ClearProperty(kTopToolbarFlexKey);
      } else {
        button->ClearProperty(views::kFlexBehaviorKey);
      }
      continue;
    }
    // Once: a second call would keep the strip's rule as the toolbar's.
    if (button->GetProperty(kStripFlexKey)) {
      continue;
    }
    button->SetProperty(kStripFlexKey, true);
    if (const views::FlexSpecification* const flex =
            button->GetProperty(views::kFlexBehaviorKey)) {
      button->SetProperty(kTopToolbarFlexKey, *flex);
    }
    button->SetProperty(views::kFlexBehaviorKey, rule);
  }
}

void MoveToSidebar(ToolbarView& toolbar,
                   TopContainerView& top_container,
                   VerticalTabStripRegionView& region) {
  toolbar.SetProperty(
      kTopContainerIndexKey,
      static_cast<int>(top_container.GetIndexOf(&toolbar).value_or(
          top_container.children().size())));
  toolbar.SetProperty(kToolbarInSidebarKey, true);
  // Moving rather than removing keeps the toolbar in the widget: its children
  // don't see a RemovedFromWidget() and an AddedToWidget(). Below the strip's
  // resize area, which takes events over the rows too.
  const auto resize_area =
      std::ranges::find_if(region.children(), [](const views::View* child) {
        return views::IsViewClass<views::ResizeArea>(child);
      });
  region.AddChildViewAt(
      &toolbar, static_cast<size_t>(resize_area - region.children().begin()));
  toolbar.SetEventTargeter(
      std::make_unique<views::ViewTargeter>(&GetTargeterDelegate()));
  // The strip paints the surface.
  toolbar.SetBackground(nullptr);
  // Bubbles of the address field and the foot open toward the page.
  toolbar.SetProperty(views::kKeepAnchoredBubblesInWindowKey, true);
  // There is no overflow in the strip: its buttons are in the zones.
  if (views::Button* const overflow = toolbar.overflow_button()) {
    views::ManualLayoutUtil(
        static_cast<views::LayoutManagerBase*>(toolbar.GetLayoutManager()))
        .SetViewHidden(overflow, true);
  }
  // Before the buttons leave the toolbar, which is where it looks for them.
  SetStripFlexRules(toolbar, true);
  // A fade of Chromium's container that the top toolbar started, as that of
  // a button unpinned there, is over at once: AdoptItems() takes the pinned
  // buttons out of a container that is at rest, and the fading one, which it
  // leaves there, is hidden before the container's own removal of it comes.
  if (PinnedToolbarActionsContainer* const actions =
          FindActionsContainer(toolbar)) {
    actions->GetAnimatingLayoutManager()->ResetLayout();
  }
  AdoptItems(toolbar);
  ArrangeZones(toolbar);
  AttachItemDragger(toolbar);
}

// Takes back what the strip did to the toolbar's items and children: they
// go back to their places among its children and into Chromium's container,
// what the strip added goes, and the toolbar is no longer the strip's. Leaves
// the toolbar itself where it is, with the strip's look.
void LeaveStrip(ToolbarView& toolbar) {
  DetachItemDragger(toolbar);
  ReturnItems(toolbar);
  SetMenusOpenOnRelease(toolbar, false);
  SetStripFlexRules(toolbar, false);
  for (views::View* const child : toolbar.children()) {
    if (child->GetProperty(kIgnoredBySidebarKey)) {
      child->ClearProperty(kIgnoredBySidebarKey);
      child->ClearProperty(views::kViewIgnoredByLayoutKey);
    }
  }
  toolbar.ClearProperty(kToolbarInSidebarKey);
  toolbar.ClearProperty(views::kKeepAnchoredBubblesInWindowKey);
}

void MoveToTopContainer(BrowserView& browser_view,
                        ToolbarView& toolbar,
                        TopContainerView& top_container) {
  LeaveStrip(toolbar);
  // Its interior margin comes with the surface (UpdateSidebarToolbar()).
  static_cast<views::FlexLayout*>(toolbar.GetLayoutManager())
      ->SetMainAxisAlignment(views::LayoutAlignment::kStart);
  toolbar.SetEventTargeter(nullptr);
  toolbar.SetBackground(std::make_unique<CustomCornersBackground>(
      toolbar, browser_view,
      /*primary_color=*/CustomCornersBackground::ToolbarTheme(),
      /*corner_color=*/CustomCornersBackground::FrameTheme()));
  const size_t index =
      std::min(static_cast<size_t>(
                   std::max(0, toolbar.GetProperty(kTopContainerIndexKey))),
               top_container.children().size());
  top_container.AddChildViewAt(&toolbar, index);
}

}  // namespace

// Moves the toolbar when the user changes where it is to be. Owned by the
// browser view, so it goes before the profile does.
class ToolbarPlaceWatcher {
 public:
  explicit ToolbarPlaceWatcher(BrowserView& browser_view)
      : browser_view_(browser_view) {
    pref_registrar_.Init(browser_view.GetProfile()->GetPrefs());
    pref_registrar_.Add(kToolbarOnTopPref,
                        base::BindRepeating(&ToolbarPlaceWatcher::Update,
                                            base::Unretained(this)));
    pref_registrar_.Add(kToolbarZonesPref,
                        base::BindRepeating(&ToolbarPlaceWatcher::UpdateZones,
                                            base::Unretained(this)));
    pref_registrar_.Add(
        kWindowControlsPref,
        base::BindRepeating(&ToolbarPlaceWatcher::UpdateWindowButtons,
                            base::Unretained(this)));
  }
  ToolbarPlaceWatcher(const ToolbarPlaceWatcher&) = delete;
  ToolbarPlaceWatcher& operator=(const ToolbarPlaceWatcher&) = delete;
  ~ToolbarPlaceWatcher() = default;

  // The strip the toolbar moves into; a window gets a new one when the tab
  // strip changes its mode.
  void set_region(VerticalTabStripRegionView* region) {
    region_.SetView(region);
  }

 private:
  void Update() {
    if (views::View* const region = region_.view()) {
      UpdateSidebarToolbar(*browser_view_,
                           static_cast<VerticalTabStripRegionView*>(region));
    }
#if BUILDFLAG(IS_MAC)
    // AppKit centers the window buttons in a title bar as tall as the
    // toolbar's row, and asks for that height again only when it lays the
    // title bar out anew. It does by itself after fullscreen.
    const BrowserWidget* const widget = browser_view_->browser_widget();
    if (BrowserFrameView* const frame_view =
            widget ? widget->GetFrameView() : nullptr;
        frame_view && !browser_view_->IsFullscreen()) {
      frame_view->OnTabStripStateChanged();
    }
#endif
  }

  // The user turned the window buttons on or off: zelium's come or go with
  // the toolbar in the strip, and the frame's with the toolbar on top.
  void UpdateWindowButtons() {
    Update();
    if (BrowserFrameView* const frame_view =
            browser_view_->browser_widget()
                ? browser_view_->browser_widget()->GetFrameView()
                : nullptr) {
      frame_view->InvalidateLayout();
      frame_view->SchedulePaint();
    }
    // The strip's first row gets the buttons' room back or leaves it them.
    if (ToolbarView* const toolbar = browser_view_->toolbar()) {
      toolbar->InvalidateLayout();
    }
    browser_view_->InvalidateLayout();
  }

  // The user moved a button, in this window or in another.
  void UpdateZones() {
    ToolbarView* const toolbar = browser_view_->toolbar();
    // A drag here arranges the zones when it is over.
    if (toolbar && toolbar->GetProperty(kToolbarInSidebarKey) &&
        !IsDraggingItemIn(toolbar)) {
      ArrangeZones(*toolbar);
      toolbar->InvalidateLayout();
    }
  }

  const raw_ref<BrowserView> browser_view_;
  views::ViewTracker region_;
  PrefChangeRegistrar pref_registrar_;
};

DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(ToolbarPlaceWatcher, kToolbarPlaceWatcherKey)

bool IsToolbarInSidebar(const views::View* toolbar) {
  return toolbar && toolbar->GetProperty(kToolbarInSidebarKey);
}

bool IsToolbarInSidebar(const BrowserView* browser_view) {
  return browser_view && IsToolbarInSidebar(browser_view->toolbar());
}

bool IsNothingAbovePage(BrowserView& browser_view) {
  const auto shows = [](const views::View* view) {
    return view && view->GetVisible() && view->height() > 0;
  };
  // The top bar slides over the page, which stays as with the bar hidden.
  if (IsTopBarOverPage(&browser_view)) {
    return !shows(browser_view.infobar_container());
  }
  return IsToolbarInSidebar(&browser_view) &&
         !shows(browser_view.top_container()) &&
         !shows(browser_view.infobar_container());
}

void UpdateSidebarToolbar(BrowserView& browser_view,
                          VerticalTabStripRegionView* region) {
  ToolbarView* const toolbar = browser_view.toolbar();
  TopContainerView* const top_container = browser_view.top_container();
  // Nothing to do before the window is built: the region calls this from its
  // constructor, and the toolbar gets its children when added to the widget.
  if (!toolbar || !top_container || !region ||
      region->parent() != &browser_view || !browser_view.GetWidget()) {
    return;
  }

  if (!browser_view.GetProperty(kToolbarPlaceWatcherKey)) {
    browser_view.SetProperty(
        kToolbarPlaceWatcherKey,
        std::make_unique<ToolbarPlaceWatcher>(browser_view));
  }
  browser_view.GetProperty(kToolbarPlaceWatcherKey)->set_region(region);
  // The address field's icons come while the pointer is over the strip.
  WatchStripForAddressIcons(*region, browser_view);

  const bool in_sidebar = toolbar->parent() == region;
  const bool should_be_in_sidebar = ShouldBeInSidebar(browser_view);
  if (in_sidebar != should_be_in_sidebar) {
    // The address field goes with the toolbar, as one of its children.
    HidePowerbar(browser_view);
  }
  bool moved = false;
  if (should_be_in_sidebar && !in_sidebar) {
    // Only move a toolbar that is where the browser view put it.
    if (toolbar->parent() == top_container) {
      MoveToSidebar(*toolbar, *top_container, *region);
      moved = true;
    }
  } else if (in_sidebar && !should_be_in_sidebar) {
    MoveToTopContainer(browser_view, *toolbar, *top_container);
    moved = true;
  }
  // Off before the surface's theme change, which mustn't reach a bar that is
  // on its way out. On after it: the surface decides how far the buttons are
  // from the window's edge. This also runs when the strip changes sides.
  const bool now_in_sidebar = toolbar->parent() == region;
  // zelium's buttons are also those of the top bar that slides over the
  // page, see top_bar_over_page.h.
  const bool window_controls =
      now_in_sidebar || IsTopBarOverPage(&browser_view);
  if (!window_controls) {
    UpdateWindowControls(browser_view, false);
  }
  const bool surface_changed = UpdateSidebarSurface(browser_view);
  if (window_controls) {
    UpdateWindowControls(browser_view, true);
  }
  // The browser view sizes the top container from the toolbar's height
  // before the toolbar lays out and sets its margin, so a toolbar that comes
  // to the top, or stays there as the surface comes or goes, has the margin
  // that sizes it now: not the strip's, and not Helium's in a bar beside the
  // sidebar (GetToolbarInteriorMargin()). ToolbarView::LayoutCommon() then
  // keeps it.
  if (!now_in_sidebar && (moved || surface_changed)) {
    static_cast<views::FlexLayout*>(toolbar->GetLayoutManager())
        ->SetInteriorMargin(GetToolbarInteriorMargin(*toolbar));
  }
  if (!moved) {
    return;
  }

  // The field has no words at the site's icon while it is in the strip.
  OnAddressMoved(*region);
  toolbar->InvalidateLayout();
  region->InvalidateLayout();
  browser_view.InvalidateLayout();
  // The frame hides or shows its window buttons.
  BrowserFrameView* const frame_view =
      browser_view.browser_widget()
          ? browser_view.browser_widget()->GetFrameView()
          : nullptr;
  if (frame_view) {
    frame_view->InvalidateLayout();
    frame_view->SchedulePaint();
  }
}

void TearDownSidebarToolbar(BrowserView& browser_view) {
  ToolbarView* const toolbar = browser_view.toolbar();
  if (IsToolbarInSidebar(toolbar)) {
    LeaveStrip(*toolbar);
  }
}

bool IsToolbarItemDragged(const BrowserView& browser_view) {
  return IsDraggingItemIn(browser_view.toolbar());
}

views::View* FindSidebarToolbar(const views::View& region) {
  for (views::View* const child : region.children()) {
    if (IsToolbarInSidebar(child)) {
      return child;
    }
  }
  return nullptr;
}

std::optional<bool> IsSidebarToolbarCaption(const views::View& region,
                                            const gfx::Point& point) {
  auto* const toolbar =
      views::AsViewClass<ToolbarView>(FindSidebarToolbar(region));
  if (!toolbar) {
    return std::nullopt;
  }
  const gfx::Rect toolbar_bounds = toolbar->GetMirroredBounds();
  gfx::Point in_toolbar = point;
  if (!toolbar_bounds.IsEmpty()) {
    in_toolbar.set_x(std::clamp(point.x(), toolbar_bounds.x(),
                                toolbar_bounds.right() - 1));
  }
  if (!region.IsHitInView(toolbar, in_toolbar)) {
    return std::nullopt;
  }
  return toolbar->IsPositionInWindowCaption(
      views::View::ConvertPointToTarget(&region, toolbar, in_toolbar));
}

bool CanToolbarButtonBeVisible(const views::View& button) {
  return CanBeVisibleInParent(button);
}

void ReturnToolbarButtonToActionsContainer(
    PinnedToolbarActionsContainer& actions,
    PinnedActionToolbarButton& button) {
  if (ReleaseFromStrip(button) != &actions) {
    actions.AddChildView(&button);
  }
}

views::View* ReleaseToolbarButtonFromStrip(PinnedActionToolbarButton& button) {
  return ReleaseFromStrip(button);
}

PinnedActionToolbarButton* AddPinnedToolbarButton(
    PinnedToolbarActionsContainer& actions,
    std::unique_ptr<PinnedActionToolbarButton> button) {
  ToolbarView* const toolbar = FindToolbarOf(actions.parent());
  if (!IsToolbarInSidebar(toolbar)) {
    return actions.AddChildView(std::move(button));
  }
  return sidebar_toolbar_internal::AddPinnedButton(*toolbar, actions,
                                                   std::move(button));
}

void PinPoppedOutToolbarButton(PinnedToolbarActionsContainer& actions,
                               PinnedActionToolbarButton& button) {
  ToolbarView* const toolbar = FindToolbarOf(actions.parent());
  if (IsToolbarInSidebar(toolbar)) {
    sidebar_toolbar_internal::PinPoppedOutButton(*toolbar, actions, button);
  }
}

views::View* GetHiddenToolbarButtonAnchor(views::View* button) {
  ToolbarView* const toolbar =
      button ? FindToolbarOf(button->parent()) : nullptr;
  if (!IsToolbarInSidebar(toolbar)) {
    return nullptr;
  }
  const auto shows = [](const views::View* view) {
    return view && view->IsDrawn() && !view->bounds().IsEmpty();
  };
  if (shows(button)) {
    return nullptr;
  }
  // The zone that hid it, from Chromium's container in it too, while it
  // shows the rest of its items.
  for (views::View* view = button->parent(); view && view != toolbar;
       view = view->parent()) {
    if (views::IsViewClass<SidebarZone>(view)) {
      if (shows(view)) {
        return view;
      }
      break;
    }
  }
  views::View* const app_menu = toolbar->GetViewByID(VIEW_ID_APP_MENU);
  return shows(app_menu) ? app_menu : nullptr;
}

views::MenuAnchorPosition GetSidebarToolbarMenuAnchor(
    const views::View& button,
    views::MenuAnchorPosition anchor) {
  const views::Widget* const widget = button.GetWidget();
  const BrowserView* const browser_view =
      widget ? BrowserView::GetBrowserViewForNativeWindow(
                   widget->GetNativeWindow())
             : nullptr;
  if (!IsToolbarInSidebar(browser_view) ||
      !browser_view->toolbar()->Contains(&button)) {
    return anchor;
  }
  // As the strip's side, these are the layout's: the menu mirrors them in a
  // right-to-left window.
  return browser_view->IsVerticalTabStripRightAligned()
             ? views::MenuAnchorPosition::kTopRight
             : views::MenuAnchorPosition::kTopLeft;
}

}  // namespace zelium
