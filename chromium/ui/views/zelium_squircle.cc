// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "ui/views/zelium_squircle.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numbers>
#include <optional>
#include <utility>

#include "cc/paint/paint_canvas.h"
#include "cc/paint/paint_flags.h"
#include "third_party/skia/include/core/SkPathBuilder.h"
#include "third_party/skia/include/core/SkRRect.h"
#include "third_party/skia/include/core/SkScalar.h"
#include "ui/color/color_provider.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/gfx/geometry/rrect_f.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/geometry/size_f.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/gfx/geometry/vector2d_f.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/view.h"

namespace views {

namespace {

bool g_uses_squircles = true;

// The corners in RoundedCornersF's and SkRRect's order.
enum CornerIndex { kUpperLeft, kUpperRight, kLowerRight, kLowerLeft };

float GetRadius(const gfx::RoundedCornersF& radii, size_t corner) {
  switch (corner) {
    case kUpperLeft:
      return radii.upper_left();
    case kUpperRight:
      return radii.upper_right();
    case kLowerRight:
      return radii.lower_right();
    default:
      return radii.lower_left();
  }
}

void SetRadius(gfx::RoundedCornersF& radii, size_t corner, float radius) {
  switch (corner) {
    case kUpperLeft:
      radii.set_upper_left(radius);
      return;
    case kUpperRight:
      radii.set_upper_right(radius);
      return;
    case kLowerRight:
      radii.set_lower_right(radius);
      return;
    default:
      radii.set_lower_left(radius);
      return;
  }
}

// The extra length along an edge each of the edge's two corners takes for its
// smoothing, beyond its radius: kSmoothing times the radius of a continuous
// corner, or as much of that as the edge has room for, shared in proportion
// (Figma's budget). `length` is the edge's, at least the two radii together.
std::pair<float, float> GetSmoothingRoom(float length,
                                         float first_radius,
                                         bool first_continuous,
                                         float second_radius,
                                         bool second_continuous) {
  const float first =
      first_continuous ? SquircleRect::kSmoothing * first_radius : 0.0f;
  const float second =
      second_continuous ? SquircleRect::kSmoothing * second_radius : 0.0f;
  const float room =
      std::max(0.0f, length - first_radius - second_radius);
  if (first + second <= room) {
    return {first, second};
  }
  const float share = room / (first + second);
  return {first * share, second * share};
}

// The smoothing each corner is drawn with, in [0, kSmoothing]: 0 for a
// circular corner, less than kSmoothing for one whose edges are too short.
std::array<float, 4> GetSmoothings(const gfx::RectF& rect,
                                   const gfx::RoundedCornersF& radii,
                                   const std::array<bool, 4>& continuous) {
  std::array<float, 4> extra;
  extra.fill(std::numeric_limits<float>::max());
  // Each edge with the corner at its start and the one at its end, clockwise.
  const std::array<std::pair<size_t, size_t>, 4> edges = {
      std::pair(kUpperLeft, kUpperRight), std::pair(kUpperRight, kLowerRight),
      std::pair(kLowerRight, kLowerLeft), std::pair(kLowerLeft, kUpperLeft)};
  for (size_t edge = 0; edge < edges.size(); ++edge) {
    const auto [first, second] = edges[edge];
    const float length = edge % 2 == 0 ? rect.width() : rect.height();
    const auto [first_room, second_room] = GetSmoothingRoom(
        length, GetRadius(radii, first), continuous[first],
        GetRadius(radii, second), continuous[second]);
    extra[first] = std::min(extra[first], first_room);
    extra[second] = std::min(extra[second], second_room);
  }
  // Below this a corner's smoothing can't be seen, and a pill whose size is
  // a float rounding away from twice its radius would otherwise lose the
  // rounded rect's fast paths for nothing.
  constexpr float kMinSmoothing = 0.01f;
  std::array<float, 4> smoothings = {};
  for (size_t corner = kUpperLeft; corner <= kLowerLeft; ++corner) {
    const float radius = GetRadius(radii, corner);
    if (continuous[corner] && radius > 0.0f) {
      const float smoothing =
          std::clamp(extra[corner] / radius, 0.0f, SquircleRect::kSmoothing);
      smoothings[corner] = smoothing < kMinSmoothing ? 0.0f : smoothing;
    }
  }
  return smoothings;
}

// A corner in its own frame: `outer` is the rect's corner, `in` the
// direction from it back along the edge the outline comes in on, `out` the
// direction along the edge it leaves on. Point(u, v) is `u` along `in` and
// `v` along `out` from the corner.
struct Corner {
  gfx::PointF outer;
  gfx::Vector2dF in;
  gfx::Vector2dF out;

  SkPoint Point(float u, float v) const {
    return gfx::PointFToSkPoint(outer + gfx::ScaleVector2d(in, u) +
                                gfx::ScaleVector2d(out, v));
  }
};

// Adds the corner of `radius` and `smoothing` to `path`, from the point where
// it leaves the incoming edge to the one where it meets the outgoing edge.
// Figma's smoothed corner (figure 11.1 of "Desperately seeking squircles";
// MartinRGB's and figma-squircle's construction): the curve leaves the edge
// at p = (1 + smoothing) radius from the corner, a cubic Bézier with its
// control points on the edge takes it to the circle of `radius` in the
// corner, an arc of 90 (1 - smoothing) degrees follows the circle, and the
// mirror image of the first Bézier takes it to the other edge.
void AddCorner(SkPathBuilder& path,
               const Corner& corner,
               float radius,
               float smoothing) {
  if (radius <= 0.0f) {
    path.lineTo(corner.Point(0, 0));
    return;
  }
  if (smoothing <= 0.0f) {
    path.lineTo(corner.Point(radius, 0));
    path.conicTo(corner.Point(0, 0), corner.Point(0, radius),
                 SK_ScalarRoot2Over2);
    return;
  }
  const double r = radius;
  const double p = (1 + smoothing) * r;
  const double arc_angle = std::numbers::pi / 2 * (1 - smoothing);
  // The chord of the arc along each edge's direction.
  const double arc = std::sin(arc_angle / 2) * r * std::numbers::sqrt2;
  const double alpha = (std::numbers::pi / 2 - arc_angle) / 2;
  const double p3_to_p4 = r * std::tan(alpha / 2);
  const double beta = std::numbers::pi / 4 * smoothing;
  const double c = p3_to_p4 * std::cos(beta);
  const double d = c * std::tan(beta);
  const double b = (p - arc - c - d) / 3;
  const double a = 2 * b;
  // The arc's ends, on the circle about (r, r), and where the tangents at
  // them meet, on the diagonal: a conic of the weight cos(arc_angle / 2)
  // through it is the arc.
  const double tangents =
      r - r / (std::numbers::sqrt2 * std::cos(arc_angle / 2));
  path.lineTo(corner.Point(p, 0));
  path.cubicTo(corner.Point(p - a, 0), corner.Point(p - a - b, 0),
               corner.Point(d + arc, d));
  path.conicTo(corner.Point(tangents, tangents), corner.Point(d, d + arc),
               std::cos(arc_angle / 2));
  path.cubicTo(corner.Point(0, d + arc + c), corner.Point(0, d + arc + b + c),
               corner.Point(0, p));
}

// The outline of `rect` from the top edge clockwise, each corner of its
// radius and smoothing.
SkPath BuildPath(const gfx::RectF& rect,
                 const gfx::RoundedCornersF& radii,
                 const std::array<float, 4>& smoothings) {
  const std::array<Corner, 4> corners = {
      Corner{rect.origin(), gfx::Vector2dF(0, 1), gfx::Vector2dF(1, 0)},
      Corner{rect.top_right(), gfx::Vector2dF(-1, 0), gfx::Vector2dF(0, 1)},
      Corner{rect.bottom_right(), gfx::Vector2dF(0, -1),
             gfx::Vector2dF(-1, 0)},
      Corner{rect.bottom_left(), gfx::Vector2dF(1, 0), gfx::Vector2dF(0, -1)}};
  // From where the upper left corner meets the top edge.
  const float upper_left = radii.upper_left();
  SkPathBuilder path;
  path.moveTo(corners[kUpperLeft].Point(
      0, upper_left * (1 + smoothings[kUpperLeft])));
  for (size_t corner : {kUpperRight, kLowerRight, kLowerLeft, kUpperLeft}) {
    AddCorner(path, corners[corner], GetRadius(radii, corner),
              smoothings[corner]);
  }
  path.close();
  return path.detach();
}

class SquircleBackground : public Background {
 public:
  SquircleBackground(ui::ColorVariant color, float radius) : radius_(radius) {
    set_color(color);
  }
  SquircleBackground(const SquircleBackground&) = delete;
  SquircleBackground& operator=(const SquircleBackground&) = delete;
  ~SquircleBackground() override = default;

  // Background:
  void Paint(gfx::Canvas* canvas, View* view) const override {
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setStyle(cc::PaintFlags::kFill_Style);
    flags.setColor(color().ResolveToSkColor(view->GetColorProvider()));
    SquircleRect(gfx::RectF(view->GetLocalBounds()), radius_)
        .Draw(*canvas, flags);
  }

  std::optional<gfx::RoundedCornersF> GetRoundedCornerRadii() const override {
    return gfx::RoundedCornersF(radius_);
  }

  void OnViewThemeChanged(View* view) override {
    if (color().IsLogical()) {
      view->SchedulePaint();
    }
  }

 private:
  const float radius_;
};

class SquircleBorder : public Border {
 public:
  SquircleBorder(int thickness, float radius, ui::ColorVariant color)
      : thickness_(thickness), radius_(radius) {
    set_color(color);
  }
  SquircleBorder(const SquircleBorder&) = delete;
  SquircleBorder& operator=(const SquircleBorder&) = delete;
  ~SquircleBorder() override = default;

  // Border:
  void Paint(const View& view, gfx::Canvas* canvas) override {
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setStyle(cc::PaintFlags::kStroke_Style);
    flags.setStrokeWidth(thickness_);
    flags.setColor(color().ResolveToSkColor(view.GetColorProvider()));
    DrawSquircleRect(*canvas, gfx::RectF(view.GetLocalBounds()), radius_,
                     flags, thickness_ / 2.0f);
  }
  gfx::Insets GetInsets() const override { return gfx::Insets(thickness_); }
  gfx::Size GetMinimumSize() const override {
    return gfx::Size(thickness_ * 2, thickness_ * 2);
  }
  void OnViewThemeChanged(View* view) override {
    if (color().IsLogical()) {
      view->SchedulePaint();
    }
  }

 private:
  const int thickness_;
  const float radius_;
};

}  // namespace

// static
void SquircleRect::SetUsesSquircles(bool squircles) {
  g_uses_squircles = squircles;
}

// static
bool SquircleRect::UsesSquircles() {
  return g_uses_squircles;
}

SquircleRect::SquircleRect() = default;

SquircleRect::SquircleRect(const gfx::RectF& rect, float radius)
    : SquircleRect(rect, gfx::RoundedCornersF(radius)) {}

SquircleRect::SquircleRect(const gfx::RectF& rect,
                           const gfx::RoundedCornersF& radii)
    : rect_(rect) {
  // Every decision is made here, for the shape as asked, in DIP.
  const float largest = std::max(0.0f, std::min(rect.width(), rect.height()) / 2);
  for (size_t corner = kUpperLeft; corner <= kLowerLeft; ++corner) {
    const float radius = std::min(GetRadius(radii, corner), largest);
    // Corners too small for the difference to show stay circular. A pill's
    // ends are continuous but have no room to be smoothed: they stay round.
    continuous_[corner] = g_uses_squircles && radius >= kMinRadius;
    SetRadius(radii_, corner, radius);
  }
}

SquircleRect::SquircleRect(const gfx::RRectF& shape)
    : SquircleRect(
          shape.rect(),
          gfx::RoundedCornersF(
              shape.GetCornerRadii(gfx::RRectF::Corner::kUpperLeft).x(),
              shape.GetCornerRadii(gfx::RRectF::Corner::kUpperRight).x(),
              shape.GetCornerRadii(gfx::RRectF::Corner::kLowerRight).x(),
              shape.GetCornerRadii(gfx::RRectF::Corner::kLowerLeft).x())) {}

// static
SquircleRect SquircleRect::Concentric(const gfx::RectF& rect,
                                      float outer_radius,
                                      float gap) {
  gfx::RectF outer(rect);
  outer.Outset(gap);
  SquircleRect shape(outer, outer_radius);
  shape.Inset(gap);
  return shape;
}

SquircleRect::SquircleRect(const SquircleRect&) = default;
SquircleRect& SquircleRect::operator=(const SquircleRect&) = default;
SquircleRect::~SquircleRect() = default;

bool SquircleRect::IsRoundedRect() const {
  return std::ranges::none_of(GetSmoothings(rect_, radii_, continuous_),
                              [](float smoothing) { return smoothing > 0.0f; });
}

gfx::RoundedCornersF SquircleRect::GetExtents() const {
  const std::array<float, 4> smoothings =
      GetSmoothings(rect_, radii_, continuous_);
  gfx::RoundedCornersF extents;
  for (size_t corner = kUpperLeft; corner <= kLowerLeft; ++corner) {
    SetRadius(extents, corner,
              GetRadius(radii_, corner) * (1 + smoothings[corner]));
  }
  return extents;
}

void SquircleRect::Inset(float inset) {
  rect_.Inset(inset);
  for (size_t corner = kUpperLeft; corner <= kLowerLeft; ++corner) {
    // A square corner stays square, also moved out.
    const float radius = GetRadius(radii_, corner);
    if (radius > 0.0f) {
      SetRadius(radii_, corner, std::max(0.0f, radius - inset));
    }
  }
}

void SquircleRect::Offset(float dx, float dy) {
  rect_.Offset(dx, dy);
}

void SquircleRect::Scale(float x_scale, float y_scale) {
  rect_.Scale(x_scale, y_scale);
  // Corners stay circular or continuous, not elliptical: what is scaled
  // unevenly is a fraction of a pixel, as a canvas put on the pixel grid.
  radii_.Scale(std::min(x_scale, y_scale));
}

SkPath SquircleRect::GetPath() const {
  const std::array<float, 4> smoothings =
      GetSmoothings(rect_, radii_, continuous_);
  if (std::ranges::none_of(smoothings,
                           [](float smoothing) { return smoothing > 0.0f; })) {
    return SkPath::RRect(SkRRect(gfx::RRectF(rect_, radii_)));
  }
  return BuildPath(rect_, radii_, smoothings);
}

SkPath SquircleRect::GetStrokePath(float width) const {
  // Skia's stroker offsets each Bézier of a continuous corner with pieces
  // that left a pixel at as little as three quarters of the stroke's
  // coverage every few pixels along the flat start of the curve, where it
  // leaves the edge (docs/squircles.md). The two outlines, filled even-odd,
  // cover what the stroke does, at the anti-aliasing of a fill.
  SquircleRect outer = *this;
  outer.Inset(-width / 2);
  SquircleRect inner = *this;
  inner.Inset(width / 2);
  SkPathBuilder band(SkPathFillType::kEvenOdd);
  band.addPath(outer.GetPath());
  if (!inner.rect_.IsEmpty()) {
    band.addPath(inner.GetPath());
  }
  return band.detach();
}

// static
float SquircleRect::GetEnclosingCircularRadius(float radius,
                                               const gfx::SizeF& size) {
  // A continuous corner leaves the edges later than the circle of its radius
  // and follows that circle in its middle, inside it everywhere (measured on
  // these Béziers): the circle of its own radius encloses it.
  const gfx::RectF rect = size.IsEmpty()
                              ? gfx::RectF(4 * radius + 2, 4 * radius + 2)
                              : gfx::RectF(size);
  return SquircleRect(rect, radius).radii_.upper_left();
}

void SquircleRect::Draw(gfx::Canvas& canvas,
                        const cc::PaintFlags& flags) const {
  Draw(*canvas.sk_canvas(), flags);
}

void SquircleRect::Draw(cc::PaintCanvas& canvas,
                        const cc::PaintFlags& flags) const {
  if (IsRoundedRect()) {
    canvas.drawRRect(SkRRect(gfx::RRectF(rect_, radii_)), flags);
    return;
  }
  // A stroke, unless a hairline or dashed, is the band it covers, filled
  // (GetStrokePath()).
  const float width = flags.getStrokeWidth();
  if (flags.getStyle() == cc::PaintFlags::kStroke_Style && width > 0.0f &&
      !flags.getPathEffect()) {
    cc::PaintFlags fill = flags;
    fill.setStyle(cc::PaintFlags::kFill_Style);
    canvas.drawPath(GetStrokePath(width), fill);
    return;
  }
  canvas.drawPath(GetPath(), flags);
}

void DrawSquircleRect(gfx::Canvas& canvas,
                      const gfx::RectF& rect,
                      float radius,
                      const cc::PaintFlags& flags,
                      float inset) {
  SquircleRect shape(rect, radius);
  if (inset != 0.0f) {
    shape.Inset(inset);
  }
  shape.Draw(canvas, flags);
}

std::unique_ptr<Background> CreateSquircleBackground(ui::ColorVariant color,
                                                     float radius) {
  return std::make_unique<SquircleBackground>(color, radius);
}

std::unique_ptr<Border> CreateSquircleBorder(int thickness,
                                             float radius,
                                             ui::ColorVariant color) {
  return std::make_unique<SquircleBorder>(thickness, radius, color);
}

}  // namespace views
