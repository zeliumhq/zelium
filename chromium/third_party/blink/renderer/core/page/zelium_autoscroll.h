// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef THIRD_PARTY_BLINK_RENDERER_CORE_PAGE_ZELIUM_AUTOSCROLL_H_
#define THIRD_PARTY_BLINK_RENDERER_CORE_PAGE_ZELIUM_AUTOSCROLL_H_

#include "third_party/blink/renderer/core/frame/frame_overlay.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/gfx/geometry/vector2d_f.h"

namespace blink::zelium {

// Returns the fling velocity of a middle-click autoscroll whose pointer is
// `distance` DIPs away from where it started, with the speed curve of Firefox.
// A fling velocity of 1 scrolls 5000 DIPs a second, against the pointer.
gfx::Vector2dF AutoscrollVelocity(const gfx::Vector2dF& distance);

// Whether the pointer has moved far enough from the start of an autoscroll
// that releasing a button ends it instead of leaving it running.
bool AutoscrollLeftSnap(const gfx::Vector2dF& distance);

// Paints the disc Firefox leaves where an autoscroll started, with chevrons
// for the directions the page can scroll in. `center` is in the overlay
// frame's viewport, and `scale` is its device scale factor.
class AutoscrollMarker final : public FrameOverlay::Delegate {
 public:
  AutoscrollMarker(const gfx::PointF& center,
                   float scale,
                   bool vertical,
                   bool horizontal);

  void PaintFrameOverlay(const FrameOverlay&,
                         GraphicsContext&,
                         const gfx::Size& view_size) const override;

 private:
  const gfx::PointF center_;
  const float scale_;
  const bool vertical_;
  const bool horizontal_;
};

}  // namespace blink::zelium

#endif  // THIRD_PARTY_BLINK_RENDERER_CORE_PAGE_ZELIUM_AUTOSCROLL_H_
