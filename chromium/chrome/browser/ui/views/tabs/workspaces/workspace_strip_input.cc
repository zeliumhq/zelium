// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

// Input on the workspace strip: touchpad swipes and mouse wheels that switch
// workspaces, double clicks on a tab's row and on an Essential, and the field
// over a row's title that renames its tab. Part of WorkspaceStrip, see
// workspace_strip_internal.h.

#include "chrome/browser/ui/views/tabs/workspaces/workspace_strip_internal.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "base/functional/bind.h"
#include "base/location.h"
#include "base/logging.h"
#include "base/memory/weak_ptr.h"
#include "base/task/single_thread_task_runner.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "chrome/browser/ui/tabs/helium_pins_util.h"
#include "chrome/browser/ui/tabs/workspaces/workspace_model.h"
#include "chrome/browser/ui/views/tabs/common/tab_view.h"
#include "chrome/browser/ui/views/tabs/common/unpinned_tab_container_view.h"
#include "chrome/browser/ui/views/tabs/tab/tab_title.h"
#include "chrome/browser/ui/views/tabs/workspaces/workspace_strip.h"
#include "chrome/browser/ui/views/tabs/workspaces/workspace_strip_views.h"
#include "chrome/browser/ui/window_metadata/window_metadata_controller.h"
#include "components/tabs/public/tab_interface.h"
#include "ui/events/event.h"
#include "ui/events/event_constants.h"
#include "ui/events/event_target.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/view.h"
#include "ui/views/view_tracker.h"
#include "ui/views/view_utils.h"

namespace zelium {

using workspace_strip_internal::FocusPage;
using workspace_strip_internal::NameField;

namespace {

// How far a touchpad swipe has to go, as a part of the strip's width, to
// switch when the fingers lift, and how fast it may be instead.
constexpr float kSwipeCommitFraction = 0.25f;
constexpr float kSwipeFlingSpeed = 1200.0f;
// A fling switches only once the swipe went this part of the width.
constexpr float kSwipeFlingFraction = 0.12f;
constexpr float kSwipeAxisLock = 12.0f;
// Wheel events without a phase end a swipe after this long without another.
constexpr base::TimeDelta kSwipeIdleEnd = base::Milliseconds(160);
// A mouse's horizontal wheel switches a step at most this often.
constexpr base::TimeDelta kWheelCooldown = base::Milliseconds(200);

}  // namespace

void WorkspaceStrip::OnTabRenameRequested(tabs::TabInterface* tab) {
  TabView* const tab_view = FindTabView(GetContainer(), tab);
  if (!tab_view) {
    return;
  }
  views::Label* const title = FindTitle(tab_view);
  if (!title || !title->GetVisible() || title->bounds().IsEmpty()) {
    return;
  }
  if (rename_field_) {
    rename_field_->Finish(std::nullopt);
  }
  auto field = std::make_unique<NameField>(
      base::BindOnce(&WorkspaceStrip::OnTabRenamed,
                     weak_factory_.GetWeakPtr(), tab->GetHandle()),
      /*empty_clears=*/true);
  field->SetFontList(title->font_list());
  field->SetText(title->GetText());
  field->SetColor(title->GetEnabledColor());
  field->SetBoundsRect(title->bounds());
  // The row's layout shows its title again whenever it runs, so the title
  // stays and is empty while the field is over it (GetWorkspaceTabTitle()).
  renaming_tab_ = tab->GetHandle();
  RefreshTabTitle(tab);
  rename_field_ = tab_view->AddChildView(std::move(field));
  rename_field_->RequestFocus();
  rename_field_->SelectAll(false);
}

void WorkspaceStrip::OnMouseEvent(ui::MouseEvent* event) {
  if (event->type() == ui::EventType::kMousewheel) {
    OnWheel(static_cast<ui::MouseWheelEvent*>(event));
    return;
  }
  // A double click on a tab's row renames it, as in Zen. After the release,
  // which would otherwise take the focus from the field. A double click on
  // an Essential takes it back to its pinned URL, as in Zen.
  if (event->type() == ui::EventType::kMousePressed) {
    rename_on_release_ = tabs::TabHandle::Null();
    reset_on_release_ = tabs::TabHandle::Null();
    if (event->IsOnlyLeftMouseButton() && event->GetClickCount() == 2) {
      if (const tabs::TabInterface* const tab = GetDoubleClickedTab(*event)) {
        rename_on_release_ = tab->GetHandle();
      } else if (const tabs::TabInterface* const essential =
                     GetDoubleClickedEssential(*event)) {
        reset_on_release_ = essential->GetHandle();
      }
    }
  } else if (event->type() == ui::EventType::kMouseReleased) {
    if (tabs::TabInterface* const essential =
            std::exchange(reset_on_release_, tabs::TabHandle::Null()).Get();
        essential && helium_pins::CanReturnToPinnedUrl(essential)) {
      helium_pins::ReturnToPinnedUrl(essential);
    }
    if (tabs::TabInterface* const tab =
            std::exchange(rename_on_release_, tabs::TabHandle::Null()).Get();
        tab && model_) {
      base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE,
          base::BindOnce(
              [](base::WeakPtr<WorkspaceModel> model, tabs::TabHandle handle) {
                if (model && handle.Get()) {
                  model->RequestRename(handle.Get());
                }
              },
              model_, tab->GetHandle()));
    }
  }
}

void WorkspaceStrip::OnScrollEvent(ui::ScrollEvent* event) {
  VLOG(1) << "workspaces: scroll " << static_cast<int>(event->type()) << " "
          << event->x_offset() << "," << event->y_offset() << " phase "
          << static_cast<int>(event->phase()) << " momentum "
          << static_cast<int>(event->momentum_phase());
  last_scroll_event_ = base::TimeTicks::Now();
  switch (event->type()) {
    case ui::EventType::kScrollFlingCancel:
      // Fingers on the touchpad: a new gesture may start.
      ResetSwipeTracking();
      break;
    case ui::EventType::kScroll:
      if (TrackSwipe(event->x_offset(), event->y_offset())) {
        event->SetHandled();
      }
      break;
    case ui::EventType::kScrollFlingStart:
      if (swipe_) {
        // A fling's offsets are its velocity, in DIP a second.
        EndSwipe(event->x_offset());
        event->SetHandled();
      }
      ResetSwipeTracking();
      break;
    default:
      break;
  }
}

// Swipes.

void WorkspaceStrip::ResetSwipeTracking() {
  track_x_ = track_y_ = 0;
  axis_ = Axis::kNone;
}

bool WorkspaceStrip::TrackSwipe(float dx, float dy) {
  if (!model_ || model_->workspaces().size() < 2) {
    return false;
  }
  if (axis_ == Axis::kNone) {
    track_x_ += dx;
    track_y_ += dy;
    if (std::abs(track_x_) < kSwipeAxisLock &&
        std::abs(track_y_) < kSwipeAxisLock) {
      return false;
    }
    axis_ = std::abs(track_x_) > std::abs(track_y_) ? Axis::kHorizontal
                                                    : Axis::kVertical;
    if (axis_ == Axis::kHorizontal) {
      BeginSwipe();
      UpdateSwipe(track_x_);
      return true;
    }
    return false;
  }
  if (axis_ != Axis::kHorizontal) {
    return false;
  }
  UpdateSwipe(dx);
  return true;
}

void WorkspaceStrip::BeginSwipe() {
  // A drop that waits for the slide lands before the fingers move the
  // columns, which would keep the slide from ever ending.
  Settle();
  FinishSlide();
  swipe_ = true;
  raw_offset_ = 0;
  offset_ = 0;
  primary_ = model_->active_id();
  last_swipe_time_ = base::TimeTicks::Now();
  swipe_speed_ = 0;
}

void WorkspaceStrip::UpdateSwipe(float dx) {
  if (!swipe_ || !model_) {
    return;
  }
  const base::TimeTicks now = base::TimeTicks::Now();
  const float seconds = std::max(
      0.004f, static_cast<float>((now - last_swipe_time_).InSecondsF()));
  last_swipe_time_ = now;
  swipe_speed_ = 0.6f * swipe_speed_ + 0.4f * (dx / seconds);
  raw_offset_ += dx;

  // The column beside the one shown follows the fingers in: the next one
  // from the right as they move left.
  const std::string previous_secondary = secondary_;
  const int previous_direction = direction_;
  const int direction = raw_offset_ < 0 ? 1 : -1;
  const int index = model_->active_index() + direction;
  const bool has_neighbour =
      index >= 0 && index < static_cast<int>(model_->workspaces().size());
  const float width = GetSlideWidth();
  if (has_neighbour) {
    const std::string& neighbour = model_->workspaces()[index].id;
    if (neighbour != secondary_ || direction != direction_) {
      secondary_ = neighbour;
      direction_ = direction;
    }
    offset_ = std::clamp(raw_offset_, -width, width);
  } else {
    // Past the first or the last workspace the column holds back.
    secondary_.clear();
    const float pull = std::abs(raw_offset_);
    offset_ = std::copysign(width * 0.12f * (1.0f - std::exp(-pull / width)),
                            raw_offset_);
  }
  // The columns are laid out again only when another one comes in beside
  // the one shown; the fingers move them by their layers.
  if (secondary_ != previous_secondary || direction_ != previous_direction) {
    Relayout();
  }
  UpdateSlideTransforms();
  swipe_idle_.Start(FROM_HERE, kSwipeIdleEnd,
                    base::BindOnce(&WorkspaceStrip::EndSwipe,
                                   base::Unretained(this), 0.0f));
}

void WorkspaceStrip::EndSwipe(float speed) {
  swipe_idle_.Stop();
  if (!swipe_ || !model_) {
    return;
  }
  if (speed == 0.0f) {
    speed = swipe_speed_;
  }
  const float width = GetSlideWidth();
  VLOG(1) << "workspaces: swipe ends at " << offset_ << " speed " << speed;
  const bool toward = !secondary_.empty() &&
                      std::abs(offset_) >= width * kSwipeCommitFraction;
  const bool flung = !secondary_.empty() &&
                     std::abs(speed) >= kSwipeFlingSpeed &&
                     std::signbit(speed) == std::signbit(offset_) &&
                     std::abs(offset_) >= width * kSwipeFlingFraction;
  if (toward || flung) {
    // OnActiveWorkspaceChanged() animates the rest of the way.
    model_->Activate(secondary_);
    if (swipe_) {
      swipe_ = false;
      AnimateTo(-direction_ * width);
    }
    return;
  }
  swipe_ = false;
  AnimateTo(0);
}

void WorkspaceStrip::OnWheel(ui::MouseWheelEvent* event) {
  VLOG(1) << "workspaces: wheel " << event->x_offset() << ","
          << event->y_offset() << " flags " << event->flags();
  if (!model_ || model_->workspaces().size() < 2) {
    return;
  }
  // A touchpad's scroll comes as a scroll event and then as a wheel event
  // too, which isn't a mouse's.
  if (base::TimeTicks::Now() - last_scroll_event_ < kWheelCooldown) {
    if (axis_ == Axis::kHorizontal || swipe_) {
      event->SetHandled();
    }
    return;
  }
  const bool precise = event->flags() & ui::EF_PRECISION_SCROLLING_DELTA;
  if (precise) {
    // A touchpad without scroll phases: its scrolls come as precise wheel
    // events, and the swipe ends when they stop.
    if (TrackSwipe(event->x_offset(), event->y_offset())) {
      event->SetHandled();
    } else if (axis_ == Axis::kNone || axis_ == Axis::kVertical) {
      wheel_reset_.Start(FROM_HERE, kSwipeIdleEnd,
                         base::BindOnce(&WorkspaceStrip::ResetSwipeTracking,
                                        base::Unretained(this)));
    }
    return;
  }
  // A mouse: its horizontal wheel, or the vertical one with Ctrl, steps
  // through the workspaces as in Zen.
  int delta = 0;
  if (event->x_offset() != 0) {
    delta = event->x_offset() > 0 ? -1 : 1;
  } else if (event->IsControlDown() && event->y_offset() != 0) {
    delta = event->y_offset() > 0 ? -1 : 1;
  }
  if (delta == 0) {
    return;
  }
  event->SetHandled();
  const base::TimeTicks now = base::TimeTicks::Now();
  if (now - last_wheel_step_ < kWheelCooldown) {
    return;
  }
  last_wheel_step_ = now;
  model_->ActivateRelative(delta);
}

// Double clicks and the tab renamer.

// static
views::Label* WorkspaceStrip::FindTitle(TabView* tab_view) {
  for (views::View* const child : tab_view->children()) {
    if (auto* const title = views::AsViewClass<TabTitle>(child)) {
      return title;
    }
  }
  return nullptr;
}

void WorkspaceStrip::RefreshTabTitle(const tabs::TabInterface* tab) {
  TabView* const tab_view = FindTabView(GetContainer(), tab);
  views::Label* const title = tab_view ? FindTitle(tab_view) : nullptr;
  if (!title || tab_view->data().should_render_loading_title) {
    return;
  }
  title->SetText(GetWorkspaceTabTitle(
      *tab_view,
      WindowMetadataController::FormatTitleForDisplay(tab_view->data().title)));
}

const tabs::TabInterface* WorkspaceStrip::GetDoubleClickedTab(
    const ui::MouseEvent& event) {
  UnpinnedTabContainerView* const container = GetContainer();
  if (!model_ || !container || !event.target()) {
    return nullptr;
  }
  for (views::View* view = static_cast<views::View*>(event.target()); view;
       view = view->parent()) {
    if (views::IsViewClass<views::Button>(view) ||
        views::IsViewClass<views::Textfield>(view)) {
      return nullptr;
    }
    if (auto* const tab_view = views::AsViewClass<TabView>(view)) {
      const tabs::TabInterface* const tab =
          tab_view->collection_node() ? tab_view->GetTabInterface() : nullptr;
      return tab && !tab->IsPinned() && container->Contains(tab_view)
                 ? tab
                 : nullptr;
    }
  }
  return nullptr;
}

const tabs::TabInterface* WorkspaceStrip::GetDoubleClickedEssential(
    const ui::MouseEvent& event) {
  for (views::View* view = static_cast<views::View*>(event.target()); view;
       view = view->parent()) {
    if (views::IsViewClass<views::Button>(view)) {
      return nullptr;
    }
    if (auto* const tab_view = views::AsViewClass<TabView>(view)) {
      const tabs::TabInterface* const tab =
          tab_view->collection_node() ? tab_view->GetTabInterface() : nullptr;
      return tab && tab->IsPinned() ? tab : nullptr;
    }
  }
  return nullptr;
}

// static
TabView* WorkspaceStrip::FindTabView(views::View* view,
                                     const tabs::TabInterface* tab) {
  if (!view) {
    return nullptr;
  }
  if (auto* const tab_view = views::AsViewClass<TabView>(view)) {
    return tab_view->collection_node() && tab_view->GetTabInterface() == tab
               ? tab_view
               : nullptr;
  }
  for (views::View* const child : view->children()) {
    if (TabView* const found = FindTabView(child, tab)) {
      return found;
    }
  }
  return nullptr;
}

void WorkspaceStrip::OnTabRenamed(tabs::TabHandle handle,
                                  std::optional<std::u16string> title) {
  renaming_tab_ = tabs::TabHandle::Null();
  // The field may be in its own key handler: it goes after this task.
  if (NameField* const field = rename_field_.get()) {
    rename_field_ = nullptr;
    // Hiding a focused field would hand the focus to the next button, the
    // "New Tab" row. The page takes it back instead.
    if (field->HasFocus()) {
      FocusPage(tab_strip_model_);
    }
    field->SetVisible(false);
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(
            [](std::unique_ptr<views::ViewTracker> tracker) {
              if (views::View* const view = tracker->view();
                  view && view->parent()) {
                view->parent()->RemoveChildViewT(view);
              }
            },
            std::make_unique<views::ViewTracker>(field)));
  }
  tabs::TabInterface* const tab = handle.Get();
  if (!tab || !model_) {
    return;
  }
  // An empty title isn't a cancel here: it gives the page's title back.
  if (title.has_value()) {
    model_->SetCustomTitle(tab, *title);
  }
  RefreshTabTitle(tab);
}

std::u16string GetWorkspaceTabTitle(const TabView& tab_view,
                                    std::u16string title) {
  if (!tab_view.collection_node()) {
    return title;
  }
  const tabs::TabInterface* const tab = tab_view.GetTabInterface();
  // The field over the row shows the title while the user renames the tab.
  if (WorkspaceStrip* const strip = WorkspaceStrip::For(&tab_view);
      strip && strip->IsRenaming(tab)) {
    return std::u16string();
  }
  const WorkspaceModel* const model =
      tab && !tab->IsPinned() ? WorkspaceModel::ForTab(tab) : nullptr;
  std::u16string custom = model ? model->GetCustomTitle(tab) : std::u16string();
  return custom.empty() ? title : custom;
}

}  // namespace zelium
