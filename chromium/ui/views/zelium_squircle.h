// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef UI_VIEWS_ZELIUM_SQUIRCLE_H_
#define UI_VIEWS_ZELIUM_SQUIRCLE_H_

#include <array>
#include <memory>

#include "third_party/skia/include/core/SkPath.h"
#include "ui/color/color_variant.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/rounded_corners_f.h"
#include "ui/gfx/geometry/size_f.h"
#include "ui/views/views_export.h"

namespace cc {
class PaintCanvas;
class PaintFlags;
}  // namespace cc

namespace gfx {
class Canvas;
class RRectF;
}  // namespace gfx

namespace views {

class Background;
class Border;

// zelium: the corners of what zelium paints are squircles as iOS draws them:
// UIKit's continuous corners (CALayerCornerCurve.continuous, SwiftUI's
// RoundedRectangle(style: .continuous)). A continuous corner of radius `r` has
// a circular arc of radius `r` in its middle, where it is where the circular
// corner is, and cubic Béziers on either side whose curvature grows from 0 at
// the edge, so the curve leaves each edge further from the corner, about
// 1.52 r from it, without the kink in curvature a circle has there. It lies
// inside the circular corner of the same radius everywhere. The curve is
// Figma's corner smoothing (the construction of its "Desperately seeking
// squircles"), at kSmoothing, which stays within 0.9% of the radius of the
// corner UIKit draws (as PaintCode measured its Béziers). WebUI draws the
// closest superellipse, see zelium_corner_style_css.h. The setting "Corner
// shape" (zelium.corner_style) turns them back into Chromium's circular
// corners, live. See docs/squircles.md.
//
// A SquircleRect is a rect with a radius at each corner, decided once, in DIP,
// as the corner style in force draws it:
// - Squircle (the default): a corner of radius `r`, no more than half the
//   rect's shorter side, is a continuous corner of radius `r`. Where the
//   edge is too short for both of its corners to reach 1.52 r along it, they
//   are smoothed less, down to circular, as Figma does, so a pill's ends stay
//   round.
// - Round, or a corner of less than kMinRadius: the circular corner of radius
//   `r`, as before.
// Inset(), Offset() and Scale() then keep each corner what it is, so a
// hairline inside a card's edge and a card drawn in pixels stay concentric
// with the card, as iOS 26's concentric shapes are: the inner radius is the
// outer one less the gap.
class VIEWS_EXPORT SquircleRect {
 public:
  // Figma's corner smoothing that fits UIKit's continuous corner best: the
  // curve leaves the edge (1 + kSmoothing) r from the corner and has a
  // circular arc of 90 (1 - kSmoothing) degrees in its middle.
  static constexpr float kSmoothing = 0.52f;
  // Corners smaller than this stay circular: there a continuous corner is a
  // fraction of a pixel away from a circle.
  static constexpr float kMinRadius = 6.0f;

  // The corner style in force, the same for the whole browser: squircles
  // when true (the default), Chromium's circular corners when false.
  // zelium::WatchCornerStyle() sets it from the profile's pref.
  static void SetUsesSquircles(bool squircles);
  static bool UsesSquircles();

  SquircleRect();
  // `rect` with circular corners of `radius` (DIP) as the corner style in
  // force draws them.
  SquircleRect(const gfx::RectF& rect, float radius);
  SquircleRect(const gfx::RectF& rect, const gfx::RoundedCornersF& radii);
  // The rect and corner radii of `shape`, whose corners are circular.
  explicit SquircleRect(const gfx::RRectF& shape);
  // The shape of `rect` inside a shape with corners of `outer_radius` (DIP),
  // `gap` from its edges: concentric with the outer shape's corners, a radius
  // of `outer_radius - gap`, as iOS 26's concentric shapes.
  static SquircleRect Concentric(const gfx::RectF& rect,
                                 float outer_radius,
                                 float gap);
  SquircleRect(const SquircleRect&);
  SquircleRect& operator=(const SquircleRect&);
  ~SquircleRect();

  const gfx::RectF& rect() const { return rect_; }

  // The radii the corners are drawn with: as asked, no more than half the
  // rect's shorter side.
  const gfx::RoundedCornersF& radii() const { return radii_; }

  // How far along the edges each corner's curve reaches from the corner: its
  // radius for a circular corner, up to 1.52 times that for a continuous one.
  // What lies further from the corner is the rect's own edge.
  gfx::RoundedCornersF GetExtents() const;

  // Whether every corner is circular, so the shape is a plain rounded rect:
  // in the Round style, and for small corners and pills.
  bool IsRoundedRect() const;

  // Moves the rect in by `inset` on every side and makes every corner as
  // much smaller, concentric with this one: where a hairline of width `w`
  // is stroked, Inset(w / 2). A negative `inset` moves it out.
  void Inset(float inset);
  void Offset(float dx, float dy);
  // Scales the rect and the radii, as into pixels.
  void Scale(float scale) { Scale(scale, scale); }
  void Scale(float x_scale, float y_scale);

  // The outline, starting at the top edge and going clockwise.
  SkPath GetPath() const;

  // What a stroke of `width` along the outline covers, to fill: the band
  // between the shape outset and inset by half of it. Skia's stroker left
  // holes in a thin stroke of a continuous corner, where the corner leaves
  // its edge; a fill of this has none. Draw() strokes with it.
  SkPath GetStrokePath(float width) const;

  // The radius of a circular corner that lies outside the corner of
  // `radius` (DIP) of a shape of `size` in the corner style in force, for a
  // clip that only does circular corners, as a layer's fast rounded corners,
  // around a clip path or a fill of this shape, which it then leaves whole:
  // the corner's own radius, as drawn, since a continuous corner lies inside
  // the circular one of its radius. An empty `size` is taken as large enough
  // for any radius.
  static float GetEnclosingCircularRadius(float radius, const gfx::SizeF& size);

  // Fills or strokes the shape, as `flags` say.
  void Draw(gfx::Canvas& canvas, const cc::PaintFlags& flags) const;
  void Draw(cc::PaintCanvas& canvas, const cc::PaintFlags& flags) const;

 private:
  gfx::RectF rect_;
  gfx::RoundedCornersF radii_;
  // Per corner, upper left, upper right, lower right, lower left: whether it
  // is a continuous corner rather than a circular one.
  std::array<bool, 4> continuous_ = {};
};

// Draws `rect` with corners of `radius` in the corner style in force, moved
// in by `inset` (for a stroke, half its width) after its corners were made.
VIEWS_EXPORT void DrawSquircleRect(gfx::Canvas& canvas,
                                   const gfx::RectF& rect,
                                   float radius,
                                   const cc::PaintFlags& flags,
                                   float inset = 0.0f);

// A background that fills the view in `color` with corners of `radius` in the
// corner style in force: CreateRoundedRectBackground() for zelium's surfaces.
VIEWS_EXPORT std::unique_ptr<Background> CreateSquircleBackground(
    ui::ColorVariant color,
    float radius);

// A border of `thickness` in `color` along the view's edges, with corners of
// `radius` in the corner style in force: CreateRoundedRectBorder() for
// zelium's surfaces.
VIEWS_EXPORT std::unique_ptr<Border> CreateSquircleBorder(
    int thickness,
    float radius,
    ui::ColorVariant color);

}  // namespace views

#endif  // UI_VIEWS_ZELIUM_SQUIRCLE_H_
