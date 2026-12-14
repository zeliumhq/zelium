// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/frame/zelium/address_icons.h"

#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "base/functional/bind.h"
#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/zelium/powerbar.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_toolbar.h"
#include "chrome/browser/ui/views/location_bar/location_bar_view.h"
#include "chrome/browser/ui/views/omnibox/omnibox_view_views.h"
#include "chrome/browser/ui/zelium_menu_labels.h"
#include "chrome/grit/zelium_strings.h"
#include "ui/base/class_property.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/compositor/layer.h"
#include "ui/compositor/scoped_layer_animation_settings.h"
#include "ui/events/event.h"
#include "ui/events/event_handler.h"
#include "ui/events/types/event_type.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/tween.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/controls/label.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_delegate.h"

namespace zelium {

class StripPointerWatcher;

}  // namespace zelium

DEFINE_UI_CLASS_PROPERTY_TYPE(zelium::StripPointerWatcher*)

namespace zelium {

namespace {

constexpr base::TimeDelta kShowTime = base::Milliseconds(120);
constexpr base::TimeDelta kHideTime = base::Milliseconds(180);

// How long after the field was laid out to look for a bubble at one of its
// icons: an icon that comes for its bubble is laid out before the bubble is
// there. Also how often to look whether that bubble is still open.
constexpr base::TimeDelta kBubbleCheckTime = base::Milliseconds(150);

// Set on a view that SetAddressIconShown() gave a layer.
DEFINE_UI_CLASS_PROPERTY_KEY(bool, kAddressIconLayerKey, false)
// Set on a view whose opacity SetAddressIconShown() has in hand.
DEFINE_UI_CLASS_PROPERTY_KEY(bool, kAddressIconFadedKey, false)
// Set on a label that lost its subpixel rendering to such a layer.
DEFINE_UI_CLASS_PROPERTY_KEY(bool, kAddressIconLabelKey, false)

// Whether a bubble that is open is anchored to `location_bar` or to
// something in it.
bool HasOpenBubble(const views::View& location_bar) {
  const views::Widget* const widget = location_bar.GetWidget();
  if (!widget || !widget->GetNativeView()) {
    return false;
  }
  for (views::Widget* const owned :
       views::Widget::GetAllOwnedWidgets(widget->GetNativeView())) {
    if (!owned || owned->IsClosed() || !owned->IsVisible() ||
        !owned->widget_delegate()) {
      continue;
    }
    const views::BubbleDialogDelegate* const bubble =
        owned->widget_delegate()->AsBubbleDialogDelegate();
    const views::View* const anchor = bubble ? bubble->GetAnchorView() : nullptr;
    if (anchor && location_bar.Contains(anchor)) {
      return true;
    }
  }
  return false;
}

// A layer that is not opaque cannot take text with subpixel rendering: the
// label of a chip in `view` would look fringed on it (and stops a build with
// DCHECKs). `on` gives the labels back what this took.
void SetSubpixelRendering(views::View& view, bool on) {
  if (views::Label* const label = views::AsViewClass<views::Label>(&view)) {
    if (on && label->GetProperty(kAddressIconLabelKey)) {
      label->ClearProperty(kAddressIconLabelKey);
      label->SetSubpixelRenderingEnabled(true);
    } else if (!on && label->GetSubpixelRenderingEnabled()) {
      label->SetProperty(kAddressIconLabelKey, true);
      label->SetSubpixelRenderingEnabled(false);
    }
  }
  for (views::View* const child : view.children()) {
    SetSubpixelRendering(*child, on);
  }
}

}  // namespace

// Knows whether the pointer is over the strip, and with that whether the
// address field in it shows its icons. Also takes the focus out of the
// address field for a click in the strip off it (LeaveFieldFor()). Owned by
// the strip.
class StripPointerWatcher : public ui::EventHandler {
 public:
  StripPointerWatcher(views::View& region, BrowserView& browser_view)
      : browser_view_(browser_view) {
    region.AddPreTargetHandler(this);
  }
  StripPointerWatcher(const StripPointerWatcher&) = delete;
  StripPointerWatcher& operator=(const StripPointerWatcher&) = delete;
  // ui::EventHandler leaves the strip by itself.
  ~StripPointerWatcher() override = default;

  bool shown() const { return shown_; }

  // Looks at everything again, and lays the field out if its icons are to
  // come or go.
  void Update() {
    views::View* const location_bar = browser_view_->GetLocationBarView();
    // A field that isn't in the strip is none of this.
    if (!location_bar || !HasAddressIconsAtEnd(*location_bar)) {
      return;
    }
    const bool bubble = HasOpenBubble(*location_bar);
    const views::FocusManager* const focus_manager =
        location_bar->GetFocusManager();
    const views::View* const focused =
        focus_manager ? focus_manager->GetFocusedView() : nullptr;
    const bool has_focus = focused && location_bar->Contains(focused);
    const bool shown = hovered_ || bubble || has_focus;
    // Nothing says that a bubble closed, or that the focus left one of the
    // icons.
    if (bubble || has_focus) {
      CheckLater();
    }
    if (shown == shown_) {
      return;
    }
    shown_ = shown;
    location_bar->InvalidateLayout();
  }

  // The field was laid out: something in it changed.
  void OnLaidOut() { CheckLater(); }

  void RefreshPlaceholder() {
    if (LocationBarView* const location_bar =
            browser_view_->GetLocationBarView()) {
      if (OmniboxViewViews* const omnibox = location_bar->omnibox_view()) {
        omnibox->InstallPlaceholderText();
      }
    }
  }

  // Not now: the toolbar is in the middle of its move.
  void RefreshFieldLater() {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&StripPointerWatcher::RefreshField,
                                  weak_factory_.GetWeakPtr()));
  }

  // ui::EventHandler:
  void OnMouseEvent(ui::MouseEvent* event) override {
    if (event->type() == ui::EventType::kMousePressed) {
      LeaveFieldFor(*event);
    }
    switch (event->type()) {
      case ui::EventType::kMouseEntered:
      case ui::EventType::kMouseMoved:
      case ui::EventType::kMouseDragged:
      case ui::EventType::kMousePressed:
        SetHovered(true);
        break;
      case ui::EventType::kMouseExited:
        // The pointer leaves one of the strip's views for another with this
        // event too; that other gets its own right after it.
        base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
            FROM_HERE, base::BindOnce(&StripPointerWatcher::OnLeft,
                                      weak_factory_.GetWeakPtr(), ++leaves_));
        break;
      default:
        break;
    }
  }

  // The focus may have come to one of the icons with this key (Tab, F6):
  // the key's release goes to the view that has the focus now.
  void OnKeyEvent(ui::KeyEvent* event) override { Update(); }

 private:
  void SetHovered(bool hovered) {
    // What OnMouseEvent() posted is out of date.
    ++leaves_;
    if (hovered_ == hovered) {
      return;
    }
    hovered_ = hovered;
    Update();
  }

  void OnLeft(int leave) {
    if (leave == leaves_) {
      SetHovered(false);
    }
  }

  // A click of the left button in the strip off the address field, the
  // field's own icons included, takes the focus out of the field, as a click
  // on the page does: the page gets it, as when the powerbar closes
  // (Powerbar::Hide()) or Escape leaves the field (OmniboxEditModel::
  // OnEscapeKeyPressed()). The user found the field still focused, its text
  // selected, after a click on the strip's empty room (2026-12-13). Whatever
  // the press is on: the room that moves the window, where the press comes
  // here too, as the desktop starts the move only once the pointer moves
  // (views::WindowEventFilterLinux), the gaps between the tabs and below
  // them, and a tab or a button as well. What takes the focus itself, as a
  // text field does, takes it after this, and the press goes on as it would.
  // The field in the strip and the one in the toolbar on top alike; not the
  // one in the powerbar, which closes for a press outside its card by
  // itself. The views a press goes through on its way up each come here;
  // only the first finds the focus in the field.
  void LeaveFieldFor(const ui::MouseEvent& event) {
    if (!event.IsOnlyLeftMouseButton()) {
      return;
    }
    LocationBarView* const location_bar = browser_view_->GetLocationBarView();
    if (!location_bar || IsInPowerbar(*location_bar)) {
      return;
    }
    const views::FocusManager* const focus_manager =
        location_bar->GetFocusManager();
    const views::View* const focused =
        focus_manager ? focus_manager->GetFocusedView() : nullptr;
    const auto* const target = static_cast<views::View*>(event.target());
    if (!focused || !location_bar->Contains(focused) || !target ||
        location_bar->Contains(target)) {
      return;
    }
    if (views::View* const page = browser_view_->GetContentsView()) {
      page->RequestFocus();
    }
  }

  void RefreshField() {
    if (LocationBarView* const location_bar =
            browser_view_->GetLocationBarView()) {
      location_bar->Update(nullptr);
      if (OmniboxViewViews* const omnibox = location_bar->omnibox_view()) {
        omnibox->InstallPlaceholderText();
      }
    }
    Update();
  }

  void CheckLater() {
    if (!check_timer_.IsRunning()) {
      check_timer_.Start(FROM_HERE, kBubbleCheckTime, this,
                         &StripPointerWatcher::Update);
    }
  }

  const raw_ref<BrowserView> browser_view_;
  bool hovered_ = false;
  bool shown_ = false;
  // Counts what may have ended a leave that is waiting in OnLeft().
  int leaves_ = 0;
  base::OneShotTimer check_timer_;
  base::WeakPtrFactory<StripPointerWatcher> weak_factory_{this};
};

namespace {

DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(StripPointerWatcher, kStripPointerWatcherKey)

// The watcher of the strip `location_bar` is in, if it is in one.
StripPointerWatcher* GetWatcher(const views::View& location_bar) {
  const views::View* const toolbar = location_bar.parent();
  if (!IsToolbarInSidebar(toolbar) || !toolbar->parent()) {
    return nullptr;
  }
  return toolbar->parent()->GetProperty(kStripPointerWatcherKey);
}

}  // namespace

AddressIcons GetAddressIcons(const views::View& location_bar) {
  if (!HasAddressIconsAtEnd(location_bar)) {
    return AddressIcons::kAsInChromium;
  }
  const StripPointerWatcher* const watcher = GetWatcher(location_bar);
  return !watcher || watcher->shown() ? AddressIcons::kShown
                                      : AddressIcons::kHidden;
}

bool HasAddressIconsAtEnd(const views::View& location_bar) {
  return IsToolbarInSidebar(location_bar.parent());
}

void SetAddressIconShown(views::View& icon, bool shown, bool animate) {
  if (!icon.layer()) {
    icon.SetPaintToLayer();
    icon.layer()->SetFillsBoundsOpaquely(false);
    icon.SetProperty(kAddressIconLayerKey, true);
    // No fade for what was never in sight.
    icon.layer()->SetOpacity(shown ? 1.0f : 0.0f);
  }
  icon.SetProperty(kAddressIconFadedKey, true);
  // Every time: a chip gets its label when it is first shown.
  if (!icon.layer()->fills_bounds_opaquely()) {
    SetSubpixelRendering(icon, false);
  }
  icon.SetCanProcessEventsWithinSubtree(shown);
  const float opacity = shown ? 1.0f : 0.0f;
  if (!animate) {
    icon.layer()->GetAnimator()->StopAnimating();
    icon.layer()->SetOpacity(opacity);
    return;
  }
  if (icon.layer()->GetTargetOpacity() == opacity) {
    return;
  }
  ui::ScopedLayerAnimationSettings settings(icon.layer()->GetAnimator());
  settings.SetPreemptionStrategy(
      ui::LayerAnimator::IMMEDIATELY_ANIMATE_TO_NEW_TARGET);
  settings.SetTweenType(gfx::Tween::EASE_OUT);
  settings.SetTransitionDuration(
      gfx::Animation::ShouldRenderRichAnimation()
          ? (shown ? kShowTime : kHideTime)
          : base::TimeDelta());
  icon.layer()->SetOpacity(opacity);
}

void ResetAddressIcon(views::View& icon) {
  if (!icon.GetProperty(kAddressIconFadedKey)) {
    return;
  }
  icon.ClearProperty(kAddressIconFadedKey);
  icon.SetCanProcessEventsWithinSubtree(true);
  if (icon.layer()) {
    icon.layer()->GetAnimator()->StopAnimating();
    icon.layer()->SetOpacity(1.0f);
  }
  SetSubpixelRendering(icon, true);
  if (icon.GetProperty(kAddressIconLayerKey)) {
    icon.ClearProperty(kAddressIconLayerKey);
    icon.DestroyLayer();
  }
}

void UpdateAddressIcons(views::View& location_bar) {
  if (StripPointerWatcher* const watcher = GetWatcher(location_bar)) {
    watcher->Update();
  }
}

void OnAddressLaidOut(views::View& location_bar) {
  if (StripPointerWatcher* const watcher = GetWatcher(location_bar)) {
    watcher->OnLaidOut();
  }
}

void OnAddressMoved(views::View& region) {
  if (StripPointerWatcher* const watcher =
          region.GetProperty(kStripPointerWatcherKey)) {
    watcher->RefreshPlaceholder();
    watcher->RefreshFieldLater();
  }
}

void WatchStripForAddressIcons(views::View& region, BrowserView& browser_view) {
  if (!region.GetProperty(kStripPointerWatcherKey)) {
    region.SetProperty(
        kStripPointerWatcherKey,
        std::make_unique<StripPointerWatcher>(region, browser_view));
  }
}

void FormatOmniboxPlaceholder(
    const views::View& location_bar,
    std::u16string_view search_engine,
    std::u16string& placeholder_text,
    std::optional<std::u16string>& a11y_placeholder_text) {
  if (!UsesShortMenuLabels()) {
    return;
  }
  const std::u16string with_engine =
      search_engine.empty()
          ? l10n_util::GetStringUTF16(IDS_ZELIUM_OMNIBOX_PLACEHOLDER_SHORT)
          : l10n_util::GetStringFUTF16(
                IDS_ZELIUM_OMNIBOX_PLACEHOLDER_WITH_ENGINE,
                std::u16string(search_engine));
  if (HasAddressIconsAtEnd(location_bar)) {
    placeholder_text =
        l10n_util::GetStringUTF16(IDS_ZELIUM_OMNIBOX_PLACEHOLDER_SHORT);
    a11y_placeholder_text = with_engine;
  } else {
    placeholder_text = with_engine;
    a11y_placeholder_text = std::nullopt;
  }
}

}  // namespace zelium
