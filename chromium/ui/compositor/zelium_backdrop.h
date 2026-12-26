// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef UI_COMPOSITOR_ZELIUM_BACKDROP_H_
#define UI_COMPOSITOR_ZELIUM_BACKDROP_H_

#include "ui/compositor/compositor_export.h"

// zelium: what ui::Layer's backdrop filter lacks for frosted glass. A layer
// blurs what is behind it (Layer::SetBackgroundBlur()), and a blur alone
// greys it: the colours of the page average out. CSS's
// `backdrop-filter: blur() saturate()` and the desktops' glass make them
// more vivid again. Kept out of layer.h, which most of the browser includes;
// layer.cc keeps the value in a map by layer and adds it to the layer's
// backdrop filters, after the blur. See docs/glass.md.
namespace ui {

class Layer;

// Saturates what shows through `layer`'s backdrop filter by `saturation`, as
// CSS's saturate(): 1 leaves the colours as they are and takes the layer out
// of the map, more makes them more vivid. Only seen together with a
// background blur, zoom or inversion, which give the layer a backdrop
// filter. A clone of the layer (Layer::Clone()) has it too.
COMPOSITOR_EXPORT void SetLayerBackdropSaturation(Layer* layer,
                                                  float saturation);

// What SetLayerBackdropSaturation() gave `layer`, 1 without.
COMPOSITOR_EXPORT float GetLayerBackdropSaturation(const Layer* layer);

// Makes what shows through `layer`'s backdrop filter opaque: where what is
// behind the layer is partly transparent, as a translucent window is, the
// blurred backdrop takes alpha 1 and keeps its colours, so what lies sharp
// under the layer doesn't show through it. Only seen together with a
// background blur. A clone of the layer has it too.
COMPOSITOR_EXPORT void SetLayerBackdropOpaque(Layer* layer, bool opaque);

// What SetLayerBackdropOpaque() gave `layer`, false without.
COMPOSITOR_EXPORT bool IsLayerBackdropOpaque(const Layer* layer);

// Moves what `layer` blurs `shift` DIP to the right before it is blurred, to
// the left if negative. The blur repeats the outermost column of pixels past
// the layer's edge, so a few dark pixels at that edge darken a wide band
// inside it. Shifted by their width, the blur starts from the column beside
// them. Only seen together with a background blur. A clone of the layer has it
// too.
COMPOSITOR_EXPORT void SetLayerBackdropShift(Layer* layer, int shift);

// What SetLayerBackdropShift() gave `layer`, 0 without.
COMPOSITOR_EXPORT int GetLayerBackdropShift(const Layer* layer);

}  // namespace ui

#endif  // UI_COMPOSITOR_ZELIUM_BACKDROP_H_
