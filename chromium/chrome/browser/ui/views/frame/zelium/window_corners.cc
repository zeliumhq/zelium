// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/frame/zelium/window_corners.h"

#include <algorithm>
#include <memory>

#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/scoped_observation.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/views/frame/browser_native_widget.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/browser_widget.h"
#include "chrome/browser/ui/views/frame/multi_contents_view.h"
#include "chrome/common/pref_names.h"
#include "components/prefs/pref_change_registrar.h"
#include "components/prefs/pref_service.h"
#include "ui/base/class_property.h"
#include "ui/views/view.h"
#include "ui/views/view_observer.h"
#include "ui/views/views_delegate.h"

namespace zelium {

namespace {

int GetRadiusOfPref(const BrowserView& browser_view) {
  const int radius = browser_view.GetProfile()->GetPrefs()->GetInteger(
      prefs::kZeliumWindowCornerRadius);
  // A negative one is from the build that had an automatic value.
  return radius < 0 ? kDefaultWindowCornerRadius
                    : std::min(radius, kMaxWindowCornerRadius);
}

class WindowCornersWatcher : public views::ViewObserver {
 public:
  explicit WindowCornersWatcher(BrowserView& browser_view)
      : browser_view_(&browser_view) {
    pref_registrar_.Init(browser_view.GetProfile()->GetPrefs());
    pref_registrar_.Add(prefs::kZeliumWindowCornerRadius,
                        base::BindRepeating(&WindowCornersWatcher::Update,
                                            base::Unretained(this)));
    view_observation_.Observe(&browser_view);
  }
  WindowCornersWatcher(const WindowCornersWatcher&) = delete;
  WindowCornersWatcher& operator=(const WindowCornersWatcher&) = delete;
  ~WindowCornersWatcher() override = default;

  // views::ViewObserver:
  void OnViewIsDeleting(views::View* observed_view) override {
    pref_registrar_.RemoveAll();
    view_observation_.Reset();
    browser_view_ = nullptr;
  }

 private:
  void Update() {
    if (!browser_view_) {
      return;
    }
    // The page card takes its radius when its frame is updated, the floating
    // tab strip in the layout.
    if (MultiContentsView* const contents =
            browser_view_->multi_contents_view()) {
      contents->MaybeUpdateContentsBorderAndOverlay();
    }
    browser_view_->InvalidateLayout();
  }

  raw_ptr<BrowserView> browser_view_;
  PrefChangeRegistrar pref_registrar_;
  base::ScopedObservation<views::View, views::ViewObserver> view_observation_{
      this};
};

}  // namespace

}  // namespace zelium

DEFINE_UI_CLASS_PROPERTY_TYPE(zelium::WindowCornersWatcher*)

namespace zelium {

namespace {

DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(WindowCornersWatcher, kWindowCornersWatcherKey)

}  // namespace

int GetRadiusInWindowCorner(const BrowserView* browser_view, int gap) {
  const int radius = browser_view ? GetRadiusOfPref(*browser_view)
                                  : kDefaultWindowCornerRadius;
  if (radius <= 0) {
    return 0;
  }
  if (gap <= 0) {
    return radius;
  }
  // Exact Euclidean concentricity (radius - gap) once the window is round
  // enough to leave at least `gap` inside (radius >= 2 * gap); below that,
  // scale proportionally down to 0 so a small rounded window (e.g. 8 px on
  // Win11) does not collapse cards into sharp 0 px rectangles.
  const int knee = 2 * gap;
  if (radius >= knee) {
    return radius - gap;
  }
  return (radius * gap + knee / 2) / knee;
}

int GetWindowCornerRadius(const BrowserView* browser_view) {
  const BrowserWidget* const widget =
      browser_view ? browser_view->browser_widget() : nullptr;
  if (!widget || !widget->browser_native_widget() ||
      !widget->browser_native_widget()->UseCustomFrame() ||
      widget->IsMaximized() || widget->IsFullscreen() ||
      views::ViewsDelegate::GetInstance()->WindowManagerProvidesTitleBar(
          /*maximized=*/false)) {
    return 0;
  }
  return std::max(0, GetRadiusOfPref(*browser_view));
}

void WatchWindowCorners(BrowserView& browser_view) {
  if (!browser_view.GetProperty(kWindowCornersWatcherKey)) {
    browser_view.SetProperty(
        kWindowCornersWatcherKey,
        std::make_unique<WindowCornersWatcher>(browser_view));
  }
}

}  // namespace zelium
