// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/frame/zelium/window_corners.h"

#include <algorithm>
#include <memory>

#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/multi_contents_view.h"
#include "chrome/common/pref_names.h"
#include "components/prefs/pref_change_registrar.h"
#include "components/prefs/pref_service.h"
#include "ui/base/class_property.h"
#include "ui/views/view.h"
#include "ui/views/view_observer.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_observer.h"

namespace zelium {

namespace {

// No desktop is known to round a maximized or a fullscreen window.
bool HasSquareCorners(const BrowserView& browser_view) {
  const views::Widget* const widget = browser_view.GetWidget();
  return !widget || widget->IsMaximized() || widget->IsFullscreen();
}

// The pref, whatever the window's state.
int GetRadiusOfPref(const BrowserView& browser_view) {
  const int radius = browser_view.GetProfile()->GetPrefs()->GetInteger(
      prefs::kZeliumWindowCornerRadius);
  // A negative one is from the build that had an automatic value.
  return radius < 0 ? kDefaultWindowCornerRadius
                    : std::min(radius, kMaxWindowCornerRadius);
}

class WindowCornersWatcher : public views::ViewObserver,
                             public views::WidgetObserver {
 public:
  explicit WindowCornersWatcher(BrowserView& browser_view)
      : browser_view_(&browser_view),
        radius_(GetRadiusOfPref(browser_view)),
        square_(HasSquareCorners(browser_view)) {
    pref_registrar_.Init(browser_view.GetProfile()->GetPrefs());
    pref_registrar_.Add(prefs::kZeliumWindowCornerRadius,
                        base::BindRepeating(&WindowCornersWatcher::Update,
                                            base::Unretained(this)));
    view_observation_.Observe(&browser_view);
    if (views::Widget* const widget = browser_view.GetWidget()) {
      widget_observation_.Observe(widget);
    }
  }
  WindowCornersWatcher(const WindowCornersWatcher&) = delete;
  WindowCornersWatcher& operator=(const WindowCornersWatcher&) = delete;
  ~WindowCornersWatcher() override = default;

  // views::ViewObserver:
  void OnViewBoundsChanged(views::View* observed_view) override {
    ScheduleUpdate();
  }
  void OnViewAddedToWidget(views::View* observed_view) override {
    widget_observation_.Reset();
    widget_observation_.Observe(observed_view->GetWidget());
    ScheduleUpdate();
  }
  void OnViewRemovedFromWidget(views::View* observed_view) override {
    widget_observation_.Reset();
  }
  void OnViewIsDeleting(views::View* observed_view) override {
    weak_factory_.InvalidateWeakPtrs();
    pref_registrar_.RemoveAll();
    widget_observation_.Reset();
    view_observation_.Reset();
    browser_view_ = nullptr;
  }

  // views::WidgetObserver:
  void OnWidgetShowStateChanged(views::Widget* widget) override {
    ScheduleUpdate();
  }
  void OnWidgetDestroying(views::Widget* widget) override {
    widget_observation_.Reset();
  }

 private:
  // The window's state and its bounds change in the middle of a layout, and
  // in either order: looks once both have.
  void ScheduleUpdate() {
    if (update_scheduled_) {
      return;
    }
    update_scheduled_ = true;
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&WindowCornersWatcher::Update,
                                  weak_factory_.GetWeakPtr()));
  }

  void Update() {
    update_scheduled_ = false;
    if (!browser_view_) {
      return;
    }
    const int radius = GetRadiusOfPref(*browser_view_);
    const bool square = HasSquareCorners(*browser_view_);
    if (radius == radius_ && square == square_) {
      return;
    }
    radius_ = radius;
    square_ = square;
    // The page card takes its radius when its frame is updated, the floating
    // tab strip in the layout.
    if (MultiContentsView* const contents =
            browser_view_->multi_contents_view()) {
      contents->MaybeUpdateContentsBorderAndOverlay();
    }
    browser_view_->InvalidateLayout();
  }

  raw_ptr<BrowserView> browser_view_;
  // What the cards were last rounded for: the pref, and whether the window
  // has square corners whatever it says (GetRadiusInWindowCorner()).
  int radius_;
  bool square_;
  bool update_scheduled_ = false;
  PrefChangeRegistrar pref_registrar_;
  base::ScopedObservation<views::View, views::ViewObserver> view_observation_{
      this};
  base::ScopedObservation<views::Widget, views::WidgetObserver>
      widget_observation_{this};
  base::WeakPtrFactory<WindowCornersWatcher> weak_factory_{this};
};

}  // namespace

}  // namespace zelium

DEFINE_UI_CLASS_PROPERTY_TYPE(zelium::WindowCornersWatcher*)

namespace zelium {

namespace {

DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(WindowCornersWatcher, kWindowCornersWatcherKey)

}  // namespace

int GetRadiusInWindowCorner(const BrowserView* browser_view,
                            int gap,
                            int own_radius) {
  if (!browser_view) {
    return own_radius;
  }
  const int in_corner = std::max(0, GetRadiusOfPref(*browser_view) - gap);
  return HasSquareCorners(*browser_view) ? std::min(own_radius, in_corner)
                                         : in_corner;
}

void WatchWindowCorners(BrowserView& browser_view) {
  if (!browser_view.GetProperty(kWindowCornersWatcherKey)) {
    browser_view.SetProperty(
        kWindowCornersWatcherKey,
        std::make_unique<WindowCornersWatcher>(browser_view));
  }
}

}  // namespace zelium
