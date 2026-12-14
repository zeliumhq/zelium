// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/frame/zelium/toolbar_customization.h"

#include <memory>

#include "base/callback_list.h"
#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/scoped_observation.h"
#include "chrome/browser/ui/side_panel/side_panel_entry_id.h"
#include "chrome/browser/ui/side_panel/side_panel_ui.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_toolbar.h"
#include "chrome/browser/ui/views/frame/zelium/zen_mode_reveal.h"
#include "chrome/browser/ui/views/side_panel/side_panel.h"
#include "ui/base/class_property.h"
#include "ui/views/view.h"
#include "ui/views/view_observer.h"
#include "ui/views/widget/widget.h"

namespace zelium {

namespace {

// Owned by the BrowserView, as a property.
class ToolbarCustomizationWatcher : public views::ViewObserver {
 public:
  explicit ToolbarCustomizationWatcher(BrowserView& browser_view)
      : browser_view_(&browser_view) {
    if (browser_view.side_panel()) {
      side_panel_observation_.Observe(browser_view.side_panel());
    }
  }
  ToolbarCustomizationWatcher(const ToolbarCustomizationWatcher&) = delete;
  ToolbarCustomizationWatcher& operator=(const ToolbarCustomizationWatcher&) =
      delete;
  ~ToolbarCustomizationWatcher() override = default;

  // views::ViewObserver:
  void OnViewVisibilityChanged(views::View* observed_view,
                               views::View* starting_view,
                               bool visible) override {
    Update();
  }

  // The panel's bounds change as it opens and closes, and what it shows may
  // only be known some way into that.
  void OnViewBoundsChanged(views::View* observed_view) override { Update(); }

  void OnViewIsDeleting(views::View* observed_view) override {
    shown_subscription_ = {};
    side_panel_observation_.Reset();
  }

 private:
  void Update() {
    const views::Widget* const widget = browser_view_->GetWidget();
    if (!widget || widget->IsClosed()) {
      return;
    }
    // The side panel's controller comes after the BrowserView, and tells of
    // a panel that changes what it shows without a change of the view.
    if (!shown_subscription_) {
      if (SidePanelUI* const side_panel_ui =
              SidePanelUI::From(browser_view_->browser())) {
        // Unretained: the subscription is this object's.
        shown_subscription_ =
            side_panel_ui->RegisterSidePanelShown(base::BindRepeating(
                &ToolbarCustomizationWatcher::Update, base::Unretained(this)));
      }
    }
    RefreshZenModeReveal(*browser_view_);
  }

  const raw_ptr<BrowserView> browser_view_;
  base::CallbackListSubscription shown_subscription_;
  base::ScopedObservation<views::View, views::ViewObserver>
      side_panel_observation_{this};
};

}  // namespace

}  // namespace zelium

DEFINE_UI_CLASS_PROPERTY_TYPE(zelium::ToolbarCustomizationWatcher*)

namespace zelium {

namespace {

DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(ToolbarCustomizationWatcher,
                                   kToolbarCustomizationWatcherKey)

}  // namespace

bool IsCustomizingToolbar(const BrowserView& browser_view) {
  // A button is dragged in the strip, with no side panel open for it.
  if (IsToolbarItemDragged(browser_view)) {
    return true;
  }
  const SidePanelUI* const side_panel_ui =
      SidePanelUI::From(browser_view.browser());
  return side_panel_ui && side_panel_ui->GetCurrentEntryId() ==
                              SidePanelEntryId::kCustomizeChrome;
}

void WatchToolbarCustomization(BrowserView& browser_view) {
  if (!browser_view.GetProperty(kToolbarCustomizationWatcherKey)) {
    browser_view.SetProperty(
        kToolbarCustomizationWatcherKey,
        std::make_unique<ToolbarCustomizationWatcher>(browser_view));
  }
}

}  // namespace zelium
