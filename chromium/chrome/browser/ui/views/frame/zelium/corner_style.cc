// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/frame/zelium/corner_style.h"

#include <memory>
#include <optional>

#include "base/functional/bind.h"
#include "base/memory/raw_ref.h"
#include "base/scoped_observation.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/tabs/zelium/corner_style_prefs.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "components/prefs/pref_change_registrar.h"
#include "components/prefs/pref_service.h"
#include "ui/base/class_property.h"
#include "ui/views/controls/native/native_view_host.h"
#include "ui/views/view.h"
#include "ui/views/view_observer.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"
#include "ui/views/zelium_squircle.h"
#include "ui/views/zelium_squircle_mask.h"

namespace zelium {

class CornerStyleWatcher;

}  // namespace zelium

DEFINE_UI_CLASS_PROPERTY_TYPE(zelium::CornerStyleWatcher*)

namespace zelium {

namespace {

bool ReadUsesSquircles(const PrefService& prefs) {
  return prefs.GetInteger(kCornerStylePref) !=
         static_cast<int>(CornerStyle::kRound);
}

// Has the native views in `view`, the pages above all, take their corners
// again: a squircle corner through a mask, a circular one as their layer's
// own (views::ApplySquircleMask(), NativeViewHostAura::ApplyRoundedCorners()).
// A view whose own layer has a mask, the page's background, repaints it.
void RefreshNativeViewCorners(views::View& view) {
  views::RefreshSquircleMask(view);
  if (auto* const host = views::AsViewClass<views::NativeViewHost>(&view);
      host && host->native_view()) {
    host->SetNativeViewCornerRadii(host->GetNativeViewCornerRadii());
  }
  for (views::View* const child : view.children()) {
    RefreshNativeViewCorners(*child);
  }
}

}  // namespace

// Owned by the browser view, so it goes before the profile does.
class CornerStyleWatcher : public views::ViewObserver {
 public:
  explicit CornerStyleWatcher(BrowserView& browser_view)
      : browser_view_(browser_view) {
    pref_registrar_.Init(browser_view.GetProfile()->GetPrefs());
    pref_registrar_.Add(kCornerStylePref,
                        base::BindRepeating(&CornerStyleWatcher::Update,
                                            base::Unretained(this)));
    view_observation_.Observe(&browser_view);
    Update();
  }
  CornerStyleWatcher(const CornerStyleWatcher&) = delete;
  CornerStyleWatcher& operator=(const CornerStyleWatcher&) = delete;
  ~CornerStyleWatcher() override = default;

  // views::ViewObserver:
  void OnViewIsDeleting(views::View* observed_view) override {
    pref_registrar_.RemoveAll();
    view_observation_.Reset();
  }

 private:
  void Update() {
    const bool squircles = ReadUsesSquircles(*pref_registrar_.prefs());
    views::SquircleRect::SetUsesSquircles(squircles);
    // Every window of the profile is told, and the first one has already set
    // the style in force: what counts is what this window painted with.
    if (painted_squircles_ == squircles) {
      return;
    }
    const bool first = !painted_squircles_.has_value();
    painted_squircles_ = squircles;
    // Before the window is shown nothing was painted.
    if (first) {
      return;
    }
    if (views::Widget* const widget = browser_view_->GetWidget()) {
      // Everything zelium paints works its corners out as it paints. A theme
      // change also has every TabView take its clip path again, and the
      // WebUI pages of the window's tabs load colors.css again, which carries
      // the style (zelium_corner_style_css.h).
      widget->ThemeChanged();
    }
    RefreshNativeViewCorners(*browser_view_);
    browser_view_->SchedulePaint();
  }

  const raw_ref<BrowserView> browser_view_;
  PrefChangeRegistrar pref_registrar_;
  std::optional<bool> painted_squircles_;
  base::ScopedObservation<views::View, views::ViewObserver> view_observation_{
      this};
};

namespace {

DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(CornerStyleWatcher, kCornerStyleWatcherKey)

}  // namespace

void WatchCornerStyle(BrowserView& browser_view) {
  if (!browser_view.GetProperty(kCornerStyleWatcherKey)) {
    browser_view.SetProperty(
        kCornerStyleWatcherKey,
        std::make_unique<CornerStyleWatcher>(browser_view));
  }
}

}  // namespace zelium
