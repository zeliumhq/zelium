// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/tabs/zelium/tab_selection_reset.h"

#include <memory>

#include "base/memory/raw_ptr.h"
#include "base/scoped_observation.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/tabs/common/split_tab_view.h"
#include "chrome/browser/ui/views/tabs/common/tab_group_header_view.h"
#include "chrome/browser/ui/views/tabs/common/tab_view.h"
#include "chrome/browser/ui/views/tabs/dragging/tab_drag_controller.h"
#include "ui/base/class_property.h"
#include "ui/base/models/list_selection_model.h"
#include "ui/events/event.h"
#include "ui/events/event_handler.h"
#include "ui/gfx/geometry/point.h"
#include "ui/views/view.h"
#include "ui/views/view_observer.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"

#if defined(USE_AURA)
#include "ui/aura/window.h"
#include "ui/aura/window_observer.h"
#else
#include "ui/events/event_observer.h"
#include "ui/gfx/native_ui_types.h"
#include "ui/views/event_monitor.h"
#endif

namespace zelium {

namespace {

#if defined(USE_AURA)
// Sees every press in the window of the strip, the page's included, before
// its target does.
class TabSelectionReset : public ui::EventHandler,
                          public views::ViewObserver,
                          public aura::WindowObserver {
 public:
  TabSelectionReset(views::View* tab_strip_view, TabStripModel* model)
      : tab_strip_view_(tab_strip_view), model_(model) {
    view_observation_.Observe(tab_strip_view);
    Attach();
  }
  TabSelectionReset(const TabSelectionReset&) = delete;
  TabSelectionReset& operator=(const TabSelectionReset&) = delete;
  ~TabSelectionReset() override { Detach(); }

  // ui::EventHandler:
  void OnMouseEvent(ui::MouseEvent* event) override {
    // A drag moves its tabs by their selection, so a second button pressed
    // during it keeps the selection too.
    if (event->type() != ui::EventType::kMousePressed ||
        TabDragController::IsActive() || event->IsControlDown() ||
        event->IsShiftDown() ||
        model_->selection_model().size() < 2 || IsOnTab(*event)) {
      return;
    }
    const int active = model_->active_index();
    if (active == TabStripModel::kNoTab) {
      return;
    }
    ui::ListSelectionModel selection;
    selection.AddIndexToSelection(static_cast<size_t>(active));
    selection.set_active(static_cast<size_t>(active));
    selection.set_anchor(static_cast<size_t>(active));
    model_->SetSelectionFromModel(selection);
  }

  // views::ViewObserver:
  void OnViewAddedToWidget(views::View* view) override { Attach(); }
  void OnViewRemovedFromWidget(views::View* view) override { Detach(); }
  void OnViewIsDeleting(views::View* view) override {
    Detach();
    view_observation_.Reset();
  }

  // aura::WindowObserver:
  void OnWindowDestroying(aura::Window* window) override { Detach(); }

 private:
  void Attach() {
    views::Widget* const widget = tab_strip_view_->GetWidget();
    aura::Window* const window = widget ? widget->GetNativeView() : nullptr;
    if (window == window_) {
      return;
    }
    Detach();
    if (!window) {
      return;
    }
    window_ = window;
    window_->AddPreTargetHandler(this);
    window_observation_.Observe(window_);
  }

  void Detach() {
    if (!window_) {
      return;
    }
    window_->RemovePreTargetHandler(this);
    window_observation_.Reset();
    window_ = nullptr;
  }

  // Whether `event` presses on a tab, an Essential, a tab group's header or a
  // split, which handle the selection themselves.
  bool IsOnTab(const ui::MouseEvent& event) const {
    views::Widget* const widget = tab_strip_view_->GetWidget();
    auto* const target = static_cast<aura::Window*>(event.target());
    if (!widget || !widget->GetRootView() || !target) {
      return false;
    }
    gfx::Point point = event.location();
    aura::Window::ConvertPointToTarget(target, window_, &point);
    for (const views::View* view =
             widget->GetRootView()->GetEventHandlerForPoint(point);
         view; view = view->parent()) {
      if (views::IsViewClass<TabView>(view) ||
          views::IsViewClass<TabGroupHeaderView>(view) ||
          views::IsViewClass<SplitTabView>(view)) {
        return true;
      }
    }
    return false;
  }

  const raw_ptr<views::View> tab_strip_view_;
  const raw_ptr<TabStripModel> model_;
  raw_ptr<aura::Window> window_ = nullptr;
  base::ScopedObservation<views::View, views::ViewObserver> view_observation_{
      this};
  base::ScopedObservation<aura::Window, aura::WindowObserver>
      window_observation_{this};
};
#else
// Sees every press in the window of the strip, the page's included, before
// its target does: through an event monitor, as there is no aura window to
// put a handler on.
class TabSelectionReset : public ui::EventObserver, public views::ViewObserver {
 public:
  TabSelectionReset(views::View* tab_strip_view, TabStripModel* model)
      : tab_strip_view_(tab_strip_view), model_(model) {
    view_observation_.Observe(tab_strip_view);
    Attach();
  }
  TabSelectionReset(const TabSelectionReset&) = delete;
  TabSelectionReset& operator=(const TabSelectionReset&) = delete;
  ~TabSelectionReset() override = default;

  // ui::EventObserver:
  void OnEvent(const ui::Event& event) override {
    // A drag moves its tabs by their selection, so a second button pressed
    // during it keeps the selection too. Command builds a selection as
    // Control does elsewhere, and a press with Control opens a menu.
    if (event.type() != ui::EventType::kMousePressed ||
        TabDragController::IsActive() || event.IsControlDown() ||
        event.IsCommandDown() || event.IsShiftDown() ||
        model_->selection_model().size() < 2 || IsOnTab()) {
      return;
    }
    const int active = model_->active_index();
    if (active == TabStripModel::kNoTab) {
      return;
    }
    ui::ListSelectionModel selection;
    selection.AddIndexToSelection(static_cast<size_t>(active));
    selection.set_active(static_cast<size_t>(active));
    selection.set_anchor(static_cast<size_t>(active));
    model_->SetSelectionFromModel(selection);
  }

  // views::ViewObserver:
  void OnViewAddedToWidget(views::View* view) override { Attach(); }
  void OnViewRemovedFromWidget(views::View* view) override { Detach(); }
  void OnViewIsDeleting(views::View* view) override {
    Detach();
    view_observation_.Reset();
  }

 private:
  void Attach() {
    views::Widget* const widget = tab_strip_view_->GetWidget();
    const gfx::NativeWindow window =
        widget ? widget->GetNativeWindow() : gfx::NativeWindow();
    if (window == window_) {
      return;
    }
    Detach();
    if (!window) {
      return;
    }
    window_ = window;
    monitor_ = views::EventMonitor::CreateWindowMonitor(
        this, window_, {ui::EventType::kMousePressed});
  }

  void Detach() {
    monitor_.reset();
    window_ = gfx::NativeWindow();
  }

  // Whether the press the monitor saw last is on a tab, an Essential, a tab
  // group's header or a split, which handle the selection themselves. The
  // event has its location in the window; the monitor has the pointer's.
  bool IsOnTab() const {
    views::Widget* const widget = tab_strip_view_->GetWidget();
    if (!widget || !widget->GetRootView() || !monitor_) {
      return false;
    }
    gfx::Point point = monitor_->GetLastMouseLocation();
    views::View::ConvertPointFromScreen(widget->GetRootView(), &point);
    for (const views::View* view =
             widget->GetRootView()->GetEventHandlerForPoint(point);
         view; view = view->parent()) {
      if (views::IsViewClass<TabView>(view) ||
          views::IsViewClass<TabGroupHeaderView>(view) ||
          views::IsViewClass<SplitTabView>(view)) {
        return true;
      }
    }
    return false;
  }

  const raw_ptr<views::View> tab_strip_view_;
  const raw_ptr<TabStripModel> model_;
  gfx::NativeWindow window_;
  std::unique_ptr<views::EventMonitor> monitor_;
  base::ScopedObservation<views::View, views::ViewObserver> view_observation_{
      this};
};
#endif

}  // namespace

}  // namespace zelium

DEFINE_UI_CLASS_PROPERTY_TYPE(zelium::TabSelectionReset*)

namespace zelium {

namespace {

DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(TabSelectionReset, kTabSelectionResetKey)

}  // namespace

void EnableTabSelectionReset(views::View* tab_strip_view, TabStripModel* model) {
  tab_strip_view->SetProperty(
      kTabSelectionResetKey,
      std::make_unique<TabSelectionReset>(tab_strip_view, model));
}

}  // namespace zelium
