// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "ui/views/zelium_squircle.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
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

// Blink's ApproximateSuperellipseHalfCornerAsBezierCurve()
// (third_party/blink/renderer/platform/geometry/path_builder.cc), with the
// same constants and float steps: the two control points and the end of a
// cubic Bézier from the start of the corner, (0, 1), to its middle at 45
// degrees, which follows the superellipse of the exponent `curvature`, in
// the frame of Corner::MapPoint(). The second half is the same curve
// transposed.
std::array<gfx::Vector2dF, 3> ComputeHalfCornerBezier(float parameter) {
  // Blink's Superellipse::Exponent(), kept as a float by ContouredRect.
  const float curvature = static_cast<float>(std::pow(2, parameter));
  static constexpr std::array<double, 7> p = {
      1.2430920942724248, 2.010479023614843,  0.32922901179443753,
      0.2823023142212073, 1.3473704261055421, 2.9149468637949814,
      0.9106507102917086};
  const float s = std::log2(curvature);
  const float slope =
      p[0] + (p[6] - p[0]) * 0.5 * (1 + std::tanh(p[5] * (s - p[1])));
  const float base = 1 / (1 + std::exp(-slope * (0 - p[1])));
  const float logistic = 1 / (1 + std::exp(-slope * (s - p[1])));
  const float a = (logistic - base) / (1 - base);
  const float b = p[2] * std::exp(-p[3] * std::pow(s, p[4]));
  // ContouredRect::Corner::HalfCornerForCurvature(): the superellipse at 45
  // degrees.
  const float half_corner = std::pow(0.5, 1 / curvature);
  return {gfx::Vector2dF(a, 1),
          gfx::Vector2dF(half_corner - b, half_corner + b),
          gfx::Vector2dF(half_corner, half_corner)};
}

// The unit curve is shared by every full-strength corner, regardless of
// radius, position and display scale. Short rows can have a different curve.
std::array<gfx::Vector2dF, 3> GetHalfCornerBezier(float parameter) {
  if (parameter == SquircleRect::kSuperellipseParameter) {
    static const auto bezier =
        ComputeHalfCornerBezier(SquircleRect::kSuperellipseParameter);
    return bezier;
  }
  return ComputeHalfCornerBezier(parameter);
}

gfx::Vector2dF Transpose(const gfx::Vector2dF& vector) {
  return gfx::Vector2dF(vector.y(), vector.x());
}

// The largest circle, as a fraction of the corner's radius, that lies
// outside the quarter superellipse of `parameter` at every angle, a little
// smaller to leave room: where the circle of radius c meets a point x, y away
// from the corner along its two edges, c = x + y + sqrt(2 x y), and the
// circle is outside the curve where it is smaller than that for every point
// of it. The second Bézier mirrors the first, so measuring one is enough.
float GetEnclosingCircleScale(float parameter) {
  const auto bezier = GetHalfCornerBezier(parameter);
  const std::array<gfx::Vector2dF, 4> points = {gfx::Vector2dF(0, 1),
                                                bezier[0], bezier[1],
                                                bezier[2]};
  float scale = 1.0f;
  constexpr int kSteps = 64;
  for (int step = 0; step <= kSteps; ++step) {
    const float t = static_cast<float>(step) / kSteps;
    const float u = 1 - t;
    const gfx::Vector2dF point = gfx::ScaleVector2d(points[0], u * u * u) +
                                 gfx::ScaleVector2d(points[1], 3 * u * u * t) +
                                 gfx::ScaleVector2d(points[2], 3 * u * t * t) +
                                 gfx::ScaleVector2d(points[3], t * t * t);
    // MapPoint()'s (1, 1) is the outer corner.
    const float x = std::max(0.0f, 1 - point.x());
    const float y = std::max(0.0f, 1 - point.y());
    scale = std::min(scale, x + y + std::sqrt(2 * x * y));
  }
  return scale * 0.98f;
}

// A corner as Blink's ContouredRect::Corner: the points of the square the
// quarter is drawn in, from the start of the curve, clockwise around the
// shape, through the outer corner to its end, and the center, where the two
// edges' tangents would meet the curve's center.
struct Corner {
  gfx::PointF start;
  gfx::PointF outer;
  gfx::PointF end;
  gfx::PointF center;

  // ContouredRect::Corner::MapPoint(): (0, 1) is the start, (1, 0) the end,
  // (1, 1) the outer corner.
  SkPoint MapPoint(const gfx::Vector2dF& point) const {
    return gfx::PointFToSkPoint(
        center + gfx::ScaleVector2d(outer - start, point.x()) +
        gfx::ScaleVector2d(start - center, point.y()));
  }
};

// ContouredRect::Corner(rect, rotation, curvature): the corner's square
// `corner_rect` with its vertices rotated so the first is where the curve
// starts.
Corner MakeCorner(const gfx::RectF& corner_rect, int rotation) {
  std::array<gfx::PointF, 4> vertices = {
      corner_rect.origin(), corner_rect.top_right(),
      corner_rect.bottom_right(), corner_rect.bottom_left()};
  std::rotate(vertices.begin(), vertices.begin() + rotation, vertices.end());
  return {vertices[0], vertices[1], vertices[2], vertices[3]};
}

// AddCurvedCorner() of path_builder.cc for a convex corner: a quarter circle
// as a conic for the parameter 1, else the two Béziers of the quarter
// superellipse of `parameter`.
void AddCorner(SkPathBuilder& path, const Corner& corner, float parameter) {
  path.lineTo(gfx::PointFToSkPoint(corner.start));
  if (corner.start == corner.outer || corner.outer == corner.end) {
    // No radius: a square corner.
    path.lineTo(gfx::PointFToSkPoint(corner.outer));
    path.lineTo(gfx::PointFToSkPoint(corner.end));
    return;
  }
  if (parameter <= 1.0f) {
    path.conicTo(gfx::PointFToSkPoint(corner.outer),
                 gfx::PointFToSkPoint(corner.end), SK_ScalarRoot2Over2);
    return;
  }
  const auto bezier = GetHalfCornerBezier(parameter);
  path.cubicTo(corner.MapPoint(bezier[0]), corner.MapPoint(bezier[1]),
               corner.MapPoint(bezier[2]));
  path.cubicTo(corner.MapPoint(Transpose(bezier[1])),
               corner.MapPoint(Transpose(bezier[0])),
               gfx::PointFToSkPoint(corner.end));
}

// PathBuilder::AddContouredRect() for a rect that is its own origin: the
// top right corner, then clockwise, each corner the quarter superellipse of
// its radius and parameter.
SkPath BuildPath(const gfx::RectF& rect,
                 const gfx::RoundedCornersF& radii,
                 const std::array<float, 4>& parameters) {
  const float upper_left = radii.upper_left();
  const float upper_right = radii.upper_right();
  const float lower_right = radii.lower_right();
  const float lower_left = radii.lower_left();
  const Corner top_right = MakeCorner(
      gfx::RectF(rect.right() - upper_right, rect.y(), upper_right,
                 upper_right),
      0);
  const Corner bottom_right = MakeCorner(
      gfx::RectF(rect.right() - lower_right, rect.bottom() - lower_right,
                 lower_right, lower_right),
      1);
  const Corner bottom_left = MakeCorner(
      gfx::RectF(rect.x(), rect.bottom() - lower_left, lower_left,
                 lower_left),
      2);
  const Corner top_left = MakeCorner(
      gfx::RectF(rect.x(), rect.y(), upper_left, upper_left), 3);

  SkPathBuilder path;
  path.moveTo(gfx::PointFToSkPoint(top_right.start));
  AddCorner(path, top_right, parameters[kUpperRight]);
  AddCorner(path, bottom_right, parameters[kLowerRight]);
  AddCorner(path, bottom_left, parameters[kLowerLeft]);
  AddCorner(path, top_left, parameters[kUpperLeft]);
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

DEFINE_UI_CLASS_PROPERTY_KEY(bool, kCircularCornersKey, false)

SquircleRect::SquircleRect() = default;

SquircleRect::SquircleRect(const gfx::RectF& rect, float radius)
    : SquircleRect(rect, gfx::RoundedCornersF(radius)) {}

SquircleRect::SquircleRect(const gfx::RectF& rect,
                           const gfx::RoundedCornersF& radii)
    : rect_(rect) {
  // Every decision is made here, for the shape as asked, in DIP.
  const float largest =
      std::max(0.0f, std::min(rect.width(), rect.height()) / 2);
  for (size_t corner = kUpperLeft; corner <= kLowerLeft; ++corner) {
    const float radius = std::min(GetRadius(radii, corner), largest);
    SetRadius(radii_, corner, radius);
    // Corners too small for the difference to show stay circular.
    if (!g_uses_squircles || radius < kMinRadius) {
      continue;
    }
    // Give the transition its full length even on short rows. Once the
    // two corners meet, soften their curvature towards a pill without
    // pulling the ends back in. Scaling the reach by strength too would
    // make the radius shrink as the requested radius grows.
    const float strength =
        std::clamp((kRoundShare - radius / largest) /
                       (kRoundShare - kFullSquircleShare),
                   0.0f, 1.0f);
    const float parameter = 1 + strength * (kSuperellipseParameter - 1);
    // A corner all but a circle is one, so a shape all but a pill keeps the
    // rounded rect's fast paths.
    if (parameter > 1.01f) {
      parameters_[corner] = parameter;
      SetRadius(radii_, corner, std::min(radius * kRadiusScale, largest));
    }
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
  return std::ranges::all_of(parameters_,
                             [](float parameter) { return parameter <= 1.0f; });
}

gfx::RoundedCornersF SquircleRect::GetExtents() const {
  // A quarter superellipse leaves the edges where its radius says, as a
  // circle does.
  return radii_;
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
  // Corners stay quarters of a circle or of a superellipse, not of an
  // ellipse: what is scaled unevenly is a fraction of a pixel, as a canvas
  // put on the pixel grid.
  radii_.Scale(std::min(x_scale, y_scale));
}

SkPath SquircleRect::GetPath() const {
  if (IsRoundedRect()) {
    return SkPath::RRect(SkRRect(gfx::RRectF(rect_, radii_)));
  }
  return BuildPath(rect_, radii_, parameters_);
}

SkPath SquircleRect::GetStrokePath(float width) const {
  // Skia's stroker offsets each Bézier of a squircle corner with pieces that
  // left a pixel at as little as three quarters of the stroke's coverage
  // every few pixels along the flat start of the curve, where it leaves the
  // edge (docs/squircles.md). The two outlines, filled even-odd,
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
  // Large enough for a whole squircle.
  const float side = 2 * radius / kFullSquircleShare + 2;
  const gfx::RectF rect =
      size.IsEmpty() ? gfx::RectF(side, side) : gfx::RectF(size);
  const SquircleRect shape(rect, radius);
  const float parameter = shape.parameters_[kUpperLeft];
  const float drawn = shape.radii_.upper_left();
  if (parameter == kSuperellipseParameter) {
    static const float scale = GetEnclosingCircleScale(kSuperellipseParameter);
    return drawn * scale;
  }
  return parameter > 1.0f ? drawn * GetEnclosingCircleScale(parameter) : drawn;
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
