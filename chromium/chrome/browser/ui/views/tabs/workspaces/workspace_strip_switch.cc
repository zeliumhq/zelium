// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

// The switch between workspaces in the workspace strip: the slide of the
// workspaces' columns, and the tab drag that switches workspaces at the
// switcher's dots and at the strip's side edges, pins and unpins the dragged
// tabs by the line of the workspace shown, and rides the slide. Part of
// WorkspaceStrip, see workspace_strip_internal.h.

#include "chrome/browser/ui/views/tabs/workspaces/workspace_strip_internal.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/auto_reset.h"
#include "base/functional/bind.h"
#include "base/i18n/rtl.h"
#include "base/location.h"
#include "base/logging.h"
#include "base/memory/weak_ptr.h"
#include "base/task/single_thread_task_runner.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/vertical_tab_strip_state_controller.h"
#include "chrome/browser/ui/tabs/workspaces/workspace_model.h"
#include "chrome/browser/ui/views/frame/zelium/workspace_switcher.h"
#include "chrome/browser/ui/views/tabs/common/tab_drag_handler.h"
#include "chrome/browser/ui/views/tabs/common/tab_strip_collection_controller.h"
#include "chrome/browser/ui/views/tabs/common/tab_strip_utils.h"
#include "chrome/browser/ui/views/tabs/common/tab_strip_view.h"
#include "chrome/browser/ui/views/tabs/common/unpinned_tab_container_view.h"
#include "chrome/browser/ui/views/tabs/dragging/drag_session_data.h"
#include "chrome/browser/ui/views/tabs/dragging/tab_drag_controller.h"
#include "chrome/browser/ui/views/tabs/shared/tab_strip_types.h"
#include "chrome/browser/ui/views/tabs/workspaces/workspace_strip.h"
#include "chrome/browser/ui/views/tabs/workspaces/workspace_strip_views.h"
#include "chrome/browser/ui/views/tabs/zelium/tab_press.h"
#include "components/tabs/public/tab_interface.h"
#include "ui/base/class_property.h"
#include "ui/base/models/list_selection_model.h"
#include "ui/compositor/layer.h"
#include "ui/events/event.h"
#include "ui/events/event_constants.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/slide_animation.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/transform.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/view.h"
#include "ui/views/view_tracker.h"
#include "ui/views/view_utils.h"
#include "ui/views/zelium_layer_reorder.h"

namespace zelium {

using workspace_strip_internal::GetRowTab;

namespace {

// A tab dragged to the strip's side edge switches to the workspace on that
// side after this long there, and again after each further wait, as Zen's
// zen.tabs.dnd-switch-space-delay. Zen's zen.workspaces.dnd-switch-padding
// reaches as far out of the strip, where the drag here would leave it.
constexpr base::TimeDelta kDragSwitchDelay = base::Milliseconds(500);
constexpr int kDragSwitchEdge = 20;

// The step response of a critically damped spring at `t` of its time,
// normalized to end at 1: x = 1 - (1 + wt) e^-wt, with wt = 9.23 at the end,
// where Motion's spring of Zen has less than 0.1 % of the way left.
double SpringProgress(double t) {
  constexpr double kEnd = 9.23;
  const double wt = std::clamp(t, 0.0, 1.0) * kEnd;
  const double end = 1.0 - (1.0 + kEnd) * std::exp(-kEnd);
  return (1.0 - (1.0 + wt) * std::exp(-wt)) / end;
}

// Set on the rows and pages the slide moves, while it holds their layers.
DEFINE_UI_CLASS_PROPERTY_KEY(bool, kWorkspaceRowSlidingKey, false)

// The container's background, the tab tree's guide lines, is painted beside
// the rows and has to follow them when they move by their transforms.
void RepaintBackground(views::View* container) {
  if (container && container->GetBackground()) {
    container->SchedulePaint();
  }
}

gfx::Transform GetSlideTransform(float x) {
  gfx::Transform transform;
  transform.Translate(x, 0);
  return transform;
}

// Gives back the place of a row the slide moved by `slide`, unless a tab drag
// took the row over meanwhile and moves it with a transform of its own.
void ReleaseSlidingRow(views::View* row, const gfx::Transform& slide) {
  if (row->layer() && row->layer()->transform() == slide) {
    row->SetTransform(gfx::Transform());
  }
  row->ClearProperty(kWorkspaceRowSlidingKey);
  ReleaseViewLayer(row);
  RepaintBackground(row->parent());
}

}  // namespace

bool IsWorkspaceRowSliding(const views::View* row) {
  return row->GetProperty(kWorkspaceRowSlidingKey);
}

// The slide.

std::optional<int> WorkspaceStrip::ColumnOfWorkspace(
    const std::string& id) const {
  if (id == primary_) {
    return 0;
  }
  if (!secondary_.empty() && id == secondary_) {
    return 1;
  }
  return std::nullopt;
}

int WorkspaceStrip::XOffset(int column) const {
  if (column == 0) {
    return 0;
  }
  const float x = direction_ * GetSlideWidth();
  return static_cast<int>(std::lround(base::i18n::IsRTL() ? -x : x));
}

float WorkspaceStrip::GetRowSlideX(const views::View* row) const {
  return row->GetProperty(kWorkspaceRowSlidingKey) ? slide_x_ : 0.0f;
}

float WorkspaceStrip::GetSlideX() const {
  const UnpinnedTabContainerView* const container = GetContainer();
  const float scale = container && container->layer()
                          ? container->layer()->device_scale_factor()
                          : 1.0f;
  return std::round(offset_ * scale) / scale;
}

bool WorkspaceStrip::SlidesWithColumn(const views::View* child) const {
  if (!model_) {
    return false;
  }
  if (const tabs::TabInterface* const tab = GetRowTab(child)) {
    return !IsLiftedRow(child) &&
           ColumnOfWorkspace(model_->GetWorkspaceOf(tab)).has_value();
  }
  for (const std::string* const id : {&primary_, &secondary_}) {
    auto it = id->empty() ? pages_.end() : pages_.find(*id);
    if (it == pages_.end()) {
      continue;
    }
    const Page& page = it->second;
    if (child == page.header.get() || child == page.line.get() ||
        child == page.new_tab.get() || child == page.form.get()) {
      return true;
    }
  }
  return false;
}

void WorkspaceStrip::UpdateSlideTransforms() {
  UnpinnedTabContainerView* const container = GetContainer();
  // A tab drag that has started moves its rows by transforms of its own. A
  // press on a row starts none yet, and the row goes on with its column.
  TabStripCollectionController* const controller = GetCollectionController();
  TabDragController* const drag =
      controller && container && container->IsDragging()
          ? controller->GetDragHandler().GetDragController()
          : nullptr;
  const auto is_dragged = [&](const views::View& row) {
    return drag && drag->started_drag() && container->IsViewDragging(row);
  };
  // A row that left the container, or that a drag took or the strip carries,
  // goes its own way.
  const auto slides_on = [&](const views::View& row) {
    return container && row.parent() == container && !is_dragged(row) &&
           !IsLiftedRow(&row);
  };
  // The rows of two workspaces take or lose their layers together.
  views::ScopedLayerReorder reorder(container);
  const gfx::Transform previous = GetSlideTransform(slide_x_);
  std::erase_if(sliding_rows_, [&](const auto& tracker) {
    views::View* const row = tracker->view();
    if (row && slides_on(*row)) {
      return false;
    }
    if (row) {
      ReleaseSlidingRow(row, previous);
    }
    return true;
  });
  if (!container) {
    return;
  }
  // Rows of the column coming in take their layers while still hidden, so
  // they show where the slide has got to as the layout shows them.
  for (views::View* const child : container->children()) {
    if (!child->GetProperty(kWorkspaceRowSlidingKey) && !is_dragged(*child) &&
        SlidesWithColumn(child)) {
      child->SetProperty(kWorkspaceRowSlidingKey, true);
      AcquireViewLayer(child);
      sliding_rows_.push_back(std::make_unique<views::ViewTracker>(child));
    }
  }
  // Views mirror their bounds in a right-to-left UI, not their transforms:
  // the offset moves the columns the same way on the screen either way, as
  // XOffset() mirrored puts them.
  slide_x_ = GetSlideX();
  const gfx::Transform transform = GetSlideTransform(slide_x_);
  bool moved = false;
  for (const auto& tracker : sliding_rows_) {
    views::View* const row = tracker->view();
    // A press narrows a row by its transform too: the slide takes it over,
    // and the row is its full width while it moves.
    CancelTabPress(*row);
    if (row->layer()->transform() != transform) {
      row->SetTransform(transform);
      moved = true;
    }
  }
  if (moved) {
    RepaintBackground(container);
  }
}

void WorkspaceStrip::ReleaseSlidingRows() {
  views::ScopedLayerReorder reorder(GetContainer());
  const gfx::Transform slide = GetSlideTransform(slide_x_);
  for (const auto& tracker : sliding_rows_) {
    if (views::View* const row = tracker->view()) {
      ReleaseSlidingRow(row, slide);
    }
  }
  sliding_rows_.clear();
  slide_x_ = 0;
}

void WorkspaceStrip::OnActiveWorkspaceChanged(const std::string& from,
                                              const std::string& to,
                                              int direction) {
  VLOG(1) << "workspaces: switch " << from << " -> " << to << " ("
          << direction << "), primary " << primary_ << ", swipe " << swipe_;
  // The tabs of a drag stay in the workspace they leave while the columns
  // slide, and go to the one shown once they are still (FlushCarry()). A
  // switch during the slide only sends them further: they change their
  // workspace once, and never while the model tells its observers of a
  // change, which may not nest.
  std::optional<Carry> carry = std::exchange(carry_, std::nullopt);
  if (!carry) {
    if (const std::optional<std::vector<tabs::TabInterface*>> dragged =
            GetDraggedTabs()) {
      carry.emplace();
      for (const tabs::TabInterface* const tab : *dragged) {
        carry->tabs.push_back(tab->GetHandle());
      }
    }
  }
  // Tabs already let go stay bound for where they were dropped.
  if (carry && !carry->drop && !carry->ended) {
    carry->to = to;
  }
  if (swipe_ && to == secondary_) {
    // A swipe that switched: the columns go on from where the fingers left
    // them.
    swipe_ = false;
    carry_ = std::move(carry);
    AnimateTo(-direction_ * GetSlideWidth());
    return;
  }
  swipe_ = false;
  // Any switch away from the form cancels the creation, as in Zen.
  if (!creating_id_.empty() && from == creating_id_ && to != creating_id_) {
    CancelCreation(/*switch_back=*/false);
  }
  // Zen completes a running switch before it starts the next one. The
  // container computes its target layout as soon as it is invalidated, so
  // it is invalidated once the new slide is set up, never in between.
  FinishSlide(/*relayout=*/false);
  carry_ = std::move(carry);
  if (!gfx::Animation::ShouldRenderRichAnimation() || !GetContainer() ||
      !GetContainer()->GetWidget()) {
    primary_ = to;
    FlushPagesAfterSlide();
    Relayout();
    ScheduleCarryFlush();
    return;
  }
  primary_ = from;
  secondary_ = to;
  direction_ = direction;
  offset_ = 0;
  // The layout puts the columns side by side once; the frames of the slide
  // only move their layers.
  Relayout();
  UpdateSlideTransforms();
  AnimateTo(-direction_ * GetSlideWidth());
}

void WorkspaceStrip::AnimationProgressed(const gfx::Animation* animation) {
  if (animation == &fold_) {
    FadeFoldingRows();
    return;
  }
  offset_ = slide_from_ +
            (slide_to_ - slide_from_) *
                static_cast<float>(SpringProgress(slide_.GetCurrentValue()));
  UpdateSlideTransforms();
}

void WorkspaceStrip::AnimationEnded(const gfx::Animation* animation) {
  if (animation == &fold_) {
    FinishFold(/*relayout=*/true);
    return;
  }
  if (!finishing_) {
    // The columns lay out at rest while the strip still carries the dragged
    // tabs, which snaps them there. The spring that takes the tabs in starts
    // from that layout, not from the one that has the column beside the strip.
    FinishSlide();
    base::WeakPtr<WorkspaceStrip> self = weak_factory_.GetWeakPtr();
    FlushCarry();
    if (!self) {
      return;
    }
    Relayout();
    FlushPagesAfterSlide();
    // The form may already have focus, or Tab may have moved it on.
    if (Page* const page = FindPage(creating_id_); page && page->form) {
      page->form->FocusIfPending();
    }
  }
}

float WorkspaceStrip::GetSlideWidth() const {
  const auto* const strip = views::AsViewClass<TabStripView>(tab_strip_view_);
  const views::ScrollView* const scroll =
      strip ? strip->unpinned_tabs_scroll_view() : nullptr;
  return scroll && scroll->width() > 0
             ? static_cast<float>(scroll->width())
             : static_cast<float>(tab_strip_view_->width());
}

void WorkspaceStrip::AnimateTo(float target) {
  slide_from_ = offset_;
  slide_to_ = target;
  if (!gfx::Animation::ShouldRenderRichAnimation()) {
    FinishSlide();
    return;
  }
  slide_.Reset(0);
  slide_.Show();
}

void WorkspaceStrip::FinishSlide(bool relayout) {
  if (slide_.is_animating()) {
    base::AutoReset<bool> finishing(&finishing_, true);
    slide_.End();
  }
  secondary_.clear();
  if (model_) {
    primary_ = model_->active_id();
  }
  offset_ = 0;
  slide_from_ = slide_to_ = 0;
  swipe_ = false;
  // The rows take their places at rest in the same frame as the layout that
  // follows puts the column shown there.
  ReleaseSlidingRows();
  if (relayout) {
    Relayout();
  }
  ScheduleCarryFlush();
}

// The tab drag.

void WorkspaceStrip::UpdateDrag(const gfx::Point& point_in_screen) {
  if (!model_) {
    return;
  }
  drag_point_ = point_in_screen;
  // The step FlushCarry() replays at the pointer only places the tabs: the
  // pointer may still be on a dot or at the edge it switched from.
  if (replaying_) {
    UpdatePins(point_in_screen);
    return;
  }
  if (const std::optional<std::string> dot =
          HoverWorkspaceDotInDrag(tab_strip_model_, point_in_screen)) {
    drag_switch_timer_.Stop();
    if (*dot != model_->active_id() && creating_id_.empty()) {
      model_->Activate(*dot);
    }
    return;
  }
  // A drag that starts at the edge, with the pointer on a favicon, has to
  // leave it once before the edge switches.
  if (GetDragSwitchDirection(point_in_screen) == 0) {
    drag_edge_armed_ = true;
    drag_switch_timer_.Stop();
  } else if (drag_edge_armed_ && !drag_switch_timer_.IsRunning()) {
    drag_switch_timer_.Start(FROM_HERE, kDragSwitchDelay, this,
                             &WorkspaceStrip::OnDragSwitchTimer);
  }
  UpdatePins(point_in_screen);
}

void WorkspaceStrip::UpdatePins(const gfx::Point& point_in_screen) {
  UnpinnedTabContainerView* const container = GetContainer();
  if (!model_ || !container || !pin_line_y_ || !secondary_.empty() ||
      !creating_id_.empty() || primary_ != model_->active_id()) {
    return;
  }
  gfx::Point point = point_in_screen;
  views::View::ConvertPointFromScreen(container, &point);
  if (point.y() >= container->height()) {
    return;
  }
  const bool pinned = point.y() < *pin_line_y_;
  TabStripModel* const strip = model_->model();
  std::vector<tabs::TabInterface*> tabs;
  for (size_t index :
       strip->selection_model().GetListSelectionModel().selected_indices()) {
    tabs::TabInterface* const tab =
        strip->GetTabAtIndex(static_cast<int>(index));
    if (!tab->IsPinned() && !tab->GetGroup() &&
        model_->GetWorkspaceOf(tab) == model_->active_id() &&
        model_->IsPinned(tab) != pinned) {
      tabs.push_back(tab);
    }
  }
  for (tabs::TabInterface* const tab : tabs) {
    VLOG(1) << "workspaces: drag " << (pinned ? "pins" : "unpins")
            << " a tab at y " << point.y() << ", line " << *pin_line_y_;
    model_->SetPinned(tab, pinned, /*move=*/false);
  }
}

bool WorkspaceStrip::DeferDrop(EndDragReason reason) {
  if (!carry_ || carry_->ended) {
    return false;
  }
  const bool release = reason == EndDragReason::kComplete ||
                       reason == EndDragReason::kCaptureLost;
  if (carry_->drop) {
    if (!release) {
      Settle();
    }
    return true;
  }
  if (!release) {
    return false;
  }
  carry_->drop = true;
  drag_switch_timer_.Stop();
  return true;
}

bool WorkspaceStrip::IsLiftedRow(const views::View* row) const {
  if (!carry_) {
    return false;
  }
  const tabs::TabInterface* const tab = GetRowTab(row);
  return tab && std::ranges::find(carry_->tabs, tab->GetHandle()) !=
                    carry_->tabs.end();
}

void WorkspaceStrip::StartDrag() {
  drag_edge_armed_ = false;
  drag_point_.reset();
  drag_switch_timer_.Stop();
}

void WorkspaceStrip::EndDrag() {
  drag_switch_timer_.Stop();
  ClearWorkspaceDotHoverInDrag(tab_strip_model_);
  if (carry_) {
    carry_->ended = true;
  }
}

void WorkspaceStrip::Settle() {
  if (!carry_ || (!carry_->drop && !carry_->ended)) {
    return;
  }
  base::WeakPtr<WorkspaceStrip> self = weak_factory_.GetWeakPtr();
  // At rest first, as when the slide ends by itself (AnimationEnded()).
  FinishSlide();
  FlushCarry();
  if (self) {
    Relayout();
    FlushPagesAfterSlide();
  }
}

std::optional<std::vector<tabs::TabInterface*>>
WorkspaceStrip::GetDraggedTabs() {
  TabStripCollectionController* const controller = GetCollectionController();
  if (!controller || (carry_ && (carry_->drop || carry_->ended))) {
    return std::nullopt;
  }
  TabDragHandler& handler = controller->GetDragHandler();
  if (!handler.IsDragging() || !handler.GetDragController() ||
      !handler.GetDragController()->started_drag()) {
    return std::nullopt;
  }
  std::vector<tabs::TabInterface*> tabs;
  for (const TabDragData& data :
       handler.GetDragController()->GetSessionData().tab_drag_data_) {
    if (data.contents) {
      tabs.push_back(tabs::TabInterface::GetFromContents(data.contents));
    }
  }
  return tabs;
}

int WorkspaceStrip::GetDragSwitchDirection(const gfx::Point& point_in_screen) {
  TabStripCollectionController* const controller = GetCollectionController();
  if (!controller ||
      (controller->GetStateController() &&
       controller->GetStateController()->GetCollapseState() !=
           tabs::VerticalTabStripCollapseState::kExpanded)) {
    return 0;
  }
  const gfx::Rect bounds = tab_strip_view_->GetBoundsInScreen();
  if (bounds.width() <= 2 * kDragSwitchEdge ||
      point_in_screen.y() < bounds.y() ||
      point_in_screen.y() >= bounds.bottom()) {
    return 0;
  }
  int direction = 0;
  if (point_in_screen.x() < bounds.x() + kDragSwitchEdge) {
    direction = -1;
  } else if (point_in_screen.x() >= bounds.right() - kDragSwitchEdge) {
    direction = 1;
  }
  return base::i18n::IsRTL() ? -direction : direction;
}

void WorkspaceStrip::OnDragSwitchTimer() {
  if (!model_ || !GetDraggedTabs() || !drag_point_) {
    drag_switch_timer_.Stop();
    return;
  }
  const int direction = GetDragSwitchDirection(*drag_point_);
  if (direction == 0) {
    drag_switch_timer_.Stop();
    return;
  }
  if (creating_id_.empty()) {
    VLOG(1) << "workspaces: a drag at the edge switches " << direction;
    model_->ActivateRelative(direction);
  }
}

void WorkspaceStrip::ScheduleCarryFlush() {
  if (!carry_) {
    return;
  }
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(
                     [](base::WeakPtr<WorkspaceStrip> strip) {
                       if (strip && strip->secondary_.empty() &&
                           !strip->slide_.is_animating()) {
                         strip->FlushCarry();
                       }
                     },
                     weak_factory_.GetWeakPtr()));
}

void WorkspaceStrip::FlushCarry() {
  if (!carry_) {
    return;
  }
  const Carry carry = *std::exchange(carry_, std::nullopt);
  base::WeakPtr<WorkspaceStrip> self = weak_factory_.GetWeakPtr();
  MoveCarriedTabs(carry);
  // A drop that waited for the slide lands now that the tabs are under the
  // pointer.
  if (self && carry.drop && !carry.ended) {
    if (TabStripCollectionController* const controller =
            GetCollectionController()) {
      controller->GetDragHandler().EndDrag(EndDragReason::kComplete);
    }
  }
}

void WorkspaceStrip::MoveCarriedTabs(const Carry& carry) {
  if (!model_) {
    return;
  }
  std::vector<tabs::TabInterface*> tabs;
  for (const tabs::TabHandle& handle : carry.tabs) {
    if (tabs::TabInterface* const tab = handle.Get()) {
      tabs.push_back(tab);
    }
  }
  TabStripCollectionController* const controller = GetCollectionController();
  // The rows move on the strip's spring rather than jump.
  std::optional<base::AutoReset<bool>> animate_layout;
  if (controller) {
    animate_layout.emplace(controller->ScopedAnimateLayout());
  }
  model_->CarryDraggedTabs(tabs, carry.to);
  UnpinnedTabContainerView* const container = GetContainer();
  if (carry.ended || carry.to != model_->active_id() || !controller ||
      !container || !drag_point_ ||
      !controller->GetDragHandler().IsDragging()) {
    return;
  }
  gfx::Point point = *drag_point_;
  views::View::ConvertPointFromScreen(container, &point);
  const ui::MouseEvent event(ui::EventType::kMouseDragged, point,
                             *drag_point_, base::TimeTicks::Now(),
                             ui::EF_LEFT_MOUSE_BUTTON, 0);
  base::WeakPtr<WorkspaceStrip> self = weak_factory_.GetWeakPtr();
  // The drag springs the rows by itself, and may take the strip with it.
  animate_layout.reset();
  replaying_ = true;
  controller->GetDragHandler().ContinueDrag(*container, event);
  if (self) {
    replaying_ = false;
  }
}

}  // namespace zelium
