// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "ui/views/zelium_squircle_mask.h"

#include <memory>

#include "base/check.h"
#include "base/scoped_observation.h"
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
#include "ui/views/view_observer.h"
#include "ui/views/zelium_squircle.h"

namespace views {

namespace {

// The mask covers the target size while the corners follow its clip.
struct MaskBounds {
  gfx::Size size;
  gfx::RectF shape;
};

// Where `layer`'s corners are: on its bounds, or on what its clip rect leaves
// of them, as cc puts circular corners (cc::Layer::EffectiveClipRect()). A
// page laid out wider than its room is cut so while side chrome slides beside
// it (ContentsContainerView::SetTargetContentBounds()).
MaskBounds GetMaskBounds(const ui::Layer& layer) {
  const gfx::Rect bounds(layer.GetTargetBounds().size());
  const gfx::Rect clip = layer.GetTargetClipRect();
  const gfx::Rect shape =
      clip.IsEmpty() ? bounds : gfx::IntersectRects(bounds, clip);
  return {bounds.size(), gfx::RectF(shape)};
}

}  // namespace

// The mask: opaque inside the shape, clear outside it, as large as the layer
// it masks.
class SquircleMask : public ui::LayerDelegate, public ViewObserver {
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

  void Apply(ui::Layer& target,
             const MaskBounds& bounds,
             const gfx::RoundedCornersF& radii) {
    if (target.layer_mask_layer() != &layer_) {
      target.SetMaskLayer(&layer_);
    }
    const bool squircles = SquircleRect::UsesSquircles();
    const bool resized = layer_.size() != bounds.size;
    if (!resized && shape_ == bounds.shape && radii_ == radii &&
        squircles_ == squircles) {
      return;
    }
    shape_ = bounds.shape;
    radii_ = radii;
    squircles_ = squircles;
    if (resized) {
      // Layer::SetBoundsFromAnimation schedules a full paint on resize.
      layer_.SetBounds(gfx::Rect(bounds.size));
    } else {
      layer_.SchedulePaint(gfx::Rect(bounds.size));
    }
  }

  // Gives `owner`'s own layer its corners, through the mask when they are
  // squircles, and keeps them as the layer is resized; a recreated layer
  // takes them at its next bounds.
  void SetOwnLayerCorners(View& owner, const gfx::RoundedCornersF& radii) {
    if (!owner_observation_.IsObserving()) {
      owner_observation_.Observe(&owner);
    }
    own_radii_ = radii;
    UpdateOwnLayer();
  }

  // Takes the corner style in force on the owner's own layer.
  void UpdateOwnLayer() {
    View* const owner = owner_observation_.GetSource();
    ui::Layer* const layer = owner ? owner->layer() : nullptr;
    if (!layer) {
      return;
    }
    const MaskBounds bounds = GetMaskBounds(*layer);
    const bool masked = !SquircleRect(bounds.shape, own_radii_).IsRoundedRect();
    const gfx::RoundedCornersF own_radii =
        masked ? gfx::RoundedCornersF() : own_radii_;
    if (layer->GetTargetRoundedCornerRadius() != own_radii) {
      layer->SetRoundedCornerRadius(own_radii);
    }
    if (masked) {
      Apply(*layer, bounds, own_radii_);
    } else if (layer->layer_mask_layer() == &layer_) {
      layer->SetMaskLayer(nullptr);
    }
  }

  // ViewObserver:
  void OnViewLayerBoundsSet(View* observed_view) override {
    UpdateOwnLayer();
  }
  void OnViewIsDeleting(View* observed_view) override {
    owner_observation_.Reset();
  }

 private:
  // ui::LayerDelegate:
  void OnPaintLayer(const ui::PaintContext& context) override {
    ui::PaintRecorder recorder(context, layer_.size());
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(SK_ColorBLACK);
    SquircleRect(shape_, radii_).Draw(*recorder.canvas(), flags);
  }
  void OnDeviceScaleFactorChanged(float old_device_scale_factor,
                                  float new_device_scale_factor) override {}

  ui::LayerTextured layer_;
  // Where the shape is in the layer, GetMaskBounds().
  gfx::RectF shape_;
  gfx::RoundedCornersF radii_;
  bool squircles_ = false;
  // What SetOwnLayerCorners() was given.
  gfx::RoundedCornersF own_radii_;
  base::ScopedObservation<View, ViewObserver> owner_observation_{this};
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
  if (radii.IsEmpty() || layer.size().IsEmpty()) {
    ClearSquircleMask(owner);
    return radii;
  }
  const MaskBounds bounds = GetMaskBounds(layer);
  if (SquircleRect(bounds.shape, radii).IsRoundedRect()) {
    ClearSquircleMask(owner);
    return radii;
  }
  SquircleMask* mask = owner.GetProperty(kSquircleMaskKey);
  if (!mask) {
    mask =
        owner.SetProperty(kSquircleMaskKey, std::make_unique<SquircleMask>());
  }
  mask->Apply(layer, bounds, radii);
  return gfx::RoundedCornersF();
}

void ApplySquircleMaskToOwnLayer(View& view,
                                 const gfx::RoundedCornersF& radii) {
  ui::Layer* const layer = view.layer();
  CHECK(layer);
  if (radii.IsEmpty()) {
    ClearSquircleMask(view);
    layer->SetRoundedCornerRadius(radii);
    return;
  }
  SquircleMask* mask = view.GetProperty(kSquircleMaskKey);
  if (!mask) {
    mask = view.SetProperty(kSquircleMaskKey, std::make_unique<SquircleMask>());
  }
  mask->SetOwnLayerCorners(view, radii);
}

void RefreshSquircleMask(View& view) {
  if (SquircleMask* const mask = view.GetProperty(kSquircleMaskKey)) {
    mask->UpdateOwnLayer();
  }
}

void ClearSquircleMask(View& owner) {
  // Its layer leaves the one it masks as it goes (ui::Layer::Destroy()).
  owner.ClearProperty(kSquircleMaskKey);
}

}  // namespace views
