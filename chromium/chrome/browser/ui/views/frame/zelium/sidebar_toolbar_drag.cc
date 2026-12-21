// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/frame/zelium/sidebar_toolbar_drag.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/no_destructor.h"
#include "base/time/time.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/view_ids.h"
#include "chrome/browser/ui/views/extensions/extensions_toolbar_button.h"
#include "chrome/browser/ui/views/extensions/extensions_toolbar_desktop.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_toolbar.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_toolbar_drop.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_toolbar_items.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_toolbar_motion.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_toolbar_zones.h"
#include "chrome/browser/ui/views/frame/zelium/workspace_switcher.h"
#include "chrome/browser/ui/views/frame/zelium/zen_mode_reveal.h"
#include "chrome/browser/ui/views/profiles/avatar_toolbar_button.h"
#include "chrome/browser/ui/views/toolbar/toolbar_view.h"
#include "ui/base/class_property.h"
#include "ui/events/event.h"
#include "ui/events/event_constants.h"
#include "ui/events/event_handler.h"
#include "ui/events/event_utils.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/events/types/event_type.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/animation_delegate.h"
#include "ui/gfx/animation/slide_animation.h"
#include "ui/gfx/animation/tween.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/size_f.h"
#include "ui/gfx/geometry/vector2d.h"
#include "ui/gfx/geometry/vector2d_f.h"
#include "ui/views/animation/ink_drop.h"
#include "ui/views/animation/ink_drop_host.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/button/button_controller.h"
#include "ui/views/layout/flex_layout.h"
#include "ui/views/layout/layout_types.h"
#include "ui/views/view.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/view_tracker.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"

#if defined(USE_AURA)
#include "ui/aura/window.h"
#include "ui/aura/window_tracker.h"
#else
#include "base/memory/raw_ref.h"
#include "ui/events/event_observer.h"
#include "ui/gfx/native_ui_types.h"
#include "ui/views/event_monitor.h"
#endif

namespace zelium::sidebar_toolbar_internal {

namespace {

// A dragged item is lifted: that much larger. Where it lands shows its
// hover plate (ItemSlot).
constexpr float kLiftScale = 1.12f;
constexpr base::TimeDelta kLiftDuration = base::Milliseconds(140);

// Set on a button that opens on a press in the top toolbar and on a release
// in the strip, where a press may become a drag. See SetOpensOnRelease().
DEFINE_UI_CLASS_PROPERTY_KEY(bool, kOpensOnPressKey, false)
// Set on the toolbar while ItemDragger watches its events.
DEFINE_UI_CLASS_PROPERTY_KEY(bool, kDragHandlerKey, false)

// Lays out the toolbar and its zones now, to see where their items go. A
// zone whose children changed and whose size didn't would wait otherwise.
void LayOutNow(ToolbarView& toolbar) {
  for (const Zone zone : kZones) {
    if (SidebarZone* const view = FindZone(toolbar, zone)) {
      view->InvalidateLayout();
    }
  }
  toolbar.InvalidateLayout();
  toolbar.DeprecatedLayoutImmediately();
}

// Where a dragged item lands: a zone, and an index among its children but
// the item and its slot.
struct SlotPlace {
  raw_ptr<SidebarZone> zone;
  size_t index = 0;
};

size_t GetSlotIndex(const views::View& slot, const views::View& item) {
  size_t index = 0;
  for (const views::View* const child : slot.parent()->children()) {
    if (child == &slot) {
      break;
    }
    if (child != &item) {
      ++index;
    }
  }
  return index;
}

// Which of a row's zones keeps its room when the row is too full for
// everything, as LayoutSidebarToolbar() lays them out: in the first row the
// zone at the window's edge, in the foot its end, then its middle. The others
// give way to them.
int GetDropPriority(Zone zone) {
  switch (zone) {
    case Zone::kTopNear:
    case Zone::kFootCenter:
      return 1;
    case Zone::kFootEnd:
      return 2;
    case Zone::kTopFar:
    case Zone::kFootStart:
    case Zone::kAboveFoot:
      return 0;
  }
}

// What `zone` shows, but the dragged `item`, and where its `slot` is, for
// ResolveDrop().
DropZone DescribeZone(const ToolbarView& toolbar,
                      const SidebarZone& zone,
                      const views::View& item,
                      const views::View& slot) {
  const gfx::RectF bounds = GetLayoutRect(toolbar, zone);
  DropZone drop;
  drop.left = bounds.x();
  drop.right = bounds.right();
  if (zone.layout().main_axis_alignment() == views::LayoutAlignment::kCenter) {
    drop.packing = DropPacking::kCenter;
  } else {
    drop.packing = zone.aligned_to_end() != zone.GetMirrored()
                       ? DropPacking::kRight
                       : DropPacking::kLeft;
  }
  drop.mirrored = zone.GetMirrored();
  drop.spacing = zone.spacing();
  drop.priority = GetDropPriority(zone.zone());
  drop.needs_room_when_empty = zone.zone() == Zone::kFootCenter;
  for (const views::View* const child : zone.children()) {
    if (child == &item || child == &slot) {
      continue;
    }
    // An item with no width shows nothing to land beside.
    if (IsLaidOut(*child) && child->width() > 0) {
      const gfx::RectF rect = GetLayoutRect(toolbar, *child);
      drop.items.push_back({drop.count, rect.x(), rect.right()});
    }
    ++drop.count;
  }
  if (slot.parent() == &zone) {
    const gfx::RectF rect = GetLayoutRect(toolbar, slot);
    drop.slot = DropItem{GetSlotIndex(slot, item), rect.x(), rect.right()};
  }
  return drop;
}

// Where the items of the zones of `row` reach on screen, the slot's among
// them: from the first to the last, or the edge of a zone that shows none.
// Every row's outermost items are at the strip's edge inset.
void SpanRow(DropRow& row) {
  bool first = true;
  const auto take = [&](float left, float right) {
    row.left = first ? left : std::min(row.left, left);
    row.right = first ? right : std::max(row.right, right);
    first = false;
  };
  for (const DropZone& zone : row.zones) {
    if (zone.items.empty() && !zone.slot) {
      take(zone.left, zone.right);
      continue;
    }
    for (const DropItem& item : zone.items) {
      take(item.left, item.right);
    }
    if (zone.slot) {
      take(zone.slot->left, zone.slot->right);
    }
  }
}

// Where an item dragged with its middle at `at` lands: the row nearer to it,
// and there the place where it would be nearest to `at`, see
// sidebar_toolbar_drop.h. The row above the foot is where it would be when
// it has nothing to show: an item dragged there opens it, but only one taken
// well into it, not one that strays above the foot's edge. The foot's middle
// is a zone to land in while it shows items, and while it shows none, where
// the room between what the foot's start and end show holds the item with
// kZoneGap on either side: the item lands where LayoutSidebarToolbar() then
// puts it, in the middle of the strip or as near to it as that room allows,
// and nothing else in the foot gives way for it.
std::optional<SlotPlace> ResolveSlot(const ToolbarView& toolbar,
                                     const views::View& item,
                                     const views::View& slot,
                                     const gfx::PointF& at) {
  const std::array<std::vector<Zone>, 3> row_zones = {
      {{Zone::kTopNear, Zone::kTopFar},
       {Zone::kAboveFoot},
       {Zone::kFootStart, Zone::kFootCenter, Zone::kFootEnd}}};
  std::vector<DropRow> rows;
  std::vector<std::vector<SidebarZone*>> views_of_rows;
  std::optional<size_t> above_foot;
  std::optional<size_t> foot;
  for (const std::vector<Zone>& zones : row_zones) {
    DropRow row;
    std::vector<SidebarZone*> views_of_row;
    for (const Zone zone : zones) {
      SidebarZone* const view = FindZone(toolbar, zone);
      if (view && view->GetVisible()) {
        row.zones.push_back(DescribeZone(toolbar, *view, item, slot));
        views_of_row.push_back(view);
      }
    }
    if (views_of_row.empty()) {
      continue;
    }
    row.center_y =
        GetLayoutRect(toolbar, *views_of_row.front()).CenterPoint().y();
    SpanRow(row);
    if (zones.front() == Zone::kAboveFoot) {
      above_foot = rows.size();
      if (!IsAboveFootShown(toolbar)) {
        row.extra_distance = kAboveFootHeight / 4.0f;
      }
    } else if (zones.front() == Zone::kFootStart) {
      foot = rows.size();
    }
    rows.push_back(std::move(row));
    views_of_rows.push_back(std::move(views_of_row));
  }
  // The row above the foot has the foot's room: its zone is as wide as its
  // items, in the middle.
  if (above_foot && foot) {
    rows[*above_foot].left = rows[*foot].left;
    rows[*above_foot].right = rows[*foot].right;
  }

  const std::optional<DropPlace> place =
      ResolveDrop(rows, kZoneGap, item.width(), at.x(), at.y());
  if (!place) {
    return std::nullopt;
  }
  return SlotPlace{views_of_rows[place->row][place->zone], place->index};
}

// Puts the slot at `place`.
void PutSlot(views::View& slot,
             const views::View& item,
             const SlotPlace& place) {
  // Its index among the zone's children without the slot: before the
  // child that has `index` of the others before it.
  size_t child_index = 0;
  size_t others = 0;
  for (const views::View* const child : place.zone->children()) {
    if (child == &slot) {
      continue;
    }
    if (child != &item) {
      if (others == place.index) {
        break;
      }
      ++others;
    }
    ++child_index;
  }
  if (slot.parent() == place.zone) {
    place.zone->ReorderChildView(&slot, child_index);
  } else {
    place.zone->AddChildViewAt(&slot, child_index);
  }
}

// The item a press on `target`, at `point` of it, may drag, and the view the
// press is for. Any button of the zones but the container of what shows of
// the pinned buttons for a while; the extensions by their extensions button.
std::pair<views::View*, views::View*> FindDraggable(ToolbarView& toolbar,
                                                    views::View& target,
                                                    const gfx::Point& point) {
  if (auto* const zone = views::AsViewClass<SidebarZone>(&target)) {
    views::View* const item = zone->GetDisabledItemAt(point);
    return {item, item ? zone : nullptr};
  }
  views::View* item = &target;
  while (item != &toolbar && item->parent() &&
         !views::IsViewClass<SidebarZone>(item->parent())) {
    item = item->parent();
  }
  if (item == &toolbar || !views::IsViewClass<SidebarZone>(item->parent())) {
    return {};
  }
  // The workspaces' dots and plus act on a release, and are no buttons.
  if (IsWorkspaceSwitcherPart(item)) {
    return {item, item};
  }
  if (auto* const extensions =
          views::AsViewClass<ExtensionsToolbarDesktop>(item)) {
    views::View* const handle = extensions->GetExtensionsButton();
    if (handle && handle->Contains(&target)) {
      return {item, handle};
    }
    return {};
  }
  views::Button* const button = views::Button::AsButton(item);
  // A button that opens something on a press opened it at the press.
  if (!button || button->button_controller()->notify_action() !=
                     views::ButtonController::NotifyAction::kOnRelease) {
    return {};
  }
  return {item, item};
}

// Watches the window while an item is dragged: Escape puts the item back,
// as does a move or a press that tells that its release went where the
// window didn't see it. On the window's aura window rather than its root
// view, so it hears the keys the page has the focus for; without aura, a
// DragWatcherMonitor hands it the window's events.
class DragWatcher : public ui::EventHandler {
 public:
  explicit DragWatcher(base::RepeatingClosure cancel)
      : cancel_(std::move(cancel)) {}

  // ui::EventHandler:
  void OnKeyEvent(ui::KeyEvent* event) override {
    if (event->type() == ui::EventType::kKeyPressed &&
        event->key_code() == ui::VKEY_ESCAPE) {
      event->SetHandled();
      event->StopPropagation();
      cancel_.Run();
    }
  }
  void OnMouseEvent(ui::MouseEvent* event) override {
    if (event->flags() & ui::EF_IS_SYNTHESIZED) {
      return;
    }
    if (event->type() == ui::EventType::kMouseMoved ||
        event->type() == ui::EventType::kMousePressed) {
      cancel_.Run();
    }
  }

 private:
  base::RepeatingClosure cancel_;
};

#if !defined(USE_AURA)
// Hands `watcher` the events of `window` where it has no aura window to be
// on. They reach it before the page, which still gets them.
class DragWatcherMonitor : public ui::EventObserver {
 public:
  DragWatcherMonitor(DragWatcher& watcher, gfx::NativeWindow window)
      : watcher_(watcher),
        monitor_(views::EventMonitor::CreateWindowMonitor(
            this,
            window,
            {ui::EventType::kKeyPressed, ui::EventType::kMouseMoved,
             ui::EventType::kMousePressed})) {}
  DragWatcherMonitor(const DragWatcherMonitor&) = delete;
  DragWatcherMonitor& operator=(const DragWatcherMonitor&) = delete;
  ~DragWatcherMonitor() override = default;

  // ui::EventObserver:
  void OnEvent(const ui::Event& event) override {
    // The watcher may end the drag, which deletes this.
    std::unique_ptr<ui::Event> copy = event.Clone();
    watcher_->OnEvent(copy.get());
  }

 private:
  const raw_ref<DragWatcher> watcher_;
  const std::unique_ptr<views::EventMonitor> monitor_;
};
#endif

// Drags the zones' items from one place to another, with no mode to enter
// first. A press on an item and a move past the drag threshold lift it: it
// follows the pointer within the strip, a slot opens where it would land and
// the items beside it move aside, and the release puts it there; Escape puts
// it back. It all happens in the window: the item is not handed to the
// system's drag and drop, where other programs would ask for it. See
// docs/toolbar-zones.md.
class ItemDragger : public ui::EventHandler, public gfx::AnimationDelegate {
 public:
  ItemDragger()
      : watcher_(
            base::BindRepeating(&ItemDragger::Cancel, base::Unretained(this))) {
    lift_.SetTweenType(gfx::Tween::EASE_OUT);
    lift_.SetSlideDuration(
        gfx::Animation::RichAnimationDuration(kLiftDuration));
  }
  ItemDragger(const ItemDragger&) = delete;
  ItemDragger& operator=(const ItemDragger&) = delete;
  ~ItemDragger() override = default;

  static ItemDragger& Get() {
    static base::NoDestructor<ItemDragger> dragger;
    return *dragger;
  }

  void Attach(ToolbarView& toolbar) {
    if (!toolbar.GetProperty(kDragHandlerKey)) {
      toolbar.AddPreTargetHandler(this);
      toolbar.SetProperty(kDragHandlerKey, true);
    }
  }
  void Detach(ToolbarView& toolbar) {
    Abort(toolbar);
    if (toolbar.GetProperty(kDragHandlerKey)) {
      toolbar.RemovePreTargetHandler(this);
      toolbar.ClearProperty(kDragHandlerKey);
    }
  }

  bool IsDragging(const views::View* toolbar) const {
    return drag_ && drag_->dragging && drag_->toolbar.view() == toolbar;
  }

  // Puts an item dragged in `toolbar` back at once, with no layout: the
  // toolbar is on its way out of the strip.
  void Abort(ToolbarView& toolbar) {
    if (!drag_ || drag_->toolbar.view() != &toolbar) {
      return;
    }
    if (drag_->dragging) {
      Finish(/*commit=*/false, /*animate=*/false);
    }
    drag_.reset();
  }

  // `item` leaves the zones, as a pinned button Chromium takes back: a drag
  // of it ends at once, before the item has no zone to be drawn over, and
  // the rest of the press is swallowed, as when an item goes away under the
  // pointer (OnDragged()).
  void Drop(const views::View& item) {
    if (!drag_ || drag_->item.view() != &item) {
      return;
    }
    const bool was_dragging = drag_->dragging;
    if (was_dragging) {
      Finish(/*commit=*/false, /*animate=*/false);
    }
    drag_->over = true;
    // In compact mode the strip stayed for the drag.
    if (auto* const toolbar = static_cast<ToolbarView*>(drag_->toolbar.view());
        was_dragging && toolbar) {
      if (BrowserView* const browser_view = GetBrowserViewOf(*toolbar)) {
        RefreshZenModeReveal(*browser_view);
      }
    }
  }

  // ui::EventHandler:
  void OnMouseEvent(ui::MouseEvent* event) override {
    auto* const target = static_cast<views::View*>(event->target());
    ToolbarView* const toolbar = FindToolbar(target);
    if (!toolbar) {
      return;
    }
    gfx::Point point = event->location();
    views::View::ConvertPointToTarget(target, toolbar, &point);
    switch (event->type()) {
      case ui::EventType::kMousePressed:
        OnPressed(*toolbar, *target, *event, point);
        break;
      case ui::EventType::kMouseDragged:
        OnDragged(*toolbar, *event, point);
        break;
      case ui::EventType::kMouseReleased:
        OnReleased(*toolbar, *event);
        break;
      default:
        break;
    }
  }

  // gfx::AnimationDelegate:
  void AnimationProgressed(const gfx::Animation* animation) override {
    if (drag_ && drag_->dragging) {
      Follow();
    }
  }

 private:
  struct Drag {
    views::ViewTracker toolbar;
    views::ViewTracker item;
    // The view the press went to: the item, the extensions button, or the
    // zone over a disabled button.
    views::ViewTracker pressed;
    views::ViewTracker slot;
#if defined(USE_AURA)
    // Where `watcher_` is.
    aura::WindowTracker window;
#else
    // What hands `watcher_` the window's events.
    std::unique_ptr<DragWatcherMonitor> monitor;
#endif
    base::TimeTicks press_time;
    // In the toolbar.
    gfx::Point press;
    gfx::PointF pointer;
    // From the item's origin to the pointer.
    gfx::Vector2dF grab;
    // The item's middle as Follow() last looked for its slot.
    std::optional<gfx::PointF> resolved_at;
    bool dragging = false;
    // Put back while the button is still down: the rest of the press is
    // swallowed.
    bool over = false;
    // Where items can't be dragged: the press of a pinned button doesn't
    // start Chromium's drag of it, the system's drag and drop, either. The
    // release goes to the button.
    bool hold = false;
    // What the pressed button's ink drop was before the drag turned it off.
    std::optional<views::InkDropHost::InkDropMode> ink_drop_mode;
  };

  static ToolbarView* FindToolbar(views::View* view) {
    for (; view; view = view->parent()) {
      if (auto* const toolbar = views::AsViewClass<ToolbarView>(view)) {
        return IsToolbarInSidebar(toolbar) ? toolbar : nullptr;
      }
    }
    return nullptr;
  }

  static void Swallow(ui::MouseEvent& event) {
    event.SetHandled();
    event.StopPropagation();
  }

  void OnPressed(ToolbarView& toolbar,
                 views::View& target,
                 const ui::MouseEvent& event,
                 const gfx::Point& point) {
    // The same press, offered to the parent of a view that didn't take it.
    if (drag_ && drag_->press_time == event.time_stamp()) {
      return;
    }
    if (drag_) {
      if (drag_->dragging) {
        Finish(/*commit=*/false, /*animate=*/true);
      }
      drag_.reset();
    }
    if (!event.IsOnlyLeftMouseButton()) {
      return;
    }
    const auto [item, pressed] =
        FindDraggable(toolbar, target, event.location());
    if (!item) {
      return;
    }
    const bool hold = !CanDragItemsIn(toolbar);
    if (hold && !pressed->drag_controller()) {
      return;
    }
    drag_ = std::make_unique<Drag>();
    drag_->hold = hold;
    drag_->toolbar.SetView(&toolbar);
    drag_->item.SetView(item);
    drag_->pressed.SetView(pressed);
    drag_->press_time = event.time_stamp();
    drag_->press = point;
    drag_->pointer = gfx::PointF(point);
  }

  void OnDragged(ToolbarView& toolbar,
                 ui::MouseEvent& event,
                 const gfx::Point& point) {
    if (!drag_ || drag_->toolbar.view() != &toolbar) {
      return;
    }
    if (drag_->over || drag_->hold) {
      Swallow(event);
      return;
    }
    views::View* const item = drag_->item.view();
    if (!item || !drag_->pressed.view() ||
        !views::IsViewClass<SidebarZone>(item->parent()) ||
        !event.IsLeftMouseButton() || !CanDragItemsIn(toolbar)) {
      // The item went away under the pointer or out of the zones, or the
      // toolbar left the strip. The rest of the press is swallowed still: a
      // pinned button would start Chromium's drag.
      Swallow(event);
      const bool was_dragging = drag_->dragging;
      if (was_dragging) {
        Finish(/*commit=*/false, /*animate=*/false);
      }
      drag_->over = true;
      if (BrowserView* const browser_view = GetBrowserViewOf(toolbar);
          was_dragging && browser_view) {
        RefreshZenModeReveal(*browser_view);
      }
      return;
    }
    if (!drag_->dragging) {
      const gfx::Vector2d by = point - drag_->press;
      // Back and forward open their history on a drag downwards, which
      // stays so; a drag that starts sideways moves them.
      const bool opens_history = drag_->pressed.view() == item &&
                                 item->GetEnabled() &&
                                 (item->GetID() == VIEW_ID_BACK_BUTTON ||
                                  item->GetID() == VIEW_ID_FORWARD_BUTTON);
      // A workspace's dot dragged sideways moves the workspace among the
      // others (workspace_switcher.h); a drag that starts up or down moves
      // the dots.
      const bool moves_workspace =
          IsWorkspaceSwitcherPart(item) && !IsWorkspaceCreateButton(item);
      if (!views::View::ExceededDragThreshold(by)) {
        // Nor does the drag of a pinned button start that Chromium has,
        // which is the system's drag and drop.
        if (!opens_history && !moves_workspace) {
          Swallow(event);
        }
        return;
      }
      if ((opens_history && by.y() > std::abs(by.x())) ||
          (moves_workspace && std::abs(by.x()) >= std::abs(by.y()))) {
        drag_.reset();
        return;
      }
      Start(toolbar);
    }
    drag_->pointer = gfx::PointF(point);
    Follow();
    Swallow(event);
  }

  void OnReleased(ToolbarView& toolbar, ui::MouseEvent& event) {
    if (!drag_ || drag_->toolbar.view() != &toolbar) {
      return;
    }
    if (drag_->dragging) {
      Finish(/*commit=*/true, /*animate=*/true);
      Swallow(event);
    } else if (drag_->over) {
      Swallow(event);
    }
    drag_.reset();
  }

  void Start(ToolbarView& toolbar) {
    views::View* const item = drag_->item.view();
    auto* const zone = views::AsViewClass<SidebarZone>(item->parent());
    // The press is over for the button: no click on the release, and no menu
    // on a long press. A view that is no button, as the workspaces' dots,
    // forgets its press.
    if (views::Button* const button =
            views::Button::AsButton(drag_->pressed.view())) {
      const ui::MouseEvent release(
          ui::EventType::kMouseReleased, gfx::Point(-1, -1), gfx::Point(-1, -1),
          ui::EventTimeForNow(), ui::EF_LEFT_MOUSE_BUTTON,
          ui::EF_LEFT_MOUSE_BUTTON);
      button->OnMouseReleased(release);
    } else if (IsWorkspaceSwitcherPart(drag_->pressed.view())) {
      drag_->pressed.view()->OnMouseCaptureLost();
    }
    // Nor does it show a hover or a press while it is dragged, which would
    // be drawn off it: its slot is marked instead.
    if (views::InkDropHost* const ink_drop =
            views::InkDrop::Get(drag_->pressed.view());
        ink_drop &&
        ink_drop->GetMode() != views::InkDropHost::InkDropMode::OFF) {
      drag_->ink_drop_mode = ink_drop->GetMode();
      ink_drop->SetMode(views::InkDropHost::InkDropMode::OFF);
    }

    ZoneMotion& motion = ZoneMotion::For(toolbar);
    const ZoneMotion::Shot seen = motion.Take(*item);
    motion.Forget(item);
    const ZoneMotion::Shots before = motion.TakeAll(item);
    drag_->grab = gfx::PointF(drag_->press) - seen.origin;

    // The slot is where the item is until the pointer takes it elsewhere.
    views::View* const slot = zone->AddChildViewAt(
        std::make_unique<ItemSlot>(*item), zone->GetIndexOf(item).value());
    drag_->slot.SetView(slot);
    item->SetProperty(views::kViewIgnoredByLayoutKey, true);
    drag_->dragging = true;
    LayOutNow(toolbar);
    motion.Animate(before, item);
    motion.Lift(item);

    lift_.Reset(0.0);
    lift_.Show();
    if (views::Widget* const widget = toolbar.GetWidget()) {
#if defined(USE_AURA)
      if (aura::Window* const window = widget->GetNativeWindow()) {
        window->AddPreTargetHandler(&watcher_);
        drag_->window.Add(window);
      }
#else
      if (const gfx::NativeWindow window = widget->GetNativeWindow()) {
        drag_->monitor = std::make_unique<DragWatcherMonitor>(watcher_, window);
      }
#endif
    }
  }

  // Where the item is drawn: under the pointer where it was taken, within
  // the strip.
  gfx::RectF GetDraggedRect(const ToolbarView& toolbar,
                            const views::View& item) const {
    const gfx::PointF origin = drag_->pointer - drag_->grab;
    const float max_x =
        std::max(0.0f, static_cast<float>(toolbar.width() - item.width()));
    const float max_y =
        std::max(0.0f, static_cast<float>(toolbar.height() - item.height()));
    return gfx::RectF(gfx::PointF(std::clamp(origin.x(), 0.0f, max_x),
                                  std::clamp(origin.y(), 0.0f, max_y)),
                      gfx::SizeF(item.size()));
  }

  float GetLiftedScale() const {
    return 1.0f +
           (kLiftScale - 1.0f) * static_cast<float>(lift_.GetCurrentValue());
  }

  // Moves the slot to where the item would land and draws the item under
  // the pointer.
  void Follow() {
    auto* const toolbar = static_cast<ToolbarView*>(drag_->toolbar.view());
    views::View* const item = drag_->item.view();
    views::View* const slot = drag_->slot.view();
    if (!toolbar || !item || !slot) {
      return;
    }
    const gfx::RectF rect = GetDraggedRect(*toolbar, *item);
    // Where it lands goes by its middle as drawn, and as far past the
    // strip's side as the pointer takes it: an item nearly as wide as the
    // strip has little room to move in it.
    const gfx::PointF middle(
        drag_->pointer.x() - drag_->grab.x() + item->width() / 2.0f,
        rect.CenterPoint().y());
    // Only once the item moved, not at every step of the lift: the layout a
    // slot that moved made is no reason for it to move again.
    std::optional<SlotPlace> place;
    if (drag_->resolved_at != middle) {
      drag_->resolved_at = middle;
      place = ResolveSlot(*toolbar, *item, *slot, middle);
    }
    ZoneMotion& motion = ZoneMotion::For(*toolbar);
    if (place && (slot->parent() != place->zone ||
                  GetSlotIndex(*slot, *item) != place->index)) {
      const ZoneMotion::Shots before = motion.TakeAll(item);
      PutSlot(*slot, *item, *place);
      LayOutNow(*toolbar);
      motion.Animate(before, item);
    }
    SetItemTransform(
        *item, MakeItemTransform(
                   *item, rect.origin() - GetLayoutOrigin(*toolbar, *item),
                   GetLiftedScale()));
    motion.KeepLiftedOnTop();
  }

  void Cancel() {
    if (drag_ && drag_->dragging) {
      Finish(/*commit=*/false, /*animate=*/true);
    }
  }

  // Puts the item into its slot, and the slot's place into the pref when
  // `commit`; otherwise the item goes back to where it was, which is where
  // it still is among the zone's children.
  void Finish(bool commit, bool animate) {
    Drag& drag = *drag_;
    drag.dragging = false;
    drag.over = true;
#if defined(USE_AURA)
    while (!drag.window.windows().empty()) {
      drag.window.Pop()->RemovePreTargetHandler(&watcher_);
    }
#else
    drag.monitor.reset();
#endif
    auto* const toolbar = static_cast<ToolbarView*>(drag.toolbar.view());
    views::View* const item = drag.item.view();
    ZoneMotion::Shots before;
    if (toolbar && item && animate) {
      before = ZoneMotion::For(*toolbar).TakeAll(item);
      before[item] = {GetDraggedRect(*toolbar, *item).origin(),
                      GetLiftedScale()};
    }
    std::optional<SlotPlace> place;
    if (views::View* const slot = drag.slot.view()) {
      if (auto* const zone = views::AsViewClass<SidebarZone>(slot->parent())) {
        if (item) {
          place = SlotPlace{zone, GetSlotIndex(*slot, *item)};
        }
        zone->RemoveChildViewT(slot);
      }
    }
    drag.slot.SetView(nullptr);
    lift_.Reset(0.0);
    if (item) {
      item->ClearProperty(views::kViewIgnoredByLayoutKey);
      ClearItemTransform(*item);
    }
    // A button disabled meanwhile keeps it off: Chromium's toolbar buttons
    // turn it on when they are enabled again.
    if (views::View* const pressed = drag.pressed.view();
        drag.ink_drop_mode && pressed && pressed->GetEnabled()) {
      if (views::InkDropHost* const ink_drop = views::InkDrop::Get(pressed)) {
        ink_drop->SetMode(*drag.ink_drop_mode);
      }
    }
    drag.ink_drop_mode.reset();
    if (!toolbar) {
      return;
    }
    ZoneMotion& motion = ZoneMotion::For(*toolbar);
    if (!animate || !item) {
      motion.Lift(nullptr);
      motion.Stop();
      toolbar->InvalidateLayout();
      return;
    }
    // Not an item Chromium took back meanwhile, as a pinned button that was
    // unpinned.
    if (commit && place && views::IsViewClass<SidebarZone>(item->parent())) {
      MoveItem(*toolbar, GetItemId(*toolbar, item), place->zone->zone(),
               place->index);
    }
    ArrangeZones(*toolbar);
    LayOutNow(*toolbar);
    motion.Land();
    motion.Animate(before);
    // In compact mode the strip stayed for the drag.
    if (BrowserView* const browser_view = GetBrowserViewOf(*toolbar)) {
      RefreshZenModeReveal(*browser_view);
    }
  }

  std::unique_ptr<Drag> drag_;
  DragWatcher watcher_;
  gfx::SlideAnimation lift_{this};
};

}  // namespace

bool CanDragItemsIn(ToolbarView& toolbar) {
  if (!IsToolbarInSidebar(&toolbar)) {
    return false;
  }
  const BrowserView* const browser_view = GetBrowserViewOf(toolbar);
  return browser_view && !browser_view->GetProfile()->IsOffTheRecord();
}

void SetOpensOnRelease(views::Button* button, bool on_release) {
  if (!button) {
    return;
  }
  views::ButtonController* const controller = button->button_controller();
  if (on_release) {
    if (controller->notify_action() ==
        views::ButtonController::NotifyAction::kOnPress) {
      controller->set_notify_action(
          views::ButtonController::NotifyAction::kOnRelease);
      button->SetProperty(kOpensOnPressKey, true);
    }
  } else if (button->GetProperty(kOpensOnPressKey)) {
    controller->set_notify_action(
        views::ButtonController::NotifyAction::kOnPress);
    button->ClearProperty(kOpensOnPressKey);
  }
}

void SetMenusOpenOnRelease(ToolbarView& toolbar, bool on_release) {
  // Wherever it is: a zone may have it.
  SetOpensOnRelease(
      views::Button::AsButton(toolbar.GetViewByID(VIEW_ID_APP_MENU)),
      on_release);
  SetOpensOnRelease(toolbar.avatar_toolbar_button(), on_release);
  SetOpensOnRelease(toolbar.GetExtensionsButton(), on_release);
}

void AttachItemDragger(ToolbarView& toolbar) {
  ItemDragger::Get().Attach(toolbar);
}

void DetachItemDragger(ToolbarView& toolbar) {
  ItemDragger::Get().Detach(toolbar);
}

bool IsDraggingItemIn(const views::View* toolbar) {
  return ItemDragger::Get().IsDragging(toolbar);
}

void AbortItemDrag(ToolbarView& toolbar) {
  ItemDragger::Get().Abort(toolbar);
}

void DropDraggedItem(const views::View& item) {
  ItemDragger::Get().Drop(item);
}

}  // namespace zelium::sidebar_toolbar_internal
