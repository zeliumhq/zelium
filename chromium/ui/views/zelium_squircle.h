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

// zelium: the corners of what zelium paints are squircles, Zen's subtle ones:
// each is a quarter of the superellipse CSS draws for `corner-shape:
// superellipse(1.45)`, drawn with the same two cubic Béziers per corner as
// Blink (ApproximateSuperellipseHalfCornerAsBezierCurve() in
// third_party/blink/renderer/platform/geometry/path_builder.cc), so a native
// card and a WebUI one with that corner-shape have the same outline. The
// setting "Corner shape" (zelium.corner_style) turns them back into Chromium's
// circular corners, live. See docs/squircles.md.
//
// A SquircleRect is a rect with a radius at each corner, decided once, in DIP,
// as the corner style in force draws it:
// - Squircle (the default): a corner of radius `r` is a superellipse of
//   radius `r * kRadiusScale`, no more than half the rect's shorter side. A
//   superellipse bulges towards its corner more than a circle of the same
//   radius; the larger radius brings its middle back to about where the
//   circle's was (0.034 r further out), and starts the curve earlier along
//   the edges, which is the softness a squircle is for.
// - Round, or a corner of less than kMinRadius, or one of half the shorter
//   side (a pill, a circle): the circular corner of radius `r`, as before.
// Inset(), Offset() and Scale() then keep each corner what it is, so a
// hairline inside a card's edge and a card drawn in pixels stay concentric
// with the card.
class VIEWS_EXPORT SquircleRect {
 public:
  // CSS's superellipse parameter: corner-shape: superellipse(1.45). The
  // superellipse |x|^K + |y|^K = 1 has the exponent K = 2^1.45 = 2.732
  // (Superellipse::Exponent() in Blink).
  static constexpr float kSuperellipseParameter = 1.45f;
  // How much rounder a squircle corner is than the circular one it replaces.
  static constexpr float kRadiusScale = 1.2f;
  // Corners smaller than this stay circular: there a superellipse is a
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
  // `gap` from its edges: concentric with the outer shape's corners as the
  // corner style draws them. With circular corners that is a radius of
  // `outer_radius - gap`; a squircle's corners are larger than their radius
  // says, and the ones inside it are as much larger.
  static SquircleRect Concentric(const gfx::RectF& rect,
                                 float outer_radius,
                                 float gap);
  SquircleRect(const SquircleRect&);
  SquircleRect& operator=(const SquircleRect&);
  ~SquircleRect();

  // The path of `rect` with each corner the quarter superellipse of the
  // parameter `parameter` and radius `radii`, exactly as Blink builds it for
  // `border-radius: <radii>; corner-shape: superellipse(<parameter>)`, with no
  // radius scaled or circle kept. Radii that don't fit are not scaled down.
  static SkPath GetSuperellipsePath(
      const gfx::RectF& rect,
      const gfx::RoundedCornersF& radii,
      float parameter = kSuperellipseParameter);

  const gfx::RectF& rect() const { return rect_; }

  // The radii the corners are drawn with, kRadiusScale larger than asked for
  // a squircle corner.
  const gfx::RoundedCornersF& radii() const { return radii_; }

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

  // The outline, starting at the top edge and going clockwise as Blink's.
  SkPath GetPath() const;

  // The radius of a circular corner that lies outside the corner of
  // `radius` (DIP) of a shape of `size` in the corner style in force: its
  // own radius for a circular one, a smaller one around a superellipse. For
  // a clip that only does circular corners, as a layer's fast rounded
  // corners, around a clip path or a fill of this shape, which it then
  // leaves whole. An empty `size` is taken as large enough for any radius.
  static float GetEnclosingCircularRadius(float radius, const gfx::SizeF& size);

  // Fills or strokes the shape, as `flags` say.
  void Draw(gfx::Canvas& canvas, const cc::PaintFlags& flags) const;
  void Draw(cc::PaintCanvas& canvas, const cc::PaintFlags& flags) const;

 private:
  gfx::RectF rect_;
  gfx::RoundedCornersF radii_;
  // Per corner, upper left, upper right, lower right, lower left: whether it
  // is a quarter superellipse rather than a quarter circle.
  std::array<bool, 4> superellipse_ = {};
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
