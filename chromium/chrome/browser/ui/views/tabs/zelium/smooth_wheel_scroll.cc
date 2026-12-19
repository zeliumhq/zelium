// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/tabs/zelium/smooth_wheel_scroll.h"

#include <algorithm>
#include <cmath>
#include <memory>

#include "base/memory/raw_ptr.h"
#include "base/time/time.h"
#include "ui/base/class_property.h"
#include "ui/events/event.h"
#include "ui/events/event_handler.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/linear_animation.h"
#include "ui/gfx/animation/tween.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/views/animation/animation_delegate_views.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/view.h"

namespace zelium {
namespace {

// How long a glide takes; a wheel notch during one extends it from where the
// glide is.
constexpr base::TimeDelta kGlideDuration = base::Milliseconds(180);

// Owned by the scroll view. Glides step with the compositor's frames, at the
// display's refresh rate.
class SmoothWheelScroller : public ui::EventHandler,
                            public views::AnimationDelegateViews {
 public:
  explicit SmoothWheelScroller(views::ScrollView* scroll_view)
      : AnimationDelegateViews(scroll_view),
        scroll_view_(scroll_view),
        event_target_(scroll_view) {
    glide_.SetDuration(gfx::Animation::RichAnimationDuration(kGlideDuration));
    scroll_view_->AddPreTargetHandler(this);
  }
  SmoothWheelScroller(const SmoothWheelScroller&) = delete;
  SmoothWheelScroller& operator=(const SmoothWheelScroller&) = delete;
  ~SmoothWheelScroller() override {
    glide_.Stop();
    // The scroll view is being destroyed; only its View part is left.
    event_target_->RemovePreTargetHandler(this);
  }

  // ui::EventHandler:
  void OnMouseEvent(ui::MouseEvent* event) override {
    if (event->type() == ui::EventType::kMousePressed) {
      // Grabbing the scroll bar takes over from a glide.
      glide_.Stop();
      return;
    }
    if (event->type() != ui::EventType::kMousewheel ||
        !scroll_view_->contents() || event->IsShiftDown() ||
        !gfx::Animation::ShouldRenderRichAnimation()) {
      return;
    }
    const ui::MouseWheelEvent* const wheel = event->AsMouseWheelEvent();
    if (wheel->x_offset() != 0 || wheel->y_offset() == 0) {
      return;
    }
    // The widget turns a touchpad scroll nobody took into a wheel event; the
    // touchpad already scrolls smoothly.
    if (!last_scroll_event_time_.is_null() &&
        wheel->time_stamp() == last_scroll_event_time_) {
      return;
    }
    // With layer scrolling CurrentOffset() reads the compositor's offset,
    // which lags a frame behind ScrollToOffset(), so a running glide goes by
    // the offsets it set itself.
    const float current = glide_.is_animating()
                              ? last_offset_
                              : scroll_view_->CurrentOffset().y();
    const float from = glide_.is_animating() ? target_ : current;
    const float target = std::clamp(
        from - static_cast<float>(wheel->y_offset()), 0.f, MaxOffset());
    event->SetHandled();
    if (target == current) {
      glide_.Stop();
      return;
    }
    start_ = current;
    target_ = target;
    last_offset_ = current;
    // Start() does nothing on a running animation; restart the clock.
    glide_.Stop();
    glide_.Start();
  }

  void OnScrollEvent(ui::ScrollEvent* event) override {
    // A touchpad scrolls by itself, pixel by pixel.
    glide_.Stop();
    last_scroll_event_time_ = event->time_stamp();
  }

  void OnGestureEvent(ui::GestureEvent* event) override { glide_.Stop(); }

  // gfx::AnimationDelegate:
  void AnimationProgressed(const gfx::Animation* animation) override {
    if (!scroll_view_->contents()) {
      return;
    }
    const double value = gfx::Tween::CalculateValue(gfx::Tween::EASE_OUT,
                                                    glide_.GetCurrentValue());
    // Whole pixels keep the tab titles crisp.
    last_offset_ = std::clamp(
        std::round(static_cast<float>(start_ + (target_ - start_) * value)),
        0.f, MaxOffset());
    scroll_view_->ScrollToOffset(
        gfx::PointF(scroll_view_->CurrentOffset().x(), last_offset_));
  }

 private:
  float MaxOffset() const {
    return std::max(0, scroll_view_->contents()->height() -
                           scroll_view_->GetVisibleRect().height());
  }

  const raw_ptr<views::ScrollView> scroll_view_;
  const raw_ptr<views::View> event_target_;
  base::TimeTicks last_scroll_event_time_;
  gfx::LinearAnimation glide_{this};
  float start_ = 0;
  float target_ = 0;
  // The offset the glide last scrolled to.
  float last_offset_ = 0;
};

}  // namespace
}  // namespace zelium

DEFINE_UI_CLASS_PROPERTY_TYPE(zelium::SmoothWheelScroller*)

namespace zelium {
namespace {

DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(SmoothWheelScroller, kSmoothWheelScrollerKey)

}  // namespace

void EnableSmoothWheelScrolling(views::ScrollView* scroll_view) {
  scroll_view->SetProperty(kSmoothWheelScrollerKey,
                           std::make_unique<SmoothWheelScroller>(scroll_view));
}

}  // namespace zelium
