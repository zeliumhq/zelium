// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_CUSTOM_CORNERS_BACKGROUND_HOOKS_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_CUSTOM_CORNERS_BACKGROUND_HOOKS_H_

#include <optional>

#include "ui/views/zelium_squircle.h"

class SkPath;

namespace cc {
class PaintFlags;
}  // namespace cc

namespace gfx {
class Canvas;
class RectF;
class RoundedCornersF;
}  // namespace gfx

namespace views {
class View;
}  // namespace views

// zelium: what custom_corners_background.cc calls of zelium's code. Each
// declaration is a copy of one in the header named above it, which has its
// documentation; common_hooks.h says why.
namespace zelium {

// glass_material.h
std::optional<views::SquircleRect> GetFloatingCardShape(
    const views::View& view,
    const gfx::RectF& rect,
    const gfx::RoundedCornersF& radii);
bool PaintFloatingCardOutline(gfx::Canvas& canvas,
                              const views::View& view,
                              const gfx::RectF& rect,
                              const gfx::RoundedCornersF& radii,
                              bool top,
                              bool right,
                              bool bottom,
                              bool left,
                              const cc::PaintFlags& flags);
bool PaintFrostedBackground(gfx::Canvas& canvas,
                            const views::View& view,
                            const SkPath& shape,
                            const gfx::RoundedCornersF& radii);

// window_glass.h
bool PaintTopBarGlass(gfx::Canvas& canvas,
                      const views::View& view,
                      const SkPath& shape);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_CUSTOM_CORNERS_BACKGROUND_HOOKS_H_
