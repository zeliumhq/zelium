// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "ui/views/zelium_squircle_mask.h"

#include <memory>

#include "cc/paint/paint_flags.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/class_property.h"
#include "ui/compositor/layer.h"
#include "ui/compositor/layer_delegate.h"
#include "ui/compositor/layer_textured.h"
#include "ui/compositor/paint_recorder.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/geometry/size_f.h"
#include "ui/views/view.h"
#include "ui/views/zelium_squircle.h"

namespace views {

// The mask: opaque inside the shape, clear outside it, as large as the layer
// it masks.
class SquircleMask : public ui::LayerDelegate {
 public:
  SquircleMask() {
    layer_.set_delegate(this);
    layer_.SetFillsBoundsOpaquely(false);
    layer_.SetName("SquircleMask");
  }
  SquircleMask(const SquircleMask&) = delete;
  SquircleMask& operator=(const SquircleMask&) = delete;
  ~SquircleMask() override {
    // Leaves the layer it masks, if it is still there.
    layer_.set_delegate(nullptr);
  }

  void Apply(ui::Layer& target, const gfx::RoundedCornersF& radii) {
    if (target.layer_mask_layer() != &layer_) {
      target.SetMaskLayer(&layer_);
    }
    const gfx::Size size = target.size();
    const bool squircles = SquircleRect::UsesSquircles();
    if (layer_.size() == size && radii_ == radii && squircles_ == squircles) {
      return;
    }
    radii_ = radii;
    squircles_ = squircles;
    layer_.SetBounds(gfx::Rect(size));
    layer_.SchedulePaint(gfx::Rect(size));
  }

 private:
  // ui::LayerDelegate:
  void OnPaintLayer(const ui::PaintContext& context) override {
    ui::PaintRecorder recorder(context, layer_.size());
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(SK_ColorBLACK);
    SquircleRect(gfx::RectF(gfx::SizeF(layer_.size())), radii_)
        .Draw(*recorder.canvas(), flags);
  }
  void OnDeviceScaleFactorChanged(float old_device_scale_factor,
                                  float new_device_scale_factor) override {}

  ui::LayerTextured layer_;
  gfx::RoundedCornersF radii_;
  bool squircles_ = false;
};

}  // namespace views

DEFINE_UI_CLASS_PROPERTY_TYPE(views::SquircleMask*)

namespace views {
namespace {

DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(SquircleMask, kSquircleMaskKey)

}  // namespace

gfx::RoundedCornersF ApplySquircleMask(View& owner,
                                       ui::Layer& layer,
                                       const gfx::RoundedCornersF& radii) {
  const gfx::Size size = layer.size();
  if (radii.IsEmpty() || size.IsEmpty() ||
      SquircleRect(gfx::RectF(gfx::SizeF(size)), radii).IsRoundedRect()) {
    ClearSquircleMask(owner);
    return radii;
  }
  SquircleMask* mask = owner.GetProperty(kSquircleMaskKey);
  if (!mask) {
    mask = owner.SetProperty(kSquircleMaskKey,
                             std::make_unique<SquircleMask>());
  }
  mask->Apply(layer, radii);
  return gfx::RoundedCornersF();
}

void ClearSquircleMask(View& owner) {
  // Its layer leaves the one it masks as it goes (ui::Layer::Destroy()).
  owner.ClearProperty(kSquircleMaskKey);
}

}  // namespace views
