// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef UI_VIEWS_ZELIUM_SQUIRCLE_H_
#define UI_VIEWS_ZELIUM_SQUIRCLE_H_

#include <array>
#include <memory>

#include "third_party/skia/include/core/SkPath.h"
#include "ui/base/class_property.h"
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

// zelium: the corners of what zelium paints are squircles, continuous corners:
// each is a quarter of the superellipse CSS draws for `corner-shape:
// superellipse(1.55)`, drawn with the same two cubic Béziers per corner as
// Blink (ApproximateSuperellipseHalfCornerAsBezierCurve() in
// third_party/blink/renderer/platform/geometry/path_builder.cc), so a native
// card and a WebUI one with that corner-shape have the same outline. The
// setting "Corner shape" (zelium.corner_style) turns them back into Chromium's
// circular corners, live. See docs/squircles.md.
//
// A SquircleRect is a rect with a radius at each corner, decided once, in DIP,
// as the corner style in force draws it:
// - Squircle (the default): a corner of radius `r` is a superellipse of
//   radius `r * kRadiusScale`. A superellipse bulges towards its corner more
//   than a circle of the same radius; the larger radius starts the curve
//   further along the edges and gives the curve room to turn. A corner whose
//   radius comes close to half the rect's shorter side, a row of a tab's
//   proportions, is less of a superellipse, down to a circle for a pill's
//   ends (kFullSquircleShare, kRoundShare).
// - Round, or a corner of less than kMinRadius: the circular corner of radius
//   `r`, as before.
// Inset(), Offset() and Scale() then keep each corner what it is, so a
// hairline inside a card's edge and a card drawn in pixels stay concentric
// with the card.
class VIEWS_EXPORT SquircleRect {
 public:
  // CSS's superellipse parameter: corner-shape: superellipse(1.55), the
  // superellipse |x|^n + |y|^n = 1 of n = 2^1.55 = 2.93
  // (Superellipse::Exponent() in Blink). 1 is a circle, 2 CSS's `squircle`.
  static constexpr float kSuperellipseParameter = 1.55f;
  // How much larger a squircle corner's radius is than the circular one's it
  // replaces: CSS's corner-shape keeps the radius, which makes a squircle
  // look smaller than the circle.
  static constexpr float kRadiusScale = 1.6f;
  // A corner is all squircle while its radius is no more than
  // kFullSquircleShare of half the rect's shorter side, and less of one up to
  // kRoundShare, from where it is a circle, as a pill's ends are.
  static constexpr float kFullSquircleShare = 0.6f;
  static constexpr float kRoundShare = 1.0f;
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
  // corner style draws them, a radius `gap` less than the outer one's.
  static SquircleRect Concentric(const gfx::RectF& rect,
                                 float outer_radius,
                                 float gap);
  SquircleRect(const SquircleRect&);
  SquircleRect& operator=(const SquircleRect&);
  ~SquircleRect();

  const gfx::RectF& rect() const { return rect_; }

  // The radii the corners are drawn with: kRadiusScale larger than asked for
  // a squircle corner, no more than half the rect's shorter side.
  const gfx::RoundedCornersF& radii() const { return radii_; }

  // How far along the edges each corner's curve reaches from the corner: the
  // radius it is drawn with, up to kRadiusScale times the one asked for a
  // squircle corner. What lies further from the corner is the rect's own
  // edge.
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
  // holes in a thin stroke of a squircle corner, where the corner leaves its
  // edge; a fill of this has none. Draw() strokes with it.
  SkPath GetStrokePath(float width) const;

  // The radius of a circular corner that lies outside the corner of
  // `radius` (DIP) of a shape of `size` in the corner style in force, for a
  // clip that only does circular corners, as a layer's fast rounded corners,
  // around a clip path or a fill of this shape, which it then leaves whole:
  // its own radius for a circular corner, a smaller one around a
  // superellipse, which bulges further into its corner. An empty `size` is
  // taken as large enough for any radius.
  static float GetEnclosingCircularRadius(float radius, const gfx::SizeF& size);

  // Fills or strokes the shape, as `flags` say.
  void Draw(gfx::Canvas& canvas, const cc::PaintFlags& flags) const;
  void Draw(cc::PaintCanvas& canvas, const cc::PaintFlags& flags) const;

 private:
  gfx::RectF rect_;
  gfx::RoundedCornersF radii_;
  // Per corner, upper left, upper right, lower right, lower left: CSS's
  // superellipse parameter it is drawn with, 1 for a circular corner.
  std::array<float, 4> parameters_ = {1.0f, 1.0f, 1.0f, 1.0f};
};

// Set on a view whose BubbleBorder keeps Chromium's circular corners in every
// corner style, as a menu's does around its round card (docs/squircles.md).
VIEWS_EXPORT extern const ui::ClassProperty<bool>* const kCircularCornersKey;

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
