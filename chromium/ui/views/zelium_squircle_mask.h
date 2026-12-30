// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef UI_VIEWS_ZELIUM_SQUIRCLE_MASK_H_
#define UI_VIEWS_ZELIUM_SQUIRCLE_MASK_H_

#include "ui/gfx/geometry/rounded_corners_f.h"
#include "ui/views/views_export.h"

namespace ui {
class Layer;
}  // namespace ui

namespace views {

class View;

// zelium: squircle corners on a layer, which ui::Layer's rounded corners
// can't draw (they are circular), through a mask layer that paints the
// layer's SquircleRect. The page card's web contents has its corners so
// (NativeViewHostAura::ApplyRoundedCorners(), docs/squircles.md).
//
// Gives `layer`, whose rounded corners are to be `radii`, those corners in the
// corner style in force, with a mask owned by `owner`, and returns the radii
// the layer keeps itself: none while the mask draws the corners, else
// `radii`, and `owner` has no mask any more. That is when every corner is
// circular: in the Round style, under SquircleRect::kMinRadius, as a pill.
// The mask is as large as the layer and repaints only as the layer's size,
// the radii or the corner style change; it takes the layer's device scale
// factor with it.
VIEWS_EXPORT gfx::RoundedCornersF ApplySquircleMask(
    View& owner,
    ui::Layer& layer,
    const gfx::RoundedCornersF& radii);

// Gives `view`'s own layer, and with it the layers in it, the corners `radii`
// in the corner style in force. As ApplySquircleMask(), but the mask, owned
// by `view`, follows the layer as it is resized; a recreated layer takes it
// at its next bounds.
//
// For one clip round a layer and what is in it, as the page card's
// background and the page in it take (ContentsWebView::SetBackgroundRadii()):
// clipped each on its own, each edge pixel of the page lets the background
// show through, by up to a quarter where the two cover half of it, and the
// corners of a page over a white background get a bright rim.
VIEWS_EXPORT void ApplySquircleMaskToOwnLayer(
    View& view,
    const gfx::RoundedCornersF& radii);

// Repaints the mask ApplySquircleMaskToOwnLayer() gave `view`, if any, in the
// corner style in force.
VIEWS_EXPORT void RefreshSquircleMask(View& view);

// Takes the mask of ApplySquircleMask() or ApplySquircleMaskToOwnLayer() off
// the layer it is on, as `owner` gives the layer up.
VIEWS_EXPORT void ClearSquircleMask(View& owner);

}  // namespace views

#endif  // UI_VIEWS_ZELIUM_SQUIRCLE_MASK_H_
