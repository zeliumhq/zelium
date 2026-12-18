// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/frame/zelium/sidebar_toolbar_items.h"

#include <algorithm>
#include <array>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/memory/raw_ptr.h"
#include "base/strings/string_number_conversions.h"
#include "base/values.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/view_ids.h"
#include "chrome/browser/ui/views/extensions/extensions_toolbar_desktop.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_toolbar_drag.h"
#include "chrome/browser/ui/views/frame/zelium/toolbar_place.h"
#include "chrome/browser/ui/views/frame/zelium/workspace_switcher.h"
#include "chrome/browser/ui/views/profiles/avatar_toolbar_button.h"
#include "chrome/browser/ui/views/toolbar/pinned_action_toolbar_button.h"
#include "chrome/browser/ui/views/toolbar/pinned_toolbar_actions_container.h"
#include "chrome/browser/ui/views/toolbar/toolbar_view.h"
#include "components/prefs/pref_service.h"
#include "ui/actions/actions.h"
#include "ui/base/class_property.h"
#include "ui/views/layout/animating_layout_manager.h"
#include "ui/views/layout/flex_layout_types.h"
#include "ui/views/layout/layout_manager_base.h"
#include "ui/views/layout/layout_types.h"
#include "ui/views/view.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/view_utils.h"

namespace zelium::sidebar_toolbar_internal {

DEFINE_UI_CLASS_PROPERTY_KEY(bool, kStripFlexKey, false)
DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(views::FlexSpecification, kTopToolbarFlexKey)

namespace {

// Set on the toolbar while its zones are arranged for a strip on the right,
// whose near zone's list goes the other way, see ArrangeZones().
DEFINE_UI_CLASS_PROPERTY_KEY(bool, kArrangedOnRightKey, false)
// Set on the toolbar as a pinned button joins a zone before Chromium's
// container has it in its list, which ArrangeZones() goes by: the next
// layout arranges the zones (AdoptItems()).
DEFINE_UI_CLASS_PROPERTY_KEY(bool, kPinnedButtonJoinedKey, false)

// The zone's list in kToolbarZonesPref.
const char* GetZonePrefKey(Zone zone) {
  switch (zone) {
    case Zone::kTopNear:
      return "top_start";
    case Zone::kTopFar:
      return "top_end";
    case Zone::kFootStart:
      return "foot_start";
    case Zone::kFootCenter:
      return "foot_center";
    case Zone::kFootEnd:
      return "foot_end";
    case Zone::kAboveFoot:
      return "above_foot";
  }
}

// What the lists of kToolbarZonesPref call the zones' items.
constexpr char kBackItem[] = "back";
constexpr char kForwardItem[] = "forward";
constexpr char kReloadItem[] = "reload";
constexpr char kHomeItem[] = "home";
constexpr char kAppMenuItem[] = "app_menu";
constexpr char kCollapseItem[] = "collapse";
constexpr char kAvatarItem[] = "avatar";
// The extensions button with the extensions pinned beside it: one view of the
// toolbar, which moves as one, by the extensions button.
constexpr char kExtensionsItem[] = "extensions";
// The container of the buttons of "Customize Chromium". The pinned ones are
// items of their own, "action:<name of the action>" (GetActionItemId());
// what stays in the container are the buttons that show for a while, as
// that of a side panel that is open.
constexpr char kActionsItem[] = "actions";
// The workspaces' dots and their plus, see workspace_switcher.h. Items of the
// strip's toolbar alone: they are not in the top toolbar.
constexpr char kSpacesItem[] = "spaces";
constexpr char kNewSpaceItem[] = "new_space";

// Whether the strip the toolbar is in is on the right, as the layout names
// the sides.
bool IsStripOnRight(const views::View& toolbar) {
  const BrowserView* const browser_view = GetBrowserViewOf(toolbar);
  return browser_view && browser_view->IsVerticalTabStripRightAligned();
}

// The app menu and the collapse button, which are at the window's edge of
// the first row unless the user moved them.
bool IsEdgeButton(const views::View* view) {
  return view->GetID() == VIEW_ID_APP_MENU ||
         view->GetID() == VIEW_ID_COLLAPSE_VERTICAL_TABS_BUTTON;
}

// A button of Chromium's pinned toolbar actions (Customize Chromium >
// Toolbar), History and Downloads among them, that is pinned. In the strip
// each is an item of its own, out of the container Chromium keeps them in.
// By the container's list rather than the button's own IsPinned(): a button
// that fades out there once it was unpinned still says it is pinned. And the
// list's own button for the action, not any button of a pinned action: one
// that fades out is still in the container when its action is pinned again,
// beside the new button. The strip took both, the container then removed
// the old one from where it no longer was, and the browser crashed (the
// user's report, 2026-12-13).
PinnedActionToolbarButton* AsPinnedButton(
    PinnedToolbarActionsContainer& actions,
    views::View* view) {
  auto* const button = views::AsViewClass<PinnedActionToolbarButton>(view);
  if (!button) {
    return nullptr;
  }
  const actions::ActionId id = button->GetActionId();
  return actions.IsActionPinned(id) && actions.GetButtonFor(id) == button
             ? button
             : nullptr;
}

// A pinned button in a zone gives way in a row too narrow for all its items:
// before back, reload and forward (SetStripFlexRules()), after the
// extensions, whose order is Chromium's 1003. Chromium gives its pinned
// buttons no rule of their own, and they kept their width: a row with more of
// them than it had room for drew the last ones past the strip, over the page,
// and the navigation buttons of the row's other zone went. Out of the zones
// they have no rule again, or the one they had (ReleaseFromStrip()).
views::FlexSpecification GetPinnedButtonFlex() {
  return views::FlexSpecification(views::LayoutOrientation::kHorizontal,
                                  views::MinimumFlexSizeRule::kPreferredSnapToZero,
                                  views::MaximumFlexSizeRule::kPreferred)
      .WithOrder(4);
}

// The toolbar's item that `place`, a child of the toolbar, keeps the place
// of; null for any other child.
const views::View* GetPlacedItem(const views::View* place) {
  const auto* const item_place = views::AsViewClass<ItemPlace>(place);
  return item_place ? item_place->item() : nullptr;
}

// Whether the toolbar's `item` has a name of its own; the others are named by
// their class.
bool IsNamedItem(ToolbarView& toolbar, const views::View* item) {
  switch (item->GetID()) {
    case VIEW_ID_BACK_BUTTON:
    case VIEW_ID_FORWARD_BUTTON:
    case VIEW_ID_RELOAD_BUTTON:
    case VIEW_ID_HOME_BUTTON:
    case VIEW_ID_APP_MENU:
    case VIEW_ID_COLLAPSE_VERTICAL_TABS_BUTTON:
      return true;
    default:
      break;
  }
  return item == toolbar.avatar_toolbar_button() ||
         IsWorkspaceSwitcherPart(item) ||
         views::IsViewClass<ExtensionsToolbarDesktop>(item) ||
         views::IsViewClass<PinnedToolbarActionsContainer>(item) ||
         views::IsViewClass<PinnedActionToolbarButton>(item);
}

// The name of a pinned button: "action:" and the name of its action. An
// action with no name, which none of Chromium's lacks, goes by its number,
// which may differ in the next session: it is where it is by default then.
std::optional<std::string> GetActionItemId(const views::View* item) {
  // GetActionId() is not const.
  auto* const button = views::AsViewClass<PinnedActionToolbarButton>(
      const_cast<views::View*>(item));
  if (!button) {
    return std::nullopt;
  }
  const actions::ActionId id = button->GetActionId();
  const std::optional<std::string> action =
      actions::ActionIdMap::ActionIdToString(id);
  return "action:" + (action ? *action : "#" + base::NumberToString(id));
}

// The names kToolbarZonesPref lists for `zone`, in the zone's order: the near
// zone's list goes from the window's edge.
std::vector<std::string> GetZoneList(ToolbarView& toolbar, Zone zone) {
  std::vector<std::string> ids;
  const BrowserView* const browser_view = GetBrowserViewOf(toolbar);
  if (!browser_view) {
    return ids;
  }
  const base::ListValue* const list = browser_view->GetProfile()
                                          ->GetPrefs()
                                          ->GetDict(kToolbarZonesPref)
                                          .FindList(GetZonePrefKey(zone));
  if (!list) {
    return ids;
  }
  for (const base::Value& id : *list) {
    if (id.is_string()) {
      ids.push_back(id.GetString());
    }
  }
  if (zone == Zone::kTopNear && IsStripOnRight(toolbar)) {
    std::ranges::reverse(ids);
  }
  return ids;
}

// The zone whose list in kToolbarZonesPref has the item named `id`: the first
// one, as for ArrangeZones().
std::optional<Zone> FindListedZone(ToolbarView& toolbar,
                                   const std::string& id) {
  for (const Zone zone : kZones) {
    if (std::ranges::contains(GetZoneList(toolbar, zone), id)) {
      return zone;
    }
  }
  return std::nullopt;
}

// Moves `item` to `index` of `zone` from where it is.
void MoveToZone(views::View& item, SidebarZone& zone, size_t index) {
  if (item.parent()) {
    item.SetVisible(CanBeVisibleInParent(item));
  }
  zone.AddChildViewAt(&item, std::min(index, zone.children().size()));
}

void AddZones(ToolbarView& toolbar) {
  if (FindZone(toolbar, Zone::kTopNear)) {
    return;
  }
  // Where the focus is to go through them: the first row's before the
  // toolbar's other children, the foot's after the address field.
  toolbar.AddChildViewAt(std::make_unique<SidebarZone>(Zone::kTopNear), 0);
  toolbar.AddChildViewAt(std::make_unique<SidebarZone>(Zone::kTopFar), 1);
  const size_t after_address =
      std::min(toolbar.GetIndexOf(GetAddressView(toolbar))
                       .value_or(toolbar.children().size() - 1) +
                   1,
               toolbar.children().size());
  // The row above the foot comes before the foot, as on screen, and the
  // foot's zones go from its start to its end.
  size_t index = after_address;
  for (const Zone zone : {Zone::kAboveFoot, Zone::kFootStart,
                          Zone::kFootCenter, Zone::kFootEnd}) {
    toolbar.AddChildViewAt(std::make_unique<SidebarZone>(zone), index++);
  }
  // The workspaces' dots and plus, see workspace_switcher.h. They are the
  // strip's: AdoptItems() takes them into their zone as it does the
  // toolbar's buttons, and ReturnItems() deletes them.
  TabStripModel* const tab_strip_model = toolbar.browser()->GetTabStripModel();
  toolbar.AddChildViewAt(CreateWorkspaceSwitcher(tab_strip_model), index++);
  toolbar.AddChildViewAt(CreateWorkspaceCreateButton(tab_strip_model), index);
}

// What the strip sets on `button`, a pinned button on its way into a zone;
// ReleaseFromStrip() takes it all back.
void SetStripRules(ToolbarView& toolbar, PinnedActionToolbarButton& button) {
  // Chromium gives its pinned buttons no flex rule; one the top toolbar had
  // is kept. Once, as in SetStripFlexRules(): a second time would keep the
  // strip's rule as the toolbar's.
  if (!button.GetProperty(kStripFlexKey)) {
    button.SetProperty(kStripFlexKey, true);
    if (const views::FlexSpecification* const flex =
            button.GetProperty(views::kFlexBehaviorKey)) {
      button.SetProperty(kTopToolbarFlexKey, *flex);
    }
    button.SetProperty(views::kFlexBehaviorKey, GetPinnedButtonFlex());
  }
  // A press may become a drag: the button acts on its release, as the menus'
  // buttons do (SetMenusOpenOnRelease()) and Chromium's pinned buttons do on
  // their own.
  SetOpensOnRelease(&button, CanDragItemsIn(toolbar));
}

// After pinned buttons left Chromium's container `actions` for the zones.
void SettleActionsLayout(PinnedToolbarActionsContainer& actions) {
  // A view tells its layout of a child that goes before the child is gone:
  // the container's flex layout, asked meanwhile, keeps a layout with the
  // button for the container's size, and the reset below would take it up
  // again, a layout that places a view the container no longer has (a
  // CHECK). Chromium too invalidates the container's layout once it removed
  // a button.
  actions.InvalidateLayout();
  // The rest of the container shows at once, and no animation starts from a
  // layout that had the button.
  actions.GetAnimatingLayoutManager()->ResetLayout();
}

// Takes the pinned buttons out of Chromium's container into the container's
// zone, before it, as AdoptItems() makes the zones, the toolbar on its way
// into the strip. Returns whether there were any. MoveToSidebar() has put the
// container's layout at rest before: a child taken out of it before an
// animation shows a frame stays in the layout the animation starts from,
// which is then applied to a view that is not the container's child any more
// (a CHECK). Chromium itself removes its buttons once an animation is over.
bool AdoptPinnedButtons(ToolbarView& toolbar) {
  PinnedToolbarActionsContainer* const actions = FindActionsContainer(toolbar);
  auto* const zone =
      actions ? views::AsViewClass<SidebarZone>(actions->parent()) : nullptr;
  if (!zone) {
    return false;
  }
  std::vector<PinnedActionToolbarButton*> pinned;
  for (views::View* const child : actions->children()) {
    if (PinnedActionToolbarButton* const button =
            AsPinnedButton(*actions, child)) {
      pinned.push_back(button);
    }
  }
  if (pinned.empty()) {
    return false;
  }
  for (PinnedActionToolbarButton* const button : pinned) {
    MoveToZone(*button, *zone, zone->GetIndexOf(actions).value());
    SetStripRules(toolbar, *button);
  }
  SettleActionsLayout(*actions);
  return true;
}

// Where a pinned button joins the zones: at `index` of `zone`, and with
// `remember` the pref is to keep it there.
struct PinnedButtonPlace {
  raw_ptr<SidebarZone> zone;
  size_t index = 0;
  bool remember = false;
};

// Where the pinned button named `id` goes as it joins the zones while the
// toolbar is in the strip, see AddPinnedButton() in sidebar_toolbar_items.h.
// None while Chromium's container `actions` is in no zone.
std::optional<PinnedButtonPlace> GetPinnedButtonPlace(
    ToolbarView& toolbar,
    PinnedToolbarActionsContainer& actions,
    const std::string& id) {
  auto* const actions_zone = views::AsViewClass<SidebarZone>(actions.parent());
  if (!actions_zone) {
    return std::nullopt;
  }
  // Where the pref has it, from an earlier pin or another window: after the
  // items its zone's list has before it.
  if (const std::optional<Zone> listed = FindListedZone(toolbar, id)) {
    if (SidebarZone* const zone = FindZone(toolbar, *listed)) {
      const std::vector<std::string> list = GetZoneList(toolbar, *listed);
      const auto own = std::ranges::find(list, id);
      size_t index = 0;
      for (size_t i = 0; i < zone->children().size(); ++i) {
        const views::View* const child = zone->children()[i];
        if (!views::IsViewClass<ItemSlot>(child) &&
            std::find(list.begin(), own, GetItemId(toolbar, child)) != own) {
          index = i + 1;
        }
      }
      return PinnedButtonPlace{zone, index};
    }
  }
  // The end of the foot, while the container is in the first row.
  if (actions_zone->zone() == Zone::kTopNear ||
      actions_zone->zone() == Zone::kTopFar) {
    if (SidebarZone* const foot = FindZone(toolbar, Zone::kFootStart)) {
      return PinnedButtonPlace{foot, foot->children().size(),
                               /*remember=*/true};
    }
  }
  return PinnedButtonPlace{actions_zone,
                           actions_zone->GetIndexOf(&actions).value()};
}

// The end of the way of the pinned button named `id` into `place`.
void OnPinnedButtonJoined(ToolbarView& toolbar,
                          const std::string& id,
                          const PinnedButtonPlace& place) {
  toolbar.SetProperty(kPinnedButtonJoinedKey, true);
  toolbar.InvalidateLayout();
  if (place.remember) {
    // At the end, after every item the zone has. The pref's observer arranges
    // the zones at once (UpdateZones()), and those of the profile's other
    // windows: before the container has the button in its list, which leaves
    // it where it is.
    MoveItem(toolbar, id, place.zone->zone(), place.zone->children().size());
  }
}

// The zone of the workspaces' dots or plus while no list of
// kToolbarZonesPref names them: the dots in the middle of the foot and the
// plus at its end, so the foot is one row.
Zone GetWorkspaceSwitcherHome(const views::View* part) {
  return IsWorkspaceCreateButton(part) ? Zone::kFootEnd : Zone::kFootCenter;
}

}  // namespace

std::string GetItemId(ToolbarView& toolbar, const views::View* item) {
  switch (item->GetID()) {
    case VIEW_ID_BACK_BUTTON:
      return kBackItem;
    case VIEW_ID_FORWARD_BUTTON:
      return kForwardItem;
    case VIEW_ID_RELOAD_BUTTON:
      return kReloadItem;
    case VIEW_ID_HOME_BUTTON:
      return kHomeItem;
    case VIEW_ID_APP_MENU:
      return kAppMenuItem;
    case VIEW_ID_COLLAPSE_VERTICAL_TABS_BUTTON:
      return kCollapseItem;
    default:
      break;
  }
  if (item == toolbar.avatar_toolbar_button()) {
    return kAvatarItem;
  }
  if (IsWorkspaceSwitcherPart(item)) {
    return IsWorkspaceCreateButton(item) ? kNewSpaceItem : kSpacesItem;
  }
  if (views::IsViewClass<ExtensionsToolbarDesktop>(item)) {
    return kExtensionsItem;
  }
  if (views::IsViewClass<PinnedToolbarActionsContainer>(item)) {
    return kActionsItem;
  }
  if (std::optional<std::string> action = GetActionItemId(item)) {
    return *std::move(action);
  }
  // Whatever else the toolbar has: by its class, which is all that tells
  // such views apart, and for a second one of a class by its turn among
  // them in the toolbar, so no two items have one name.
  int turn = 1;
  for (const views::View* const child : toolbar.children()) {
    const views::View* const other = GetPlacedItem(child);
    if (!other) {
      continue;
    }
    if (other == item) {
      break;
    }
    if (!IsNamedItem(toolbar, other) &&
        other->GetClassName() == item->GetClassName()) {
      ++turn;
    }
  }
  std::string id = std::string("view:") + std::string(item->GetClassName());
  if (turn > 1) {
    id += ":" + base::NumberToString(turn);
  }
  return id;
}

void MoveItem(ToolbarView& toolbar,
              const std::string& id,
              Zone zone,
              size_t index) {
  const BrowserView* const browser_view = GetBrowserViewOf(toolbar);
  if (!browser_view) {
    return;
  }
  base::DictValue lists;
  for (const Zone listed : kZones) {
    std::vector<std::string> ids;
    bool placed = false;
    if (const SidebarZone* const view = FindZone(toolbar, listed)) {
      for (const views::View* const child : view->children()) {
        if (views::IsViewClass<ItemSlot>(child)) {
          continue;
        }
        std::string child_id = GetItemId(toolbar, child);
        if (child_id == id) {
          continue;
        }
        if (listed == zone && !placed && ids.size() == index) {
          ids.push_back(id);
          placed = true;
        }
        ids.push_back(std::move(child_id));
      }
    }
    if (listed == zone && !placed) {
      ids.push_back(id);
    }
    // The near zone's list goes from the window's edge: its buttons keep
    // their order from the edge when the strip changes sides.
    if (listed == Zone::kTopNear && IsStripOnRight(toolbar)) {
      std::ranges::reverse(ids);
    }
    base::ListValue list;
    for (std::string& item_id : ids) {
      list.Append(std::move(item_id));
    }
    lists.Set(GetZonePrefKey(listed), std::move(list));
  }
  browser_view->GetProfile()->GetPrefs()->SetDict(kToolbarZonesPref,
                                                  std::move(lists));
}

bool AdoptItems(ToolbarView& toolbar) {
  struct NewItem {
    raw_ptr<views::View> view;
    Zone home;
  };
  // Zones from before this call: the toolbar was in the strip already.
  const bool had_zones = FindZone(toolbar, Zone::kTopNear) != nullptr;
  std::vector<NewItem> items;
  std::vector<views::View*> stale_places;
  const std::optional<size_t> address_index =
      toolbar.GetIndexOf(GetAddressView(toolbar));
  for (size_t i = 0; i < toolbar.children().size(); ++i) {
    views::View* const child = toolbar.children()[i];
    switch (GetSlot(toolbar, child, i, address_index)) {
      case Slot::kAppMenu:
      case Slot::kCollapse:
        items.push_back({child, Zone::kTopNear});
        break;
      case Slot::kTopItem:
        items.push_back({child, Zone::kTopFar});
        break;
      case Slot::kFootItem:
        items.push_back({child, Zone::kFootStart});
        break;
      case Slot::kAvatar:
        items.push_back({child, Zone::kTopNear});
        break;
      case Slot::kSpaces:
        items.push_back({child, GetWorkspaceSwitcherHome(child)});
        break;
      case Slot::kOwn:
        // The place of an item the toolbar has deleted.
        if (auto* const place = views::AsViewClass<ItemPlace>(child);
            place && !place->item()) {
          stale_places.push_back(child);
        }
        break;
      case Slot::kOverflow:
      case Slot::kAddress:
        break;
    }
  }
  for (views::View* const place : stale_places) {
    toolbar.RemoveChildViewT(place);
  }

  if (!items.empty() && !FindZone(toolbar, Zone::kTopNear)) {
    AddZones(toolbar);
    // With the workspaces' dots and plus, which AddZones() just added.
    for (views::View* const child : toolbar.children()) {
      if (IsWorkspaceSwitcherPart(child)) {
        items.push_back({child, GetWorkspaceSwitcherHome(child)});
      }
    }
  }
  for (const NewItem& item : items) {
    const size_t index = toolbar.GetIndexOf(item.view).value();
    // The flex layout may have hidden a button for lack of room. Views that
    // hid themselves stay hidden.
    item.view->SetVisible(GetToolbarLayout(toolbar).CanBeVisible(item.view));
    // The toolbar's layout ignores it while it is among the toolbar's own
    // children; its zone's doesn't.
    if (item.view->GetProperty(kIgnoredBySidebarKey)) {
      item.view->ClearProperty(kIgnoredBySidebarKey);
      item.view->ClearProperty(views::kViewIgnoredByLayoutKey);
    }
    FindZone(toolbar, item.home)->AddChildView(item.view.get());
    toolbar.AddChildViewAt(std::make_unique<ItemPlace>(item.view, item.home),
                           index);
  }

  bool adopted = !items.empty();
  // The pinned buttons once, with the zones: one the user pins while the
  // toolbar is in the strip joins its zone at once, never Chromium's
  // container (AddPinnedButton(), PinPoppedOutButton()).
  if (!had_zones && AdoptPinnedButtons(toolbar)) {
    adopted = true;
  }
  if (toolbar.GetProperty(kPinnedButtonJoinedKey)) {
    toolbar.ClearProperty(kPinnedButtonJoinedKey);
    adopted = true;
  }
  return adopted;
}

void ArrangeZones(ToolbarView& toolbar) {
  struct Item {
    raw_ptr<views::View> view;
    Zone home;
    std::string id;
    bool listed = false;
    // A pinned button: placed by the container when not listed.
    bool pinned = false;
  };
  // In the toolbar's order, the pinned buttons in the order of Chromium's
  // list of them, before their container.
  std::vector<Item> items;
  for (views::View* const child : toolbar.children()) {
    auto* const place = views::AsViewClass<ItemPlace>(child);
    if (!place || !place->item()) {
      continue;
    }
    if (auto* const actions =
            views::AsViewClass<PinnedToolbarActionsContainer>(place->item())) {
      for (const actions::ActionId id : actions->PinnedActionIds()) {
        views::View* const button = actions->GetButtonFor(id);
        if (button && views::IsViewClass<SidebarZone>(button->parent())) {
          items.push_back({button, place->home_zone(),
                           GetItemId(toolbar, button), false, true});
        }
      }
    }
    items.push_back(
        {place->item(), place->home_zone(), GetItemId(toolbar, place->item())});
  }

  // Per zone, indices into `items`.
  std::array<std::vector<size_t>, kZones.size()> order;
  const BrowserView* const browser_view = GetBrowserViewOf(toolbar);
  if (browser_view) {
    const base::DictValue& lists =
        browser_view->GetProfile()->GetPrefs()->GetDict(kToolbarZonesPref);
    for (const Zone zone : kZones) {
      const base::ListValue* const list = lists.FindList(GetZonePrefKey(zone));
      if (!list) {
        continue;
      }
      for (const base::Value& id : *list) {
        if (!id.is_string()) {
          continue;
        }
        for (size_t i = 0; i < items.size(); ++i) {
          if (!items[i].listed && items[i].id == id.GetString()) {
            items[i].listed = true;
            order[static_cast<size_t>(zone)].push_back(i);
            break;
          }
        }
      }
    }
  }
  // The near zone's list goes from the window's edge; from here on its order
  // is the zone's, as the others' are.
  const bool on_right = IsStripOnRight(toolbar);
  std::vector<size_t>& near_order = order[static_cast<size_t>(Zone::kTopNear)];
  if (on_right) {
    std::ranges::reverse(near_order);
  }
  std::vector<size_t> unlisted_pinned;
  std::vector<size_t> unlisted_edge;
  for (size_t i = 0; i < items.size(); ++i) {
    if (items[i].listed) {
      continue;
    }
    if (items[i].pinned) {
      unlisted_pinned.push_back(i);
      continue;
    }
    if (IsEdgeButton(items[i].view)) {
      unlisted_edge.push_back(i);
      continue;
    }
    std::vector<size_t>& zone_order = order[static_cast<size_t>(items[i].home)];
    auto position = zone_order.begin();
    for (auto it = zone_order.begin(); it != zone_order.end(); ++it) {
      if (*it < i) {
        position = it + 1;
      }
    }
    zone_order.insert(position, i);
  }
  if (!unlisted_pinned.empty()) {
    bool placed = false;
    for (std::vector<size_t>& zone_order : order) {
      const auto container = std::ranges::find_if(zone_order, [&](size_t i) {
        return views::IsViewClass<PinnedToolbarActionsContainer>(
            items[i].view.get());
      });
      if (container != zone_order.end()) {
        zone_order.insert(container, unlisted_pinned.begin(),
                          unlisted_pinned.end());
        placed = true;
        break;
      }
    }
    if (!placed) {
      std::vector<size_t>& zone_order =
          order[static_cast<size_t>(items[unlisted_pinned.front()].home)];
      zone_order.insert(zone_order.end(), unlisted_pinned.begin(),
                        unlisted_pinned.end());
    }
  }
  // At the window's edge, the app menu outermost.
  std::ranges::stable_sort(unlisted_edge, [&](size_t a, size_t b) {
    return items[a].view->GetID() == VIEW_ID_APP_MENU &&
           items[b].view->GetID() != VIEW_ID_APP_MENU;
  });
  if (on_right) {
    near_order.insert(near_order.end(), unlisted_edge.rbegin(),
                      unlisted_edge.rend());
  } else {
    near_order.insert(near_order.begin(), unlisted_edge.begin(),
                      unlisted_edge.end());
  }
  toolbar.SetProperty(kArrangedOnRightKey, on_right);

  for (const Zone zone : kZones) {
    SidebarZone* const view = FindZone(toolbar, zone);
    if (!view) {
      continue;
    }
    const std::vector<size_t>& zone_order = order[static_cast<size_t>(zone)];
    for (size_t place = 0; place < zone_order.size(); ++place) {
      views::View* const item = items[zone_order[place]].view;
      if (item->parent() != view) {
        MoveToZone(*item, *view, place);
      } else if (view->GetIndexOf(item) != place) {
        view->ReorderChildView(item, place);
      }
    }
  }
}

bool IsArrangedForOtherSide(const ToolbarView& toolbar) {
  return toolbar.GetProperty(kArrangedOnRightKey) != IsStripOnRight(toolbar);
}

PinnedActionToolbarButton* AddPinnedButton(
    ToolbarView& toolbar,
    PinnedToolbarActionsContainer& actions,
    std::unique_ptr<PinnedActionToolbarButton> button) {
  const std::string id = GetItemId(toolbar, button.get());
  const std::optional<PinnedButtonPlace> place =
      GetPinnedButtonPlace(toolbar, actions, id);
  if (!place) {
    return actions.AddChildView(std::move(button));
  }
  // Before it is anyone's child: no layout has it without the strip's rules.
  SetStripRules(toolbar, *button);
  PinnedActionToolbarButton* const added = place->zone->AddChildViewAt(
      std::move(button),
      std::min(place->index, place->zone->children().size()));
  OnPinnedButtonJoined(toolbar, id, *place);
  return added;
}

void PinPoppedOutButton(ToolbarView& toolbar,
                        PinnedToolbarActionsContainer& actions,
                        PinnedActionToolbarButton& button) {
  if (button.parent() != &actions) {
    return;
  }
  const std::string id = GetItemId(toolbar, &button);
  const std::optional<PinnedButtonPlace> place =
      GetPinnedButtonPlace(toolbar, actions, id);
  if (!place) {
    return;
  }
  // The button may still fade in, as it popped out a moment ago: the
  // container's layout is put to its end before the button goes, see
  // AdoptPinnedButtons().
  actions.GetAnimatingLayoutManager()->ResetLayout();
  MoveToZone(button, *place->zone, place->index);
  SetStripRules(toolbar, button);
  SettleActionsLayout(actions);
  OnPinnedButtonJoined(toolbar, id, *place);
}

}  // namespace zelium::sidebar_toolbar_internal
