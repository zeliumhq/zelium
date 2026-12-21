// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/tabs/zelium/tab_press.h"

#include <memory>

#include "base/functional/bind.h"
#include "base/location.h"
#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "chrome/browser/ui/views/tabs/common/tab_strip_utils.h"
#include "chrome/browser/ui/views/tabs/workspaces/workspace_strip.h"
#include "chrome/browser/ui/views/tabs/zelium/hooks/tab_view_hooks.h"
#include "ui/base/class_property.h"
#include "ui/compositor/layer.h"
#include "ui/compositor/layer_animation_element.h"
#include "ui/compositor/layer_animator.h"
#include "ui/events/event.h"
#include "ui/events/event_constants.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/tween.h"
#include "ui/gfx/geometry/transform.h"
#include "ui/views/animation/animation_builder.h"
#include "ui/views/view.h"
#include "ui/views/view_observer.h"

namespace zelium {
namespace {

// How wide a pressed row is, of its own width. Measured in Zen: a row of 486
// px is 476 px wide while pressed, and as high as before.
constexpr double kPressedScale = 0.98;

// How long the row takes to narrow and to widen again. A click shorter than
// this turns the row back from where it got to.
constexpr base::TimeDelta kPressDuration = base::Milliseconds(180);

// How long a pressed row stays "animating" for the compositor once it is
// narrow, see TabPress.
constexpr base::TimeDelta kHoldDuration = base::Minutes(1);

// The row's own layer is narrowed by the compositor (views::AnimationBuilder),
// not frame by frame from the UI thread. A layer whose transform the UI
// thread changes is painted anew at every scale it gets, and text painted at
// 0.99 of its width puts each glyph on a whole pixel of its own: the letters
// twitched as the row narrowed. A layer the compositor animates keeps what
// was painted for it and is drawn narrower, between pixels. So that it isn't
// painted anew at the narrow size either, the held row keeps an animation
// that changes nothing.
class TabPress : public views::ViewObserver {
 public:
  explicit TabPress(views::View& tab) : tab_(tab) {
    observation_.Observe(&tab);
  }
  TabPress(const TabPress&) = delete;
  TabPress& operator=(const TabPress&) = delete;
  ~TabPress() override = default;

  void Start() {
    pressed_ = true;
    // The tab strip's own layer for a row: not opaque, and shared with
    // whatever else animates the row.
    if (!narrowed_) {
      narrowed_ = true;
      AcquireViewLayer(&*tab_);
    }
    weak_factory_.InvalidateWeakPtrs();
    const gfx::Transform narrow = GetNarrowTransform();
    views::AnimationBuilder()
        .SetPreemptionStrategy(
            ui::LayerAnimator::IMMEDIATELY_ANIMATE_TO_NEW_TARGET)
        .Once()
        .SetDuration(kPressDuration)
        .SetTransform(&*tab_, narrow, gfx::Tween::EASE_OUT)
        .Then()
        .SetDuration(kHoldDuration)
        .SetTransform(&*tab_, narrow, gfx::Tween::LINEAR);
  }

  void End() {
    pressed_ = false;
    if (!narrowed_) {
      return;
    }
    weak_factory_.InvalidateWeakPtrs();
    views::AnimationBuilder()
        .SetPreemptionStrategy(
            ui::LayerAnimator::IMMEDIATELY_ANIMATE_TO_NEW_TARGET)
        .OnEnded(base::BindOnce(&TabPress::ClearSoon,
                                weak_factory_.GetWeakPtr()))
        .OnAborted(base::BindOnce(&TabPress::ClearSoon,
                                  weak_factory_.GetWeakPtr()))
        .Once()
        .SetDuration(kPressDuration)
        .SetTransform(&*tab_, gfx::Transform(), gfx::Tween::EASE_OUT);
  }

  // The row is its full width at once. Leaves a transform that isn't this
  // one's alone: a drag's.
  void Cancel() {
    pressed_ = false;
    Clear();
  }

  // views::ViewObserver:
  // The transform is about the row's middle, which moves with its width:
  // the strip may expand under the pointer while the button is held.
  void OnViewBoundsChanged(views::View* observed_view) override {
    if (pressed_ && narrowed_) {
      Start();
    }
  }
  // No release reaches a row that moves to another widget.
  void OnViewRemovedFromWidget(views::View* observed_view) override {
    Cancel();
  }
  void OnViewIsDeleting(views::View* observed_view) override {
    weak_factory_.InvalidateWeakPtrs();
    observation_.Reset();
  }

 private:
  gfx::Transform GetNarrowTransform() const {
    gfx::Transform transform;
    transform.Translate(tab_->width() * (1.0 - kPressedScale) / 2, 0);
    transform.Scale(kPressedScale, 1.0);
    return transform;
  }

  // The release ended, or something else took the layer's transform over.
  // The layer's animator is the caller and the layer may go with the hold on
  // it, so not from here.
  void ClearSoon() {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(&TabPress::Clear, weak_factory_.GetWeakPtr()));
  }

  void Clear() {
    if (!narrowed_) {
      return;
    }
    narrowed_ = false;
    weak_factory_.InvalidateWeakPtrs();
    // The transform's animation alone: the layer is shared with the strip's
    // other animations.
    if (tab_->layer()) {
      tab_->layer()->GetAnimator()->StopAnimatingProperty(
          ui::LayerAnimationElement::TRANSFORM);
    }
    tab_->SetTransform(gfx::Transform());
    ReleaseViewLayer(&*tab_);
  }

  const raw_ref<views::View> tab_;
  // The button is down on the row.
  bool pressed_ = false;
  // Whether the row has this one's transform and a hold on the row's layer.
  bool narrowed_ = false;
  base::ScopedObservation<views::View, views::ViewObserver> observation_{this};
  base::WeakPtrFactory<TabPress> weak_factory_{this};
};

}  // namespace
}  // namespace zelium

DEFINE_UI_CLASS_PROPERTY_TYPE(zelium::TabPress*)

namespace zelium {
namespace {

DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(TabPress, kTabPressKey)

}  // namespace

void StartTabPress(views::View& tab, const ui::MouseEvent& event) {
  if (!event.IsOnlyLeftMouseButton() || (event.flags() & ui::EF_FROM_TOUCH)) {
    return;
  }
  // No motion for those who asked for none.
  if (!gfx::Animation::ShouldRenderRichAnimation()) {
    return;
  }
  // The slide between workspaces moves the row by its transform, which the
  // press would take over.
  if (IsWorkspaceRowSliding(&tab)) {
    return;
  }
  if (!tab.GetProperty(kTabPressKey)) {
    tab.SetProperty(kTabPressKey, std::make_unique<TabPress>(tab));
  }
  tab.GetProperty(kTabPressKey)->Start();
}

void EndTabPress(views::View& tab) {
  if (TabPress* const press = tab.GetProperty(kTabPressKey)) {
    press->End();
  }
}

void CancelTabPress(views::View& tab) {
  if (TabPress* const press = tab.GetProperty(kTabPressKey)) {
    press->Cancel();
  }
}

}  // namespace zelium
