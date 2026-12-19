// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "third_party/blink/renderer/core/page/zelium_autoscroll.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <memory>

#include "cc/paint/paint_canvas.h"
#include "cc/paint/paint_filter.h"
#include "cc/paint/paint_flags.h"
#include "cc/paint/paint_recorder.h"
#include "third_party/blink/renderer/core/frame/local_frame.h"
#include "third_party/blink/renderer/core/frame/local_frame_view.h"
#include "third_party/blink/renderer/core/frame/visual_viewport.h"
#include "third_party/blink/renderer/core/page/autoscroll_controller.h"
#include "third_party/blink/renderer/core/page/chrome_client.h"
#include "third_party/blink/renderer/core/page/page.h"
#include "third_party/blink/renderer/platform/graphics/graphics_context.h"
#include "third_party/blink/renderer/platform/graphics/paint/drawing_recorder.h"
#include "third_party/blink/renderer/platform/heap/garbage_collected.h"
#include "third_party/blink/renderer/platform/heap/member.h"
#include "third_party/blink/renderer/platform/supplementable.h"
#include "third_party/skia/include/core/SkPathBuilder.h"
#include "third_party/skia/include/core/SkRRect.h"
#include "ui/gfx/geometry/rect_conversions.h"
#include "ui/gfx/geometry/rect_f.h"

namespace blink::zelium {

namespace {

// Firefox's AutoScrollChild scrolls Accelerate() CSS pixels every 20 ms, which
// is 50 times that a second, and FixedVelocityCurve turns a velocity of 1 into
// 5000 DIPs a second.
constexpr float kFlingVelocityPerFirefoxStep = 50.0f / 5000.0f;

// Pointer travel, in DIPs, inside which a released button leaves the
// autoscroll running. Firefox calls it _AUTOSCROLL_SNAP.
constexpr float kSnap = 10.0f;

// Firefox's popup is a 32 DIP disc with 4 DIPs of shadow around it.
constexpr float kDiscRadius = 16.0f;
constexpr float kShadowBlur = 4.0f;
constexpr float kBorderWidth = 1.0f;
constexpr float kChevronWidth = 2.0f;
constexpr float kDotRadius = 2.0f;

constexpr SkColor kDiscColor = SkColorSetARGB(204, 249, 249, 250);
constexpr SkColor kBorderColor = SkColorSetARGB(102, 0, 0, 0);
constexpr SkColor kShadowColor = SkColorSetARGB(51, 0, 0, 0);
constexpr SkColor kChevronColor = SkColorSetARGB(204, 12, 12, 13);
constexpr SkColor kDotColor = SkColorSetARGB(153, 12, 12, 13);

// Firefox's Accelerate(): nothing within 12 DIPs of the start, then a speed
// that grows with the distance to the power of 1.5.
float Accelerate(float distance) {
  const float value = distance / 12.0f;
  if (value > 1) {
    return value * std::sqrt(value) - 1;
  }
  if (value < -1) {
    return value * std::sqrt(-value) + 1;
  }
  return 0;
}

// The three points of a chevron, in the coordinates of Firefox's icon.
struct Chevron {
  gfx::PointF a, apex, b;
};

}  // namespace

gfx::Vector2dF AutoscrollVelocity(const gfx::Vector2dF& distance) {
  return gfx::Vector2dF(
      -Accelerate(distance.x()) * kFlingVelocityPerFirefoxStep,
      -Accelerate(distance.y()) * kFlingVelocityPerFirefoxStep);
}

bool AutoscrollLeftSnap(const gfx::Vector2dF& distance) {
  return std::abs(distance.x()) > kSnap || std::abs(distance.y()) > kSnap;
}

AutoscrollMarker::AutoscrollMarker(const gfx::PointF& center,
                                   float scale,
                                   bool vertical,
                                   bool horizontal)
    : center_(center),
      scale_(scale),
      vertical_(vertical),
      horizontal_(horizontal) {}

void AutoscrollMarker::PaintFrameOverlay(const FrameOverlay& overlay,
                                         GraphicsContext& context,
                                         const gfx::Size& view_size) const {
  const float s = scale_;
  const float half = (kDiscRadius + kShadowBlur) * s;

  // Firefox keeps its popup on the screen. The marker stays in the viewport.
  gfx::PointF c = center_;
  if (view_size.width() >= 2 * half) {
    c.set_x(std::clamp(c.x(), half, view_size.width() - half));
  }
  if (view_size.height() >= 2 * half) {
    c.set_y(std::clamp(c.y(), half, view_size.height() - half));
  }

  DrawingRecorder recorder(
      context, overlay, DisplayItem::kFrameOverlay,
      gfx::ToEnclosingRect(
          gfx::RectF(c.x() - half, c.y() - half, 2 * half, 2 * half)));

  cc::PaintRecorder paint_recorder;
  cc::PaintCanvas* canvas = paint_recorder.beginRecording();

  const float r = kDiscRadius * s;
  const SkRect disc =
      SkRect::MakeLTRB(c.x() - r, c.y() - r, c.x() + r, c.y() + r);

  // The shadow falls outside the disc only, as a CSS box-shadow does.
  canvas->save();
  canvas->clipRRect(SkRRect::MakeOval(disc), SkClipOp::kDifference, true);
  cc::PaintFlags shadow;
  shadow.setAntiAlias(true);
  shadow.setColor(kShadowColor);
  const float sigma = kShadowBlur * s / 2;
  shadow.setImageFilter(sk_make_sp<cc::BlurPaintFilter>(
      sigma, sigma, SkTileMode::kDecal, nullptr));
  canvas->drawOval(disc, shadow);
  canvas->restore();

  const float border = kBorderWidth * s;
  cc::PaintFlags fill;
  fill.setAntiAlias(true);
  fill.setColor(kDiscColor);
  canvas->drawOval(disc.makeInset(border, border), fill);

  cc::PaintFlags ring;
  ring.setAntiAlias(true);
  ring.setStyle(cc::PaintFlags::kStroke_Style);
  ring.setStrokeWidth(border);
  ring.setColor(kBorderColor);
  canvas->drawOval(disc.makeInset(border / 2, border / 2), ring);

  // Firefox's three icons: 22 by 22 DIPs for both axes, 10 by 22 for vertical
  // scrolling alone and 22 by 10 for horizontal.
  const bool both = vertical_ == horizontal_;
  const gfx::SizeF icon(vertical_ && !horizontal_ ? 10 : 22,
                        horizontal_ && !vertical_ ? 10 : 22);
  auto at = [&](const gfx::PointF& p) {
    return SkPoint::Make(c.x() + (p.x() - icon.width() / 2) * s,
                         c.y() + (p.y() - icon.height() / 2) * s);
  };

  SkPathBuilder chevrons;
  auto add = [&](const Chevron& chevron) {
    chevrons.moveTo(at(chevron.a));
    chevrons.lineTo(at(chevron.apex));
    chevrons.lineTo(at(chevron.b));
  };
  if (both) {
    for (const Chevron& chevron :
         std::initializer_list<Chevron>{{{8, 4}, {11, 1}, {14, 4}},
                                        {{8, 18}, {11, 21}, {14, 18}},
                                        {{4, 8}, {1, 11}, {4, 14}},
                                        {{18, 8}, {21, 11}, {18, 14}}}) {
      add(chevron);
    }
  } else if (vertical_) {
    add({{1, 5}, {5, 1}, {9, 5}});
    add({{1, 17}, {5, 21}, {9, 17}});
  } else {
    add({{5, 1}, {1, 5}, {5, 9}});
    add({{17, 1}, {21, 5}, {17, 9}});
  }

  cc::PaintFlags stroke;
  stroke.setAntiAlias(true);
  stroke.setStyle(cc::PaintFlags::kStroke_Style);
  stroke.setStrokeWidth(kChevronWidth * s);
  stroke.setStrokeCap(cc::PaintFlags::kRound_Cap);
  stroke.setStrokeJoin(cc::PaintFlags::kRound_Join);
  stroke.setColor(kChevronColor);
  canvas->drawPath(chevrons.detach(), stroke);

  cc::PaintFlags dot;
  dot.setAntiAlias(true);
  dot.setColor(kDotColor);
  const float d = kDotRadius * s;
  canvas->drawOval(SkRect::MakeLTRB(c.x() - d, c.y() - d, c.x() + d, c.y() + d),
                   dot);

  context.DrawRecord(paint_recorder.finishRecordingAsPicture());
}

}  // namespace blink::zelium

namespace blink {

namespace {

// Keeps the marker of a page's middle-click autoscroll, the FrameOverlay on
// the local root of the frame it started in. Created with the first marker.
class AutoscrollMarkerHolder final
    : public GarbageCollected<AutoscrollMarkerHolder>,
      public Supplement<Page> {
 public:
  static const char kSupplementName[];

  explicit AutoscrollMarkerHolder(Page& page) : Supplement<Page>(page) {}

  void Trace(Visitor* visitor) const override {
    visitor->Trace(marker);
    Supplement<Page>::Trace(visitor);
  }

  Member<FrameOverlay> marker;
};

const char AutoscrollMarkerHolder::kSupplementName[] =
    "ZeliumAutoscrollMarkerHolder";

// The marker of `page`, or null.
FrameOverlay* GetMarker(const Page& page) {
  const AutoscrollMarkerHolder* const holder =
      Supplement<Page>::From<AutoscrollMarkerHolder>(page);
  return holder ? holder->marker.Get() : nullptr;
}

}  // namespace

void AutoscrollController::MoveMiddleClickAutoscroll(
    LocalFrame* frame,
    const gfx::PointF& position_global,
    bool can_scroll_vertically,
    bool can_scroll_horizontally) {
  // Screen positions are in DIPs already, so the distance is not divided by
  // the device pixel ratio.
  const gfx::Vector2dF distance =
      position_global - middle_click_autoscroll_start_pos_global_;
  if (middle_click_mode_ == kMiddleClickInitial &&
      zelium::AutoscrollLeftSnap(distance)) {
    middle_click_mode_ = kMiddleClickHolding;
  }
  gfx::Vector2dF velocity = zelium::AutoscrollVelocity(distance);
  if (!can_scroll_vertically) {
    velocity.set_y(0);
  }
  if (!can_scroll_horizontally) {
    velocity.set_x(0);
  }
  if (velocity != last_velocity_) {
    last_velocity_ = velocity;
    page_->GetChromeClient().AutoscrollFling(velocity, frame);
  }
}

void AutoscrollController::ShowMiddleClickAutoscrollMarker(
    LocalFrame* frame,
    const gfx::PointF& position,
    bool can_scroll_vertically,
    bool can_scroll_horizontally) {
  LocalFrame& local_root = frame->LocalFrameRoot();
  if (LocalFrameView* root_view = local_root.View()) {
    auto* holder = Supplement<Page>::From<AutoscrollMarkerHolder>(*page_);
    if (!holder) {
      holder = MakeGarbageCollected<AutoscrollMarkerHolder>(*page_);
      Supplement<Page>::ProvideTo(*page_, holder);
    }
    holder->marker = MakeGarbageCollected<FrameOverlay>(
        &local_root,
        std::make_unique<zelium::AutoscrollMarker>(
            frame->GetPage()->GetVisualViewport().RootFrameToViewport(position),
            page_->GetChromeClient().WindowToViewportScalar(frame, 1.0f),
            can_scroll_vertically, can_scroll_horizontally));
    root_view->ScheduleAnimation();
  }
}

void AutoscrollController::HideMiddleClickAutoscrollMarker() {
  // StopAutoscroll() leaves these set otherwise, and a box left from the last
  // run would keep its axis from being found when the next one starts.
  vertical_autoscroll_layout_box_ = nullptr;
  horizontal_autoscroll_layout_box_ = nullptr;
  auto* holder = Supplement<Page>::From<AutoscrollMarkerHolder>(*page_);
  if (!holder || !holder->marker) {
    return;
  }
  FrameOverlay* marker = holder->marker.Release();
  if (LocalFrameView* view = marker->Frame().View()) {
    marker->Destroy();
    view->ScheduleAnimation();
  }
}

void AutoscrollController::PaintMiddleClickAutoscrollMarker(
    const LocalFrame& local_root,
    GraphicsContext& context) const {
  FrameOverlay* const marker = GetMarker(*page_);
  if (marker && MiddleClickAutoscrollInProgress() &&
      &marker->Frame() == &local_root) {
    marker->Paint(context);
  }
}

}  // namespace blink
