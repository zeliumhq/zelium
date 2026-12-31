// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/frame/zelium/glass_material.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>
#include <utility>

#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/functional/function_ref.h"
#include "base/location.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/raw_ref.h"
#include "base/numerics/safe_conversions.h"
#include "base/scoped_multi_source_observation.h"
#include "base/scoped_observation.h"
#include "base/task/sequenced_task_runner.h"
#include "cc/paint/paint_flags.h"
#include "cc/paint/paint_shader.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/tabs/zelium/glass_prefs.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/contents_container_view.h"
#include "chrome/browser/ui/views/frame/custom_corners_background.h"
#include "chrome/browser/ui/views/frame/multi_contents_view.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_hide.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_metrics.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_surface.h"
#include "chrome/browser/ui/views/frame/zelium/window_glass.h"
#include "chrome/browser/ui/views/location_bar/location_bar_view.h"
#include "chrome/browser/ui/views/toolbar/toolbar_button.h"
#include "components/prefs/pref_change_registrar.h"
#include "components/prefs/pref_service.h"
#include "third_party/skia/include/core/SkPath.h"
#include "third_party/skia/include/core/SkPoint.h"
#include "third_party/skia/include/core/SkRRect.h"
#include "third_party/skia/include/core/SkRect.h"
#include "third_party/skia/include/effects/SkGradient.h"
#include "third_party/skia/include/pathops/SkPathOps.h"
#include "ui/base/class_property.h"
#include "ui/color/color_provider.h"
#include "ui/compositor/compositor.h"
#include "ui/compositor/layer.h"
#include "ui/compositor/zelium_backdrop.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/rounded_corners_f.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/gfx/geometry/vector2d_f.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/gfx/shadow_value.h"
#include "ui/gfx/skia_paint_util.h"
#include "ui/views/background.h"
#include "ui/views/controls/menu/zelium_menu_glass.h"
#include "ui/views/view.h"
#include "ui/views/view_observer.h"
#include "ui/views/view_tracker.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"
#include "ui/views/zelium_squircle.h"

namespace zelium {

class FloatingStripGlass;
class GlassMaterialWatcher;

// A view's callback of SetOnGlassChanged().
struct GlassChangedCallback {
  base::RepeatingClosure callback;
};

}  // namespace zelium

DEFINE_UI_CLASS_PROPERTY_TYPE(zelium::FloatingStripGlass*)
DEFINE_UI_CLASS_PROPERTY_TYPE(zelium::GlassChangedCallback*)
DEFINE_UI_CLASS_PROPERTY_TYPE(zelium::GlassMaterialWatcher*)

namespace zelium {

namespace {

// What the prefs of a window's profile say (glass_prefs.h).
struct GlassMaterial {
  // What floats over the page is glass.
  bool enabled = true;
  bool low_gpu = false;
  // The window itself is glass, where it can be (window_glass.h), whether
  // `enabled` is or not.
  bool window = true;
  WindowBlur window_blur = WindowBlur::kStandard;
  // The opacity of the window's tint, in percent.
  int window_opacity = kDefaultGlassWindowOpacity;

  friend bool operator==(const GlassMaterial&, const GlassMaterial&) = default;
};

GlassMaterial ReadGlassMaterial(const PrefService& prefs) {
  GlassMaterial material;
  material.enabled = prefs.GetBoolean(kGlassEnabledPref);
  material.low_gpu = prefs.GetBoolean(kGlassLowGpuPref);
  material.window = prefs.GetBoolean(kGlassWindowPref);
  const int blur = prefs.GetInteger(kGlassWindowBlurPref);
  if (blur == static_cast<int>(WindowBlur::kOff)) {
    material.window_blur = WindowBlur::kOff;
  }
  material.window_opacity =
      std::clamp(prefs.GetInteger(kGlassWindowOpacityPref),
                 kMinGlassWindowOpacity, kMaxGlassWindowOpacity);
  return material;
}

// The glass, in the terms of design/glass-playground.html: the blur in DIP,
// the saturation, the tint's opacity over a light and over a dark surface,
// and the highlight, which the sheen and the rim are shares of. Little more
// than the page's colours shows through. A dark surface gets a little more
// tint, so light text keeps its contrast over a light page.
struct GlassValues {
  float blur_sigma;
  float saturation;
  float tint_light;
  float tint_dark;
  float highlight;
};
constexpr GlassValues kGlassValues = {40.0f, 1.3f, 0.72f, 0.76f, 0.25f};

// The sheen and the rim as shares of the highlight: the playground's sheen
// is white at 22% of it, and the task's Arc look 18%; a dark surface gets
// less of both, which would wash it out.
constexpr float kSheenShareLight = 0.18f;
constexpr float kSheenShareDark = 0.10f;
constexpr float kRimShareLight = 0.55f;
constexpr float kRimShareDark = 0.40f;
// The sheen is gone 40% of the way along its diagonal.
constexpr float kSheenReach = 0.4f;
// The rim at the bottom, as a share of its alpha at the top.
constexpr float kRimBottomShare = 0.4f;
// The hairline on the edge: faint on a light surface, where it keeps the
// glass off a white page, and stronger on a dark one, where the rim inside
// it carries the edge over a dark page.
constexpr float kHairlineLight = 0.08f;
constexpr float kHairlineDark = 0.40f;
// The share of the page's pixels the blur reads, in DIP (Layer divides it by
// the device scale factor). A blur of 16 DIP or more hides any resampling;
// a third is ChromeOS's for its blurred shelf and app list.
constexpr float kQuality = 1.0f;
constexpr float kLowGpuQuality = 0.33f;

GlassLook MakeGlassLook(const GlassMaterial& material, bool dark) {
  const GlassValues& values = kGlassValues;
  GlassLook look;
  look.blur_sigma = values.blur_sigma;
  look.saturation = values.saturation;
  look.tint_alpha = base::ClampRound<SkAlpha>(
      (dark ? values.tint_dark : values.tint_light) * SK_AlphaOPAQUE);
  look.sheen_alpha =
      values.highlight * (dark ? kSheenShareDark : kSheenShareLight);
  look.rim_alpha = values.highlight * (dark ? kRimShareDark : kRimShareLight);
  look.hairline_alpha = dark ? kHairlineDark : kHairlineLight;
  look.quality = material.low_gpu ? kLowGpuQuality : kQuality;
  return look;
}

BrowserView* FindBrowserView(const views::View& view) {
  const views::Widget* const widget = view.GetWidget();
  return widget ? BrowserView::GetBrowserViewForNativeWindow(
                      widget->GetNativeWindow())
                : nullptr;
}

SkColor WithAlpha(SkColor color, float alpha) {
  return SkColorSetA(color, base::ClampRound<SkAlpha>(
                                std::clamp(alpha, 0.0f, 1.0f) * 255.0f));
}

// Paints the glass in `shape`; `inset_shape` gives the shape that much
// smaller, concentric with it, or none where it can't.
void PaintGlass(gfx::Canvas& canvas,
                const SkPath& shape,
                base::FunctionRef<std::optional<SkPath>(float)> inset_shape,
                SkColor surface,
                const GlassLook& look,
                bool single_edge) {
  const SkRect bounds = shape.getBounds();
  if (bounds.isEmpty()) {
    return;
  }

  // The tint: the surface's colour over the blurred page.
  cc::PaintFlags tint;
  tint.setAntiAlias(true);
  // The powerbar owns a transparent layer. Replace the shadow with
  // glass in one antialiased pass. Cutting the shadow out first and
  // then painting the tint over it leaks the page at partial coverage.
  if (look.outlined) {
    tint.setBlendMode(SkBlendMode::kSrc);
  }
  const SkColor4f tint_color =
      SkColor4f::FromColor(SkColorSetA(surface, look.tint_alpha));
  tint.setColor(tint_color);

  // The sheen, as linear-gradient(150deg, white, transparent 40%) over the
  // tint: the gradient's line runs through the middle, down and a little to
  // the right, and is as long as the box is across in that direction. Its
  // few levels over a long run would show as hard bands, so it is dithered,
  // and painted with the tint as one gradient of the white laid over it. Skia
  // clamps a dithered colour to its alpha, which white alone already is, and
  // would dither it only downwards.
  if (look.sheen_alpha > 0.0f) {
    constexpr SkVector kDirection = {0.5f, 0.8660254f};
    const float length = bounds.width() * kDirection.x() +
                         bounds.height() * kDirection.y();
    const SkPoint start = SkPoint::Make(bounds.centerX(), bounds.centerY()) -
                          kDirection * (length / 2);
    const SkPoint points[] = {start,
                              start + kDirection * (length * kSheenReach)};
    const float sheen = std::clamp(look.sheen_alpha, 0.0f, 1.0f);
    const float alpha = sheen + tint_color.fA * (1.0f - sheen);
    const auto lit = [&](float channel) {
      return (sheen + channel * tint_color.fA * (1.0f - sheen)) / alpha;
    };
    const SkColor4f colors[] = {
        {lit(tint_color.fR), lit(tint_color.fG), lit(tint_color.fB), alpha},
        tint_color};
    // White over the tint is linear along the gradient in premultiplied
    // colour, not in plain colour.
    SkGradient::Interpolation interpolation;
    interpolation.fInPremul = SkGradient::Interpolation::InPremul::kYes;
    // The paint's alpha would scale the shader's.
    tint.setColor(SkColors::kBlack);
    tint.setDither(true);
    tint.setShader(cc::PaintShader::MakeLinearGradient(
        points, colors, nullptr, 2, SkTileMode::kClamp, interpolation));
  }
  canvas.DrawPath(shape, tint);

  const std::optional<SkPath> inner = inset_shape(1.0f);
  if (!inner) {
    return;
  }
  // On the long, shallow part of a squircle a black line and a white
  // line in adjacent pixels cancel as the edge crosses a pixel boundary.
  // Use one line on squircle surfaces unless the card calls for both.
  const bool dark = color_utils::IsDark(surface);
  if (look.hairline_alpha > 0.0f && (!single_edge || !dark)) {
    gfx::ScopedCanvas scoped_canvas(&canvas);
    canvas.ClipPath(*inner, /*do_anti_alias=*/true, SkClipOp::kDifference);
    cc::PaintFlags hairline;
    hairline.setAntiAlias(true);
    hairline.setColor(WithAlpha(SK_ColorBLACK, look.hairline_alpha));
    canvas.DrawPath(shape, hairline);
  }
  // Light from above, on the outside edge or just inside the keyline.
  if (look.rim_alpha > 0.0f && (!single_edge || dark)) {
    gfx::ScopedCanvas scoped_canvas(&canvas);
    const std::optional<SkPath> rim_cutout =
        single_edge ? inner : inset_shape(2.0f);
    if (!rim_cutout) {
      return;
    }
    canvas.ClipPath(*rim_cutout, /*do_anti_alias=*/true,
                    SkClipOp::kDifference);
    const SkPoint points[] = {
        SkPoint::Make(bounds.x(), bounds.y()),
        SkPoint::Make(bounds.x(), look.rim_fade > 0.0f
                                      ? bounds.y() + look.rim_fade
                                      : bounds.bottom())};
    const SkColor4f colors[] = {
        SkColor4f::FromColor(WithAlpha(SK_ColorWHITE, look.rim_alpha)),
        SkColor4f::FromColor(
            WithAlpha(SK_ColorWHITE, look.rim_alpha * kRimBottomShare))};
    cc::PaintFlags rim;
    rim.setAntiAlias(true);
    rim.setShader(cc::PaintShader::MakeLinearGradient(
        points, colors, nullptr, 2, SkTileMode::kClamp));
    canvas.DrawPath(single_edge ? shape : *inner, rim);
  }
}

// On a view that may be glass, and is while its window's material is: the
// floating sidebar card while it floats, the powerbar's panel, the Ctrl+Tab
// preview (UpdateFrostedGlass()).
DEFINE_UI_CLASS_PROPERTY_KEY(bool, kGlassSurfaceKey, false)

DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(GlassChangedCallback, kGlassChangedKey)

// Has what in `view` takes another colour over glass take it again: the
// address fields their fill (GetFieldPaintColor(), location_bar_view_hooks.h),
// which LocationBarView takes as its theme changes, as its bounds do and as
// it gains or loses focus; the toolbar buttons their disabled colour
// (GetDisabledIconColorOnGlass()); and the views of SetOnGlassChanged()
// whatever they take.
void RefreshOnGlassIn(views::View& view) {
  if (!view.GetWidget()) {
    return;
  }
  if (const GlassChangedCallback* const changed =
          view.GetProperty(kGlassChangedKey)) {
    // A copy: the callback may set another.
    const base::RepeatingClosure callback = changed->callback;
    callback.Run();
  }
  if (LocationBarView* const field = views::AsViewClass<LocationBarView>(&view)) {
    field->OnThemeChanged();
    return;
  }
  if (ToolbarButton* const button = views::AsViewClass<ToolbarButton>(&view)) {
    button->UpdateIcon();
  }
  for (views::View* const child : view.children()) {
    RefreshOnGlassIn(*child);
  }
}

// The same once the browser view's layout is over: the sidebar card starts
// and stops floating in it (VerticalTabStripRegionView::
// SetFloatingStyleForLayout()), which is no theme change, and a field taking
// its fill there would change the layout it is in.
void RefreshOnGlassInSoon(views::View& view) {
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(
          [](std::unique_ptr<views::ViewTracker> tracker) {
            if (views::View* const view = tracker->view()) {
              RefreshOnGlassIn(*view);
            }
          },
          std::make_unique<views::ViewTracker>(&view)));
}

// The glass a sidebar card keeps as it docks into a window of glass.
struct DockingCardGlass {
  // The card's shape where it lies over a page, which its layer blurs and
  // tints.
  SkPath over_page;
  // The share of its sheen, rim and hairline it keeps, GetSidebarCardLook().
  float edges = 1.0f;
};

// A bounds notification only needs to know if the card is docking over
// glass. Leave the path intersection to the backdrop update and paint.
const BrowserView* GetGlassWindowForDocking(const views::View& strip) {
  const BrowserView* const browser_view = FindBrowserView(strip);
  gfx::Rect card_bounds;
  if (!GetSidebarCardMorph(browser_view, card_bounds) ||
      !IsWindowGlass(browser_view)) {
    return nullptr;
  }
  return browser_view;
}

// Beside the page the window's own glass shows, which the card's backdrop
// would tint a second time.
std::optional<DockingCardGlass> GetDockingCardGlass(const views::View& strip,
                                                    const SkPath& shape) {
  const BrowserView* const browser_view = GetGlassWindowForDocking(strip);
  if (!browser_view) {
    return std::nullopt;
  }
  DockingCardGlass glass;
  if (!Op(shape, GetPageCards(strip), kIntersect_SkPathOp, &glass.over_page)) {
    glass.over_page.reset();
  }
  glass.edges = GetSidebarCardLook(browser_view);
  return glass;
}

// How much larger views records the paint of `view`, which has a layer, than
// cc scales the layer's backdrop bounds. Views rounds the view's edges in its
// parent to whole pixels (views::PaintInfo), so at 1.25 the two can end a
// pixel apart at the right and bottom.
gfx::Vector2dF GetPaintScaleOverLayerScale(const views::View& view) {
  const ui::Layer* const layer = view.layer();
  const ui::Compositor* const compositor =
      layer ? layer->GetCompositor() : nullptr;
  const gfx::Rect bounds = view.GetMirroredBounds();
  if (!compositor || !compositor->is_pixel_canvas() || bounds.IsEmpty()) {
    return gfx::Vector2dF(1.0f, 1.0f);
  }
  const float scale = layer->device_scale_factor();
  const int width =
      std::round(bounds.right() * scale) - std::round(bounds.x() * scale);
  const int height =
      std::round(bounds.bottom() * scale) - std::round(bounds.y() * scale);
  return gfx::Vector2dF(width / (bounds.width() * scale),
                        height / (bounds.height() * scale));
}

// How far the backdrop of the floating sidebar card `strip` is shifted
// (ui::SetLayerBackdropShift()) so its blur starts from the page's edge while
// the card lies over the room between the page and the window's edge, as it
// does until the end of its slide, or ends where the page does, as at rest. 0
// beside a side panel, where what the card covers past the page is no empty
// room.
int GetBackdropShiftOntoPage(const views::View& strip) {
  BrowserView* const browser_view = FindBrowserView(strip);
  const MultiContentsView* const contents =
      browser_view ? browser_view->multi_contents_view() : nullptr;
  if (!contents || !contents->IsDrawn()) {
    return 0;
  }
  gfx::Rect pages;
  for (const ContentsContainerView* const page :
       contents->contents_container_views()) {
    if (page && page->IsDrawn()) {
      pages.Union(views::View::ConvertRectToTarget(page, &strip,
                                                   page->GetLocalBounds()));
    }
  }
  gfx::Rect card = strip.GetLocalBounds();
  card.Intersect(views::View::ConvertRectToTarget(
      browser_view, &strip, browser_view->GetLocalBounds()));
  if (pages.IsEmpty() || card.IsEmpty()) {
    return 0;
  }
  const auto is_room = [](int width) {
    return width >= 0 && width <= kSidebarEdgeInset;
  };
  // 1 DIP more than the room: at a fractional scale the page's last column of
  // pixels may be part room.
  if (const int right = card.right() - pages.right(); is_room(right)) {
    return right + 1;
  }
  if (const int left = pages.x() - card.x(); is_room(left)) {
    return -(left + 1);
  }
  return 0;
}

}  // namespace

// Owned by the browser view, so it goes before the profile does.
class GlassMaterialWatcher : public views::ViewObserver {
 public:
  explicit GlassMaterialWatcher(BrowserView& browser_view)
      : browser_view_(browser_view) {
    PrefService* const prefs = browser_view.GetProfile()->GetPrefs();
    // A value no choice of Settings has, such as the 2 of the former
    // "Blurred (KWin)", would leave none of them selected there. It counts as
    // the default already (ReadGlassMaterial()).
    const int blur = prefs->GetInteger(kGlassWindowBlurPref);
    if (blur != static_cast<int>(WindowBlur::kStandard) &&
        blur != static_cast<int>(WindowBlur::kOff)) {
      prefs->ClearPref(kGlassWindowBlurPref);
    }
    pref_registrar_.Init(prefs);
    for (const char* const pref :
         {kGlassEnabledPref, kGlassLowGpuPref,
          kGlassWindowPref, kGlassWindowBlurPref, kGlassWindowOpacityPref}) {
      pref_registrar_.Add(pref,
                          base::BindRepeating(&GlassMaterialWatcher::Update,
                                              base::Unretained(this)));
    }
    view_observation_.Observe(&browser_view);
    material_ = ReadGlassMaterial(*pref_registrar_.prefs());
  }
  GlassMaterialWatcher(const GlassMaterialWatcher&) = delete;
  GlassMaterialWatcher& operator=(const GlassMaterialWatcher&) = delete;
  ~GlassMaterialWatcher() override = default;

  const GlassMaterial& material() const { return material_; }

  // views::ViewObserver:
  void OnViewIsDeleting(views::View* observed_view) override {
    pref_registrar_.RemoveAll();
    view_observation_.Reset();
  }

 private:
  void Update() {
    const GlassMaterial material = ReadGlassMaterial(*pref_registrar_.prefs());
    if (material == material_) {
      return;
    }
    material_ = material;
    // The window may start or stop being glass itself, and tells the
    // platform window so before it repaints.
    UpdateWindowGlass(*browser_view_, /*theme_changes=*/true);
    if (views::Widget* const widget = browser_view_->GetWidget()) {
      // What is glass takes its backdrop again as its theme changes
      // (UpdateFrostedGlass()), and what is painted over it, the tab rows,
      // the tiles and the address field, repaints with it.
      widget->ThemeChanged();
    }
    // And what takes its colour over glass elsewhere.
    RefreshOnGlassIn(*browser_view_);
    browser_view_->SchedulePaint();
  }

  const raw_ref<BrowserView> browser_view_;
  PrefChangeRegistrar pref_registrar_;
  GlassMaterial material_;
  base::ScopedObservation<views::View, views::ViewObserver> view_observation_{
      this};
};

// The glass of the floating sidebar card, owned by the strip while it
// floats. It follows the card's size and the theme, which a change of the
// material comes with, and the pages while the card docks into a window of
// glass (GetDockingCardGlass()). As the strip docks it goes, and takes the
// backdrop with it.
class FloatingStripGlass : public views::ViewObserver {
 public:
  explicit FloatingStripGlass(views::View& strip) : strip_(&strip) {
    observations_.AddObservation(&strip);
    // The pages are laid out after the strip, so the part of a docking card
    // over them is known only as they move.
    BrowserView* const browser_view = FindBrowserView(strip);
    if (MultiContentsView* const contents =
            browser_view ? browser_view->multi_contents_view() : nullptr) {
      for (ContentsContainerView* const page :
           contents->contents_container_views()) {
        if (page) {
          observations_.AddObservation(page);
        }
      }
    }
    strip.SetProperty(kGlassSurfaceKey, true);
    // The rows and the tiles repaint with the strip's style
    // (VerticalTabStripRegionView::SetFloatingStyleForLayout()); the field
    // takes its fill again.
    if (IsOnFrostedGlass(strip)) {
      RefreshOnGlassInSoon(strip);
    }
  }
  FloatingStripGlass(const FloatingStripGlass&) = delete;
  FloatingStripGlass& operator=(const FloatingStripGlass&) = delete;
  ~FloatingStripGlass() override {
    // Docked: no backdrop at all. Not as the strip is deleted, which has
    // taken its layer.
    views::View* const strip = strip_.get();
    if (!strip) {
      return;
    }
    const bool was_glass = IsOnFrostedGlass(*strip);
    strip->ClearProperty(kGlassSurfaceKey);
    if (strip->layer()) {
      ApplyFrostedGlassToLayer(*strip->layer(), SkPath(), std::nullopt);
      ui::SetLayerBackdropShift(strip->layer(), 0);
    }
    if (was_glass) {
      RefreshOnGlassInSoon(*strip);
    }
  }

  // Gives the card's layer the backdrop of the window's glass for the card's
  // shape now, or takes it away. What is painted on the card repaints when
  // it starts or stops being glass, as the material changes: it has other
  // fills over glass.
  void Update() {
    views::View* const strip = strip_.get();
    const ui::ColorProvider* const color_provider =
        strip ? strip->GetColorProvider() : nullptr;
    const CustomCornersBackground* const background =
        strip && strip->background()
            ? strip->background()->AsA<CustomCornersBackground>()
            : nullptr;
    if (!color_provider || !background || !strip->layer()) {
      return;
    }
    size_ = strip->size();
    paint_scale_ = GetPaintScaleOverLayerScale(*strip);
    SkPath shape;
    std::optional<GlassLook> look =
        GetGlassLook(*strip, color_provider->GetColor(kColorZeliumSidebar));
    const bool glass = look.has_value();
    docking_ = false;
    if (look) {
      shape = background->GetBackgroundPath();
      if (std::optional<DockingCardGlass> docking =
              GetDockingCardGlass(*strip, shape)) {
        docking_ = true;
        shape = std::move(docking->over_page);
        // Empty bounds would blur all of the layer.
        if (shape.isEmpty()) {
          look.reset();
        }
        strip->SchedulePaint();
      }
      // The blur ends where the painted tint does, or the blurred page shows
      // past the card's edge as a light line (docs/glass.md).
      shape = shape.makeScale(paint_scale_.x(), paint_scale_.y());
    }
    ApplyFrostedGlassToLayer(*strip->layer(), shape, look);
    if (glass != glass_) {
      glass_ = glass;
      RepaintCornersInStrip(*strip);
    }
    UpdateBackdropShift();
  }

  // views::ViewObserver:
  void OnViewBoundsChanged(views::View* observed_view) override {
    // The card moves on every frame of its slide: only a new size, or a
    // position that rounds its painted size another way, gives it a new
    // shape. As it docks the part of it over the pages changes as either
    // moves, and once it no longer docks it takes its whole shape again.
    if ((observed_view == strip_.get() &&
         (observed_view->size() != size_ ||
          GetPaintScaleOverLayerScale(*observed_view) != paint_scale_)) ||
        docking_ || GetGlassWindowForDocking(*strip_)) {
      Update();
    } else {
      UpdateBackdropShift();
    }
  }
  void OnViewThemeChanged(views::View* observed_view) override {
    if (observed_view == strip_.get()) {
      Update();
    }
  }
  void OnViewIsDeleting(views::View* observed_view) override {
    observations_.RemoveObservation(observed_view);
    if (observed_view == strip_.get()) {
      observations_.RemoveAllObservations();
      strip_ = nullptr;
    }
  }

 private:
  // The card's place over the page's edge changes as it slides. A docking
  // card blurs only its part over the pages, which has no room to skip.
  void UpdateBackdropShift() {
    if (strip_ && strip_->layer()) {
      ui::SetLayerBackdropShift(
          strip_->layer(),
          glass_ && !docking_ ? GetBackdropShiftOntoPage(*strip_) : 0);
    }
  }

  raw_ptr<views::View> strip_;
  gfx::Size size_;
  // GetPaintScaleOverLayerScale() of the strip at the last Update().
  gfx::Vector2dF paint_scale_{1.0f, 1.0f};
  // Whether the card's layer has the glass's backdrop.
  bool glass_ = false;
  // Whether its backdrop was the part of it over the pages as it docks.
  bool docking_ = false;
  base::ScopedMultiSourceObservation<views::View, views::ViewObserver>
      observations_{this};
};

namespace {

DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(GlassMaterialWatcher,
                                   kGlassMaterialWatcherKey)
DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(FloatingStripGlass, kFloatingStripGlassKey)

}  // namespace

namespace {

// The menus' query (zelium_menu_glass.h): a menu shown from a browser window,
// or from a dialog or a menu of one, is frosted while that window's profile
// has glass on and the compositor blurs behind the menu, or the window's
// glass is forced (kForceWindowGlassSwitch).
bool MenuWantsGlass(const views::Widget& owner, bool compositor_blurs) {
  if (!compositor_blurs && !base::CommandLine::ForCurrentProcess()->HasSwitch(
                               kForceWindowGlassSwitch)) {
    return false;
  }
  for (const views::Widget* widget = &owner; widget;
       widget = widget->parent()) {
    if (const BrowserView* const browser_view =
            BrowserView::GetBrowserViewForNativeWindow(
                widget->GetNativeWindow())) {
      const GlassMaterialWatcher* const watcher =
          browser_view->GetProperty(kGlassMaterialWatcherKey);
      return watcher && watcher->material().enabled;
    }
  }
  return false;
}

}  // namespace

void WatchGlassMaterial(BrowserView& browser_view) {
  views::SetMenuGlassQuery(&MenuWantsGlass);
  if (!browser_view.GetProperty(kGlassMaterialWatcherKey)) {
    browser_view.SetProperty(
        kGlassMaterialWatcherKey,
        std::make_unique<GlassMaterialWatcher>(browser_view));
  }
}

namespace {

const GlassMaterial* FindGlassMaterial(const views::View& view) {
  const BrowserView* const browser_view = FindBrowserView(view);
  const GlassMaterialWatcher* const watcher =
      browser_view ? browser_view->GetProperty(kGlassMaterialWatcherKey)
                   : nullptr;
  return watcher ? &watcher->material() : nullptr;
}

// The material of the window `view` is in, if what floats over its pages is
// glass.
const GlassMaterial* GetGlassMaterial(const views::View& view) {
  const GlassMaterial* const material = FindGlassMaterial(view);
  return material && material->enabled ? material : nullptr;
}

// The material of the window `view` is in, if the window itself wants to be
// glass. Independent of whether what floats over the pages is.
const GlassMaterial* GetWindowMaterial(const views::View& view) {
  const GlassMaterial* const material = FindGlassMaterial(view);
  return material && material->window ? material : nullptr;
}

}  // namespace

bool WantsWindowGlass(const BrowserView& browser_view) {
  const GlassMaterialWatcher* const watcher =
      browser_view.GetProperty(kGlassMaterialWatcherKey);
  return watcher && watcher->material().window;
}

WindowBlur GetWindowBlur(const BrowserView& browser_view) {
  const GlassMaterialWatcher* const watcher =
      browser_view.GetProperty(kGlassMaterialWatcherKey);
  return watcher ? watcher->material().window_blur : WindowBlur::kStandard;
}

std::optional<GlassLook> GetGlassLook(const views::View& view,
                                      SkColor surface) {
  const GlassMaterial* const material = GetGlassMaterial(view);
  if (!material) {
    return std::nullopt;
  }
  return MakeGlassLook(*material, color_utils::IsDark(surface));
}

std::optional<GlassLook> GetWindowBarGlassLook(const views::View& view,
                                               SkColor surface) {
  const GlassMaterial* const material = GetWindowMaterial(view);
  if (!material) {
    return std::nullopt;
  }
  return MakeGlassLook(*material, color_utils::IsDark(surface));
}

std::optional<GlassLook> GetWindowGlassLook(const views::View& view,
                                            SkColor surface) {
  const GlassMaterial* const material = GetWindowMaterial(view);
  if (!material) {
    return std::nullopt;
  }
  GlassLook look = MakeGlassLook(*material, color_utils::IsDark(surface));
  look.tint_alpha = base::ClampRound<SkAlpha>(
      static_cast<float>(SK_AlphaOPAQUE) * material->window_opacity /
      kMaxGlassWindowOpacity);
  return look;
}

void ApplyFrostedGlassToLayer(ui::Layer& layer,
                              const SkPath& bounds,
                              const std::optional<GlassLook>& look) {
  if (!look) {
    // Solid: a layer that never had glass is left as it is.
    if (layer.background_blur() == 0.0f &&
        ui::GetLayerBackdropSaturation(&layer) == 1.0f) {
      return;
    }
    ui::SetLayerBackdropSaturation(&layer, 1.0f);
    layer.SetBackgroundBlur(0.0f);
    layer.ClearBackdropFilterBounds();
    return;
  }
  layer.SetBackdropFilterQuality(look->quality);
  layer.SetBackdropFilterBounds(bounds);
  ui::SetLayerBackdropSaturation(&layer, look->saturation);
  if (layer.background_blur() != look->blur_sigma) {
    layer.SetBackgroundBlur(look->blur_sigma);
  }
}

std::optional<GlassLook> UpdateFrostedGlass(views::View& view,
                                            const SkPath& shape,
                                            SkColor surface) {
  view.SetProperty(kGlassSurfaceKey, true);
  std::optional<GlassLook> look = GetGlassLook(view, surface);
  if (ui::Layer* const layer = view.layer()) {
    ApplyFrostedGlassToLayer(*layer, shape, look);
  } else {
    look.reset();
  }
  return look;
}

bool IsOnFrostedGlass(const views::View& view) {
  // Worked out from the material and not kept: as the material changes, the
  // views in what is glass take their colours again before it does
  // (View::PropagateThemeChanged()).
  for (const views::View* v = &view; v; v = v->parent()) {
    if (v->GetProperty(kGlassSurfaceKey)) {
      return v->layer() && GetGlassMaterial(*v);
    }
  }
  // Anything else in a window of glass, such as the docked sidebar, lies
  // over the window's glass.
  return IsWindowGlass(view);
}

void MakeGlassDense(GlassLook& look, SkColor surface) {
  constexpr float kDenserLight = 0.13f;
  constexpr float kDenserDark = 0.14f;
  // Some of the page still shows through the heaviest glass.
  constexpr float kMaxTint = 0.92f;
  const float tint =
      static_cast<float>(look.tint_alpha) / SK_AlphaOPAQUE +
      (color_utils::IsDark(surface) ? kDenserDark : kDenserLight);
  look.tint_alpha =
      base::ClampRound<SkAlpha>(std::min(tint, kMaxTint) * SK_AlphaOPAQUE);
}

float GetMutedOpacity(const views::View& view, float opacity) {
  // The share of the fade a muted foreground keeps over glass.
  constexpr float kFadeOnGlass = 0.4f;
  return IsOnFrostedGlass(view) ? 1.0f - (1.0f - opacity) * kFadeOnGlass
                                : opacity;
}

std::optional<SkColor> GetDisabledIconColorOnGlass(const views::View& button,
                                                   SkColor normal) {
  // A disabled button is half its enabled colour: dimmer than a muted
  // foreground (GetMutedOpacity()), and as legible over light glass as over
  // dark.
  constexpr float kDisabledOpacity = 0.5f;
  if (!IsOnFrostedGlass(button)) {
    return std::nullopt;
  }
  return WithAlpha(normal, SkColorGetA(normal) / 255.0f * kDisabledOpacity);
}

void SetOnGlassChanged(views::View& view, base::RepeatingClosure callback) {
  view.SetProperty(kGlassChangedKey,
                   std::make_unique<GlassChangedCallback>(
                       GlassChangedCallback{std::move(callback)}));
}

void PaintFrostedSurface(gfx::Canvas& canvas,
                         const views::SquircleRect& shape,
                         SkColor surface,
                         const GlassLook& look,
                         const SkPath& outer,
                         std::optional<float> rim_radius) {
  PaintGlass(
      canvas, outer,
      [&shape, rim_radius](float inset) -> std::optional<SkPath> {
        views::SquircleRect inner = shape;
        inner.Inset(inset);
        if (inner.rect().IsEmpty()) {
          return std::nullopt;
        }
        if (rim_radius) {
          return views::SquircleRect(inner.rect(), *rim_radius).GetPath();
        }
        return inner.GetPath();
      },
      surface, look, /*single_edge=*/!shape.IsRoundedRect() && !look.outlined);
}

void PaintFrostedSurface(gfx::Canvas& canvas,
                         const SkPath& shape,
                         SkColor surface,
                         const GlassLook& look) {
  SkRRect rrect;
  SkRect rect;
  bool has_rrect = shape.isRRect(&rrect);
  if (!has_rrect && shape.isRect(&rect)) {
    rrect.setRect(rect);
    has_rrect = true;
  }
  PaintGlass(
      canvas, shape,
      [&](float inset) -> std::optional<SkPath> {
        if (!has_rrect) {
          return std::nullopt;
        }
        SkRRect inner;
        rrect.inset(inset, inset, &inner);
        if (inner.isEmpty()) {
          return std::nullopt;
        }
        return SkPath::RRect(inner);
      },
      surface, look, /*single_edge=*/false);
}

SkColor GetGlassRowWash(SkColor surface, bool active, double hover) {
  // The washes of kColorZeliumSidebarHover and kColorZeliumSidebarSelected
  // (zelium_color_mixer.cc).
  constexpr SkAlpha kHoverAlpha = 0x12;
  constexpr SkAlpha kActiveAlphaDark = 0x2B;
  constexpr SkAlpha kActiveAlphaLight = 0xCC;
  const bool dark = color_utils::IsDark(surface);
  if (active) {
    return SkColorSetA(SK_ColorWHITE,
                       dark ? kActiveAlphaDark : kActiveAlphaLight);
  }
  return SkColorSetA(dark ? SK_ColorWHITE : SK_ColorBLACK,
                     base::ClampRound<SkAlpha>(
                         kHoverAlpha * std::clamp(hover, 0.0, 1.0)));
}

SkColor GetGlassFieldWash(SkColor surface, double hover) {
  // design/glass-playground.html: the field is its row hover, white at 35%
  // over light glass and 8% over dark, and its active row under the pointer,
  // 72% and 16%.
  constexpr SkAlpha kNormalAlphaLight = 0x59;
  constexpr SkAlpha kNormalAlphaDark = 0x14;
  constexpr SkAlpha kHoveredAlphaLight = 0xB8;
  constexpr SkAlpha kHoveredAlphaDark = 0x29;
  const bool dark = color_utils::IsDark(surface);
  const float normal = dark ? kNormalAlphaDark : kNormalAlphaLight;
  const float hovered = dark ? kHoveredAlphaDark : kHoveredAlphaLight;
  return SkColorSetA(
      SK_ColorWHITE,
      base::ClampRound<SkAlpha>(std::lerp(
          normal, hovered, static_cast<float>(std::clamp(hover, 0.0, 1.0)))));
}

void UpdateFloatingStripGlass(views::View& strip, bool floating) {
  if (!floating) {
    strip.ClearProperty(kFloatingStripGlassKey);
    return;
  }
  FloatingStripGlass* glass = strip.GetProperty(kFloatingStripGlassKey);
  if (!glass) {
    glass = strip.SetProperty(kFloatingStripGlassKey,
                              std::make_unique<FloatingStripGlass>(strip));
  }
  // The card's corners may have changed with the same size.
  glass->Update();
}

void PaintFloatingCard(gfx::Canvas& canvas,
                       const views::SquircleRect& shape,
                       SkColor surface,
                       const gfx::ShadowValues& shadows,
                       const std::optional<GlassLook>& look) {
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setColor(surface);
  flags.setLooper(gfx::CreateShadowDrawLooper(shadows));
  if (!look) {
    shape.Draw(canvas, flags);
    return;
  }
  // The looper also paints the original. Its opaque fill would bleed
  // through fractional coverage at the edge of the inverse clip. Shadows
  // override the source alpha (kOverrideAlphaFlag), so draw them alone.
  flags.setColor(SK_ColorTRANSPARENT);
  const SkPath path = shape.GetPath();
  {
    // The powerbar's tint replaces the shadow inside the panel.
    std::optional<gfx::ScopedCanvas> clip;
    if (!look->outlined) {
      clip.emplace(&canvas);
      canvas.ClipPath(path, /*do_anti_alias=*/true, SkClipOp::kDifference);
    }
    // Keep Skia's rounded rect fast path for circular corners.
    if (shape.IsRoundedRect()) {
      shape.Draw(canvas, flags);
    } else {
      canvas.DrawPath(path, flags);
    }
  }
  PaintFrostedSurface(canvas, shape, surface, *look, path);
}

std::optional<views::SquircleRect> GetFloatingCardShape(
    const views::View& view,
    const gfx::RectF& rect,
    const gfx::RoundedCornersF& radii) {
  if (!view.GetProperty(kFloatingStripGlassKey)) {
    return std::nullopt;
  }
  return views::SquircleRect(rect, radii);
}

bool PaintFloatingCardOutline(gfx::Canvas& canvas,
                              const views::View& view,
                              const gfx::RectF& rect,
                              const gfx::RoundedCornersF& radii,
                              bool top,
                              bool right,
                              bool bottom,
                              bool left,
                              const cc::PaintFlags& flags) {
  std::optional<views::SquircleRect> shape =
      GetFloatingCardShape(view, rect, radii);
  if (!shape) {
    return false;
  }
  const float width = flags.getStrokeWidth();
  shape->Inset(width / 2);
  gfx::ScopedCanvas scoped_canvas(&canvas);
  // A side without the outline runs on past the window's edge, square.
  if (!top) {
    canvas.ClipRect(gfx::RectF(rect.x(), rect.y(), rect.width(), width),
                    SkClipOp::kDifference);
  }
  if (!right) {
    canvas.ClipRect(
        gfx::RectF(rect.right() - width, rect.y(), width, rect.height()),
        SkClipOp::kDifference);
  }
  if (!bottom) {
    canvas.ClipRect(
        gfx::RectF(rect.x(), rect.bottom() - width, rect.width(), width),
        SkClipOp::kDifference);
  }
  if (!left) {
    canvas.ClipRect(gfx::RectF(rect.x(), rect.y(), width, rect.height()),
                    SkClipOp::kDifference);
  }
  shape->Draw(canvas, flags);
  return true;
}

bool PaintFrostedBackground(gfx::Canvas& canvas,
                            const views::View& view,
                            const SkPath& shape,
                            const gfx::RoundedCornersF& radii) {
  if (!view.GetProperty(kGlassSurfaceKey) || !view.layer()) {
    return false;
  }
  const ui::ColorProvider* const color_provider = view.GetColorProvider();
  if (!color_provider) {
    return false;
  }
  const SkColor surface = color_provider->GetColor(kColorZeliumSidebar);
  const std::optional<GlassLook> look = GetGlassLook(view, surface);
  if (!look) {
    return false;
  }
  // CustomCornersBackground already built this card's path in `shape`.
  if (const std::optional<views::SquircleRect> card = GetFloatingCardShape(
          view, gfx::RectF(view.GetLocalBounds()), radii)) {
    if (const std::optional<DockingCardGlass> docking =
            GetDockingCardGlass(view, shape)) {
      // The tint where the layer blurs the page, and the edges fading out
      // as the card becomes the docked strip.
      cc::PaintFlags tint;
      tint.setAntiAlias(true);
      tint.setColor(SkColorSetA(surface, look->tint_alpha));
      canvas.DrawPath(docking->over_page, tint);
      GlassLook edges = *look;
      edges.tint_alpha = SK_AlphaTRANSPARENT;
      edges.sheen_alpha *= docking->edges;
      edges.rim_alpha *= docking->edges;
      edges.hairline_alpha *= docking->edges;
      PaintFrostedSurface(canvas, *card, surface, edges, shape);
      return true;
    }
    PaintFrostedSurface(canvas, *card, surface, *look, shape);
  } else {
    PaintFrostedSurface(canvas, shape, surface, *look);
  }
  return true;
}

}  // namespace zelium
