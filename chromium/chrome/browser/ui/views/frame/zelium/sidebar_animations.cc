// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/frame/zelium/sidebar_animations.h"

#include "ui/base/interaction/safe_castable.h"
#include "ui/gfx/animation/tween.h"

namespace zelium {

DEFINE_SAFE_CAST_TARGET(ZeliumSidebarAnimations)

DEFINE_CLASS_BROWSER_ANIMATION_GROUP(ZeliumSidebarAnimations, kSidebarDock);

DEFINE_CLASS_BROWSER_ANIMATION_MOTION(ZeliumSidebarAnimations, kHide);
DEFINE_CLASS_BROWSER_ANIMATION_MOTION(ZeliumSidebarAnimations, kShow);

DEFINE_CLASS_BROWSER_ANIMATION_SEQUENCE(ZeliumSidebarAnimations, kStripReveal);
DEFINE_CLASS_BROWSER_ANIMATION_SEQUENCE(ZeliumSidebarAnimations, kPageRoom);

ZeliumSidebarAnimations::ZeliumSidebarAnimations() {
  // Docked is the state between slides: both sequences keep their value from
  // one slide to the next, for the next to start from where this one is, and
  // a group that was cleared reads as docked.
  SetSequenceParams(kSidebarDock, Default(kStripReveal, 1.0, true),
                    Default(kPageRoom, 1.0, true));
}

ZeliumSidebarAnimations::~ZeliumSidebarAnimations() = default;

ZeliumSidebarAnimations::GroupInfos
ZeliumSidebarAnimations::GenerateAnimations() const {
  // The side panel's curve on the platforms zelium has
  // (browser_animations::PanelAnimationType::kContinuousFrameResize), so that
  // the sidebar and a side panel slide alike.
  constexpr gfx::Tween::Type kTween = gfx::Tween::Type::ACCEL_45_DECEL_88;
  return Groups(Group(
      kSidebarDock,
      Motion(kHide, TotalDurationMs(kSlideDurationMs), kTween,
             Animate(kStripReveal, Transition::kStartAtOldValue,
                     FromValue(1.0), ToValue(0.0)),
             Animate(kPageRoom, Transition::kStartAtOldValue, FromValue(1.0),
                     ToValue(0.0))),
      Motion(kShow, TotalDurationMs(kSlideDurationMs), kTween,
             Animate(kStripReveal, Transition::kStartAtOldValue,
                     FromValue(0.0), ToValue(1.0)),
             Animate(kPageRoom, Transition::kStartAtOldValue, FromValue(0.0),
                     ToValue(1.0)))));
}

}  // namespace zelium
