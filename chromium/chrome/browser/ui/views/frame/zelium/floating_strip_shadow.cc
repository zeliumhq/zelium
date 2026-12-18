// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/frame/zelium/floating_strip_shadow.h"

#include <algorithm>
#include <memory>

#include "base/memory/raw_ptr.h"
#include "base/numerics/safe_conversions.h"
#include "base/scoped_multi_source_observation.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_hide.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/class_property.h"
#include "ui/color/color_provider.h"
#include "ui/compositor/layer.h"
#include "ui/compositor/layer_delegate.h"
#include "ui/compositor/layer_not_drawn.h"
#include "ui/decoration/decoration.h"
#include "ui/decoration/shadow.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/rounded_corners_f.h"
#include "ui/views/view.h"
#include "ui/views/view_observer.h"
#include "ui/views/view_utils.h"
#include "ui/views/zelium_squircle.h"

namespace zelium {

namespace {

// As high as a dialog: the key shadow falls 12 DIP down and is 24 wide, the
// ambient one is 12 wide all around.
constexpr int kElevation = 12;
// The ambient shadow's share of the colour's opacity.
constexpr float kAmbientOpacity = 0.4f;

class FloatingStripShadow : public views::ViewObserver,
                            public ui::LayerDelegate {
 public:
  FloatingStripShadow(views::View& strip,
                      views::View& window_area,
                      int corner_radius)
      : strip_(&strip),
        window_area_(&window_area),
        corner_radius_(corner_radius),
        clip_layer_(std::make_unique<ui::LayerNotDrawn>()),
        decoration_(ui::Decoration::CreateShadow(kElevation)) {
    UpdateColors();
    clip_layer_->SetName("FloatingStripShadow");
    clip_layer_->SetMasksToBounds(true);
    clip_layer_->Add(decoration_->layer());
    UpdateBounds();
    clip_layer_->set_delegate(this);
    strip.AddLayerToRegion(clip_layer_.get(), views::LayerRegion::kBelow);
    observations_.AddObservation(&strip);
    observations_.AddObservation(&window_area);
  }
  FloatingStripShadow(const FloatingStripShadow&) = delete;
  FloatingStripShadow& operator=(const FloatingStripShadow&) = delete;
  ~FloatingStripShadow() override { Detach(); }

  void SetCornerRadius(int corner_radius) {
    corner_radius_ = corner_radius;
    UpdateCorners();
  }

  // views::ViewObserver:
  void OnViewLayerBoundsSet(views::View* observed_view) override {
    if (observed_view == strip_) {
      UpdateBounds();
    }
  }
  void OnViewBoundsChanged(views::View* observed_view) override {
    // The strip may keep its bounds while the window gets others.
    if (observed_view == window_area_) {
      UpdateBounds();
    }
  }
  void OnViewThemeChanged(views::View* observed_view) override {
    if (observed_view == strip_) {
      UpdateColors();
      // The corner style changes with the theme.
      UpdateCorners();
    }
  }
  void OnViewIsDeleting(views::View* observed_view) override { Detach(); }

  // ui::LayerDelegate:
  void OnPaintLayer(const ui::PaintContext& context) override {}
  void OnDeviceScaleFactorChanged(float old_device_scale_factor,
                                  float new_device_scale_factor) override {}
  // A view that clips its layer to its visible bounds, as the floating strip
  // does, gives that clip, in its own coordinates, to the layers in its
  // regions too (View::UpdateLayerClipForVisibleBounds()): right for an ink
  // drop the size of the view, not for a layer that is elsewhere. While the
  // card slid in, that clip cut most of the shadow away, and the whole shadow
  // came at once when the card was all in the window. The layer is clipped by
  // its bounds and has no clip rect.
  void OnLayerClipRectChanged(const gfx::Rect& old_rect,
                              ui::PropertyChangeReason reason) override {
    clip_layer_->SetClipRect(gfx::Rect());
  }

 private:
  void UpdateColors() {
    const ui::ColorProvider* const color_provider =
        strip_ ? strip_->GetColorProvider() : nullptr;
    auto* const shadow =
        decoration_->GetSourceAs<ui::decoration::Shadow>();
    if (!color_provider || !shadow) {
      return;
    }
    const SkColor key =
        color_provider->GetColor(kColorZeliumFloatingStripShadow);
    ui::decoration::Shadow::ElevationToColorsMap colors;
    colors[kElevation] = ui::decoration::Shadow::ElevationColors{
        .key_color = key,
        .ambient_color = SkColorSetA(
            key, base::ClampRound<U8CPU>(SkColorGetA(key) * kAmbientOpacity))};
    shadow->SetColorMap(colors);
  }

  // Puts the clip layer over the window's area and the shadow around the
  // strip's layer in it. The widget may be larger than the window, with the
  // frame's own shadow around it, and the card slides in from there.
  void UpdateBounds() {
    const ui::Layer* const strip_layer = strip_ ? strip_->layer() : nullptr;
    if (!strip_layer || !window_area_ || !window_area_->Contains(strip_)) {
      clip_layer_->SetOpacity(0.0f);
      return;
    }
    // The window's area in the strip's coordinates.
    gfx::Rect window = views::View::ConvertRectToTarget(
        window_area_, strip_, window_area_->GetLocalBounds());
    // No shadow before the card: its reach is in the window while the card
    // is still all outside it.
    clip_layer_->SetOpacity(window.Intersects(gfx::Rect(strip_layer->size()))
                                ? GetCardLook()
                                : 0.0f);
    // Now in those of the layer the strip's layer is in, as the clip layer
    // is.
    window.Offset(strip_layer->bounds().OffsetFromOrigin());
    clip_layer_->SetBounds(window);
    decoration_->SetContentBounds(strip_layer->bounds() -
                                  window.OffsetFromOrigin());
    UpdateCorners();
  }

  // Gives the nine-patch's hole the corners of a circle as far along the
  // edges as the card's own corners reach. A squircle corner lies inside the
  // circle of its radius, and a hole of that radius left the page unshadowed
  // between the two, a light crescent on every corner of the card. A circle
  // of the reach lies inside the squircle, where the card covers it.
  void UpdateCorners() {
    const ui::Layer* const strip_layer = strip_ ? strip_->layer() : nullptr;
    if (!strip_layer) {
      return;
    }
    const gfx::RoundedCornersF extents =
        views::SquircleRect(gfx::RectF(gfx::SizeF(strip_layer->size())),
                            corner_radius_)
            .GetExtents();
    decoration_->SetRoundedCorners(gfx::RoundedCornersF(
        std::max({extents.upper_left(), extents.upper_right(),
                  extents.lower_right(), extents.lower_left()})));
  }

  // How much of a card the strip is: all of one while it floats, and as
  // much as it still looks like the card it was put back from while it
  // docks (GetSidebarCardLook()), with the shadow fading as it does. The
  // strip's bounds change on every frame of that, and so does this.
  float GetCardLook() const {
    const BrowserView* const browser_view =
        window_area_ ? views::AsViewClass<BrowserView>(window_area_.get())
                     : nullptr;
    gfx::Rect card_bounds;
    return GetSidebarCardMorph(browser_view, card_bounds)
               ? GetSidebarCardLook(browser_view)
               : 1.0f;
  }

  void Detach() {
    observations_.RemoveAllObservations();
    clip_layer_->set_delegate(nullptr);
    if (views::View* const strip = strip_.ExtractAsDangling()) {
      strip->RemoveLayerFromRegions(clip_layer_.get());
    }
    window_area_ = nullptr;
  }

  raw_ptr<views::View> strip_;
  raw_ptr<views::View> window_area_;
  // The radius the card's corners are asked for, in DIP.
  int corner_radius_;
  // The layer in the strip's region: as large as the window's area, it cuts
  // the shadow there.
  const std::unique_ptr<ui::Layer> clip_layer_;
  // A nine-patch layer, as the shadows of Chromium's bubbles and menus are:
  // nothing to raster when it comes into sight or moves.
  const std::unique_ptr<ui::Decoration> decoration_;
  base::ScopedMultiSourceObservation<views::View, views::ViewObserver>
      observations_{this};
};

}  // namespace

}  // namespace zelium

DEFINE_UI_CLASS_PROPERTY_TYPE(zelium::FloatingStripShadow*)

namespace zelium {

namespace {

DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(FloatingStripShadow, kFloatingStripShadowKey)

}  // namespace

void UpdateFloatingStripShadow(views::View& strip,
                               views::View& window_area,
                               bool floating,
                               int corner_radius) {
  if (!floating) {
    strip.ClearProperty(kFloatingStripShadowKey);
    return;
  }
  if (FloatingStripShadow* const shadow =
          strip.GetProperty(kFloatingStripShadowKey)) {
    shadow->SetCornerRadius(corner_radius);
    return;
  }
  strip.SetProperty(kFloatingStripShadowKey,
                    std::make_unique<FloatingStripShadow>(strip, window_area,
                                                          corner_radius));
}

}  // namespace zelium
