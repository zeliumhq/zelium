// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/tabs/essentials/essentials_tile.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iterator>
#include <memory>
#include <numbers>
#include <optional>
#include <vector>

#include "base/functional/bind.h"
#include "base/location.h"
#include "base/memory/raw_ref.h"
#include "base/numerics/safe_conversions.h"
#include "base/strings/string_util.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "cc/paint/paint_canvas.h"
#include "cc/paint/paint_flags.h"
#include "cc/paint/paint_shader.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/layout_constants.h"
#include "chrome/browser/ui/tabs/alert/tab_alert_icon.h"
#include "chrome/browser/ui/tabs/tab_data.h"
#include "chrome/browser/ui/views/frame/zelium/glass_material.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_surface.h"
#include "chrome/browser/ui/views/frame/zelium/tab_rows.h"
#include "chrome/browser/ui/views/tabs/common/split_tab_view.h"
#include "chrome/browser/ui/views/tabs/common/tab_collection_node.h"
#include "chrome/browser/ui/views/tabs/common/tab_view.h"
#include "chrome/browser/ui/views/tabs/essentials/essentials_grid.h"
#include "chrome/browser/ui/views/tabs/essentials/essentials_tab_icon.h"
#include "chrome/browser/ui/views/tabs/shared/tab_strip_types.h"
#include "chrome/browser/ui/views/tabs/tab/alert_indicator_button.h"
#include "chrome/browser/ui/views/tabs/tab/tab_icon.h"
#include "chrome/browser/ui/views/tabs/tab_style_views.h"
#include "chrome/browser/ui/views/tabs/zelium/hooks/tab_view_hooks.h"
#include "components/tabs/public/tab_alert.h"
#include "components/tabs/public/tab_interface.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "third_party/skia/include/core/SkColor.h"
#include "third_party/skia/include/core/SkPath.h"
#include "third_party/skia/include/core/SkRect.h"
#include "ui/views/view_tracker.h"
#include "third_party/skia/include/core/SkTileMode.h"
#include "ui/base/class_property.h"
#include "ui/base/models/image_model.h"
#include "ui/color/color_provider.h"
#include "ui/compositor/layer.h"
#include "ui/events/event.h"
#include "ui/events/event_constants.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/rounded_corners_f.h"
#include "ui/gfx/geometry/rrect_f.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/gfx/image/image_skia_rep.h"
#include "ui/gfx/paint_vector_icon.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/views/cascading_property.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/layout/proposed_layout.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"
#include "ui/views/zelium_squircle.h"

namespace zelium {

namespace {

// Zen's fill of an Essentials tile, flat with no edge and no highlight:
// black at 8% in light themes and white at 12.5% in dark ones (measured on a
// screenshot of Zen), and 7% more under the pointer, as a tab row's wash.
// See docs/tab-rows.md.
constexpr float kTileAlphaLight = 0.08f;
constexpr float kTileAlphaDark = 0.125f;
constexpr float kTileHoverAlpha = 0.07f;

// The tiles with the depth effect (kTabDepthPref), Lumen's fills. Alphas
// apply to the tab foreground color (fg) or, for the light plate, to the
// active tab color (card), as in design/essentials-mockup.html.
// The hibernated well: a hairline, and a wash on hover.
constexpr float kWellHairlineAlphaLight = 0.11f;
constexpr float kWellHairlineAlphaDark = 0.12f;
constexpr float kWellHoverAlphaLight = 0.045f;
constexpr float kWellHoverAlphaDark = 0.06f;
// The loaded plate: card at 55% in light themes, fg at 8.5% in dark ones,
// brighter on hover. Its edge is a faint dark line in light themes and a top
// highlight in dark ones.
constexpr float kPlateAlphaLight = 0.55f;
constexpr float kPlateHoverAlphaLight = 0.68f;
constexpr float kPlateAlphaDark = 0.085f;
constexpr float kPlateHoverAlphaDark = 0.13f;
constexpr float kPlateEdgeAlphaLight = 0.04f;
constexpr float kPlateHighlightAlphaDark = 0.07f;
constexpr float kHairlineWidth = 1.0f;

// The active tile with a colourful favicon, as Zen draws it: the favicon's
// colour shows as a rim around a fill inset by kTintRimWidth, which lets 15%
// of it through. Zen's fill is (68, 64, 64) at 85% in dark themes and white
// at 85% in light ones. See docs/tab-rows.md.
constexpr float kTintRimWidth = 2.0f;
constexpr float kTintRimAlpha = 0.9f;
constexpr SkColor kTintFillDark = SkColorSetARGB(0xD9, 0x44, 0x40, 0x40);
constexpr SkColor kTintFillLight = SkColorSetARGB(0xD9, 0xFF, 0xFF, 0xFF);

// Hibernated favicons stay legible: after a restart most tiles are asleep.
constexpr float kHibernatedIconOpacity = 0.70f;
constexpr float kHibernatedIconHoverOpacity = 0.75f;
constexpr float kHibernatedIconSaturation = 0.60f;

// Whether the tile is to look asleep: its tab isn't loaded, and the user
// hasn't turned "Dim unloaded Essentials" off. With that off such a tile is
// painted as a loaded one in full, plate and all, not its icon alone: the
// user said of the first version, which kept the empty well, that it "doesn't
// draw the background they have when loaded" (2026-12-10).
bool ShowsHibernated(const TabView& tab_view) {
  return tab_view.data().should_dim_favicon &&
         zelium::DimsUnloadedEssentials(tab_view);
}

// A mostly dark, monochrome favicon gets a light plate in dark themes.
constexpr int kDarkIconPlateSize = 20;
constexpr float kDarkIconPlateRadius = 5.0f;
constexpr SkColor kDarkIconPlateColor = SkColorSetRGB(0xEC, 0xEC, 0xF0);
constexpr float kDarkIconMaxLuminance = 0.1f;
constexpr float kMonochromeMaxChroma = 0.1f;
// Pixels at least this colorful give the favicon its tint.
constexpr float kTintMinChroma = 0.25f;

// The attention dot in the top trailing corner.
constexpr float kAttentionDotRadius = 3.0f;
constexpr int kAttentionDotInset = 6;

// The alert glyph under the favicon, which moves up to make room.
constexpr int kGlyphSize = 10;
constexpr int kGlyphBottomInset = 5;
constexpr int kIconLift = 4;

// The equalizer of a tile playing audio: three bars between their rest and
// middle heights, as the mockup's CSS animation.
struct EqualizerBar {
  float rest_height;
  float middle_height;
  double period_seconds;
};
constexpr EqualizerBar kEqualizerBars[] = {
    {5.0f, 3.0f, 0.9}, {8.0f, 4.0f, 1.1}, {4.0f, 7.0f, 0.8}};
constexpr float kEqualizerBarWidth = 2.0f;
constexpr float kEqualizerBarGap = 2.0f;
constexpr float kEqualizerWidth =
    3 * kEqualizerBarWidth + 2 * kEqualizerBarGap;
static_assert(std::size(kEqualizerBars) == 3);
constexpr float kEqualizerAlpha = 0.72f;
constexpr base::TimeDelta kEqualizerFrameInterval = base::Milliseconds(66);

SkColor WithAlpha(SkColor color, float alpha) {
  return SkColorSetA(color,
                     base::ClampRound<SkAlpha>(std::clamp(alpha, 0.0f, 1.0f) *
                                               SK_AlphaOPAQUE));
}

int GetTileCornerRadius(const views::View& view, bool collapsed) {
  return collapsed
             ? GetLayoutConstant(LayoutConstant::kVerticalTabCornerRadius)
             : GetEssentialTileExpandedCornerRadius(view);
}

// The outline of `shape` with its corners as the corner style draws them
// (docs/squircles.md), moved in by `inset` on every side and concentric with
// it.
SkPath GetPath(const gfx::RRectF& shape, float inset = 0.0f) {
  views::SquircleRect squircle(shape);
  squircle.Inset(inset);
  return squircle.GetPath();
}

template <typename T>
T* FindChild(views::View& parent) {
  for (views::View* child : parent.children()) {
    if (auto* view = views::AsViewClass<T>(child)) {
      return view;
    }
  }
  return nullptr;
}

enum class TileGlyph { kNone, kEqualizer, kAlertIcon };

TileGlyph GetTileGlyph(const tabs::TabData& data) {
  if (!data.alert_state) {
    return TileGlyph::kNone;
  }
  const tabs::TabAlert alert = *data.alert_state;
  if (alert == tabs::TabAlert::kAudioPlaying) {
    return TileGlyph::kEqualizer;
  }
  // Glic and AI Mode show their own underline, as in tab rows.
  if (alert == tabs::TabAlert::kNone ||
      alert == tabs::TabAlert::kGlicAccessing ||
      alert == tabs::TabAlert::kGlicSharing ||
      alert == tabs::TabAlert::kAiModeSharing) {
    return TileGlyph::kNone;
  }
  return TileGlyph::kAlertIcon;
}

// Where the alert glyph of a tile goes, in its mirrored coordinates.
gfx::Rect GetGlyphBounds(const views::View& tab_view) {
  return tab_view.GetMirroredRect(
      gfx::Rect((tab_view.width() - kGlyphSize) / 2,
                tab_view.height() - kGlyphBottomInset - kGlyphSize, kGlyphSize,
                kGlyphSize));
}

// What a favicon looks like, for the dark icon plate and the active glow.
struct FaviconLook {
  bool dark_monochrome = false;
  std::optional<SkColor> tint;
};

FaviconLook AnalyzeFavicon(const gfx::ImageSkia& image) {
  FaviconLook look;
  if (image.isNull()) {
    return look;
  }
  const SkBitmap& bitmap = image.GetRepresentation(1.0f).GetBitmap();
  if (bitmap.drawsNothing()) {
    return look;
  }

  int opaque_pixels = 0;
  int tint_pixels = 0;
  float luminance_sum = 0;
  float chroma_sum = 0;
  int tint_red = 0;
  int tint_green = 0;
  int tint_blue = 0;
  for (int y = 0; y < bitmap.height(); ++y) {
    for (int x = 0; x < bitmap.width(); ++x) {
      const SkColor color = bitmap.getColor(x, y);
      if (SkColorGetA(color) < SK_AlphaOPAQUE / 2) {
        continue;
      }
      ++opaque_pixels;
      const int red = SkColorGetR(color);
      const int green = SkColorGetG(color);
      const int blue = SkColorGetB(color);
      luminance_sum +=
          color_utils::GetRelativeLuminance(SkColorSetRGB(red, green, blue));
      const float chroma = (std::max({red, green, blue}) -
                            std::min({red, green, blue})) /
                           255.0f;
      chroma_sum += chroma;
      if (chroma >= kTintMinChroma) {
        ++tint_pixels;
        tint_red += red;
        tint_green += green;
        tint_blue += blue;
      }
    }
  }

  // Ignore nearly empty bitmaps.
  if (opaque_pixels == 0 ||
      opaque_pixels * 10 < bitmap.width() * bitmap.height()) {
    return look;
  }
  look.dark_monochrome =
      chroma_sum / opaque_pixels < kMonochromeMaxChroma &&
      luminance_sum / opaque_pixels < kDarkIconMaxLuminance;
  // Only a favicon with a fair share of color tints the glow; a gray one
  // would make it muddy.
  if (tint_pixels * 4 >= opaque_pixels) {
    look.tint = SkColorSetRGB(tint_red / tint_pixels, tint_green / tint_pixels,
                              tint_blue / tint_pixels);
  }
  return look;
}

// The state of one tile that outlives a paint: its collapse state, the
// equalizer animation, and what its favicon looks like. Owned by the TabView.
class EssentialTileController {
 public:
  explicit EssentialTileController(TabView& tab_view) : tab_view_(tab_view) {}
  EssentialTileController(const EssentialTileController&) = delete;
  EssentialTileController& operator=(const EssentialTileController&) = delete;
  ~EssentialTileController() = default;

  bool collapsed() const { return collapsed_; }

  void Update(TabIcon& icon, bool collapsed) {
    collapsed_ = collapsed;
    TabView& tab_view = *tab_view_;
    if (!tab_view.pinned()) {
      SetEssentialIconTreatment(icon, std::nullopt);
      equalizer_timer_.Stop();
      return;
    }

    EssentialIconTreatment treatment;
    if (ShowsHibernated(tab_view)) {
      treatment.opacity = tab_view.IsHovering() ? kHibernatedIconHoverOpacity
                                                : kHibernatedIconOpacity;
      treatment.saturation = kHibernatedIconSaturation;
    }
    // The icon-only strip keeps the favicon's own indicator: a corner dot
    // would cover the favicon of its small tiles.
    treatment.hide_attention_indicator = !collapsed;
    SetEssentialIconTreatment(icon, treatment);

    const bool animate_equalizer =
        GetTileGlyph(tab_view.data()) == TileGlyph::kEqualizer &&
        gfx::Animation::ShouldRenderRichAnimation();
    if (!animate_equalizer) {
      equalizer_timer_.Stop();
    } else if (!equalizer_timer_.IsRunning()) {
      equalizer_start_ = base::TimeTicks::Now();
      equalizer_timer_.Start(FROM_HERE, kEqualizerFrameInterval, this,
                             &EssentialTileController::OnEqualizerFrame);
    }

    // The fill and badges depend on all of the above.
    tab_view.SchedulePaint();
  }

  // Returns how long the equalizer has been animating, or nullopt if it
  // stands still.
  std::optional<base::TimeDelta> GetEqualizerTime() const {
    if (!equalizer_timer_.IsRunning()) {
      return std::nullopt;
    }
    return base::TimeTicks::Now() - equalizer_start_;
  }

  // Analyzes the favicon once per change of favicon or theme.
  const FaviconLook& GetFaviconLook(const ui::ColorProvider& color_provider,
                                    bool dark) {
    const ui::ImageModel& favicon = tab_view_->data().favicon;
    if (!favicon_look_ || favicon != analyzed_favicon_ ||
        dark != analyzed_dark_) {
      analyzed_favicon_ = favicon;
      analyzed_dark_ = dark;
      favicon_look_ = AnalyzeFavicon(favicon.Rasterize(&color_provider));
    }
    return *favicon_look_;
  }

 private:
  void OnEqualizerFrame() {
    if (!collapsed_ && tab_view_->IsDrawn()) {
      tab_view_->SchedulePaintInRect(GetGlyphBounds(*tab_view_));
    }
  }

  const raw_ref<TabView> tab_view_;
  bool collapsed_ = false;
  base::RepeatingTimer equalizer_timer_;
  base::TimeTicks equalizer_start_;
  ui::ImageModel analyzed_favicon_;
  bool analyzed_dark_ = false;
  std::optional<FaviconLook> favicon_look_;
};

}  // namespace

}  // namespace zelium

DEFINE_UI_CLASS_PROPERTY_TYPE(zelium::EssentialTileController*)

namespace zelium {

namespace {

DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(EssentialTileController,
                                   kEssentialTileControllerKey)

EssentialTileController* GetTileController(const TabView& tab_view) {
  return tab_view.GetProperty(kEssentialTileControllerKey);
}

bool IsEssentialTile(const TabView& tab_view) {
  return tab_view.pinned() && GetTileController(tab_view);
}

bool IsFrameActive(const views::View& view) {
  const views::Widget* const widget = view.GetWidget();
  return !widget || widget->ShouldPaintAsActive();
}

struct TileColors {
  SkColor foreground;
  // What the tiles stand on, which their fills are painted over opaque.
  SkColor surface;
  // The active tab's background, the card of a compact light plate.
  SkColor card;
  bool dark;
  // The tiles stand on frosted glass, whose colour is `surface` only as a
  // tint (glass_material.h): their fills stay translucent.
  bool glass;
};

TileColors GetTileColors(const views::View& view,
                         const ui::ColorProvider& color_provider) {
  const bool frame_active = IsFrameActive(view);
  const SkColor foreground = color_provider.GetColor(
      frame_active ? kColorTabForegroundInactiveFrameActive
                   : kColorTabForegroundInactiveFrameInactive);
  // On the sidebar surface the cards are lighter than the active tab colour.
  const SkColor card = color_provider.GetColor(
      UsesSidebarSurface(view)
          ? kColorZeliumSidebarCard
          : frame_active ? kColorTabBackgroundActiveFrameActive
                         : kColorTabBackgroundActiveFrameInactive);
  // Light text means a dark theme.
  return {foreground, color_provider.GetColor(kColorZeliumSidebar), card,
          !color_utils::IsDark(foreground), zelium::IsOnFrostedGlass(view)};
}

// A tile's fill `wash` over what it stands on: opaque over the surface, so
// that a tile dragged over another hides it; as it is over glass, which an
// opaque fill would cover with the surface's colour.
SkColor OverSurface(SkColor wash, const TileColors& colors) {
  return colors.glass ? wash
                      : color_utils::GetResultingPaintColor(wash,
                                                            colors.surface);
}

float GetHoverValue(const TabView& tab_view) {
  return static_cast<float>(tab_view.tab_styling()->GetHoverAnimationValue());
}

// Paints an inactive tile: an outlined well while hibernated, a plate while
// loaded.
void PaintWellOrPlate(gfx::Canvas* canvas,
                      const gfx::RRectF& shape,
                      const SkPath& fill,
                      bool hibernated,
                      float hover,
                      const TileColors& colors) {
  cc::PaintFlags fill_flags;
  fill_flags.setAntiAlias(true);
  // The tile mask supplies the outside edge for a single tile. Cut
  // only the inside out of the fill so the mask is applied just once.
  const auto paint_edge = [&](SkColor color) {
    gfx::ScopedCanvas scoped_canvas(canvas);
    canvas->ClipPath(GetPath(shape, kHairlineWidth), true,
                     SkClipOp::kDifference);
    cc::PaintFlags edge;
    edge.setAntiAlias(true);
    edge.setColor(color);
    canvas->DrawPath(fill, edge);
  };

  if (hibernated) {
    // The well is the surface, filled so that a tile dragged over another
    // hides it.
    fill_flags.setColor(OverSurface(
        WithAlpha(colors.foreground,
                  hover * (colors.dark ? kWellHoverAlphaDark
                                       : kWellHoverAlphaLight)),
        colors));
    canvas->DrawPath(fill, fill_flags);
    paint_edge(WithAlpha(colors.foreground, colors.dark ? kWellHairlineAlphaDark
                                                       : kWellHairlineAlphaLight));
    return;
  }

  if (colors.dark) {
    fill_flags.setColor(OverSurface(
        WithAlpha(colors.foreground,
                  std::lerp(kPlateAlphaDark, kPlateHoverAlphaDark, hover)),
        colors));
    canvas->DrawPath(fill, fill_flags);

    // A highlight along the top edge: the plate minus itself moved down.
    gfx::ScopedCanvas scoped_canvas(canvas);
    gfx::RRectF below = shape;
    below.Offset(0, kHairlineWidth);
    canvas->ClipPath(GetPath(below), true, SkClipOp::kDifference);
    cc::PaintFlags highlight_flags;
    highlight_flags.setAntiAlias(true);
    highlight_flags.setColor(
        WithAlpha(SK_ColorWHITE, kPlateHighlightAlphaDark));
    canvas->DrawPath(fill, highlight_flags);
    return;
  }

  fill_flags.setColor(OverSurface(
      WithAlpha(colors.card,
                std::lerp(kPlateAlphaLight, kPlateHoverAlphaLight, hover)),
      colors));
  canvas->DrawPath(fill, fill_flags);
  paint_edge(WithAlpha(SK_ColorBLACK, kPlateEdgeAlphaLight));
}

// Paints an inactive tile. Flat, loaded or not, its favicon says whether it
// is asleep. With the depth effect it is Lumen's well or plate.
void PaintTileFill(gfx::Canvas* canvas,
                   const gfx::RRectF& shape,
                   const SkPath& fill,
                   bool hibernated,
                   float hover,
                   const TileColors& colors) {
  if (!UsesFlatTabRows()) {
    PaintWellOrPlate(canvas, shape, fill, hibernated, hover, colors);
    return;
  }
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setColor(OverSurface(
      WithAlpha(colors.dark ? SK_ColorWHITE : SK_ColorBLACK,
                (colors.dark ? kTileAlphaDark : kTileAlphaLight) +
                    hover * kTileHoverAlpha),
      colors));
  canvas->DrawPath(fill, flags);
}

// Paints the active tile tinted by its favicon's colour `tint`, as Zen does.
// The fill's corners are the tile's less the rim, so the two are concentric.
void PaintTintedActiveTile(gfx::Canvas* canvas,
                           const gfx::RRectF& shape,
                           const SkPath& fill,
                           SkColor tint,
                           const TileColors& colors) {
  const bool dark = colors.dark;
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setColor(OverSurface(WithAlpha(tint, kTintRimAlpha), colors));
  canvas->DrawPath(fill, flags);
  flags.setColor(dark ? kTintFillDark : kTintFillLight);
  canvas->DrawPath(GetPath(shape, kTintRimWidth), flags);
}

// Paints a light plate behind a mostly dark, monochrome favicon in a dark
// theme, where it would otherwise vanish.
void PaintDarkIconPlate(TabView& tab_view,
                        gfx::Canvas* canvas,
                        const ui::ColorProvider& color_provider,
                        const TileColors& colors) {
  const tabs::TabData& data = tab_view.data();
  // Themed favicons already follow the theme.
  if (!colors.dark || data.should_themify_favicon ||
      data.is_monochrome_favicon) {
    return;
  }
  const TabIcon* const icon = FindChild<TabIcon>(tab_view);
  if (!icon || !icon->GetVisible() ||
      !GetTileController(tab_view)
           ->GetFaviconLook(color_provider, colors.dark)
           .dark_monochrome) {
    return;
  }
  const gfx::PointF center =
      gfx::RectF(icon->GetMirroredBounds()).CenterPoint();
  const gfx::RectF plate(center.x() - kDarkIconPlateSize / 2.0f,
                         center.y() - kDarkIconPlateSize / 2.0f,
                         kDarkIconPlateSize, kDarkIconPlateSize);
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  // A hibernated tile's plate fades with its favicon.
  flags.setColor(WithAlpha(
      kDarkIconPlateColor,
      ShowsHibernated(tab_view) ? kHibernatedIconOpacity : 1.0f));
  canvas->DrawRoundRect(plate, kDarkIconPlateRadius, flags);
}

bool HasAttention(const TabView& tab_view) {
  const tabs::TabData& data = tab_view.data();
  return data.needs_attention || data.blocked ||
         TitleHasUnreadCount(data.title);
}

void PaintEqualizer(gfx::Canvas* canvas,
                    const gfx::Rect& bounds,
                    SkColor color,
                    std::optional<base::TimeDelta> time) {
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setColor(color);
  float x = bounds.x() + (bounds.width() - kEqualizerWidth) / 2;
  for (const EqualizerBar& bar : kEqualizerBars) {
    float height = bar.rest_height;
    if (time) {
      // Eases from rest to middle and back, like CSS ease-in-out keyframes.
      const double phase =
          std::fmod(time->InSecondsF(), bar.period_seconds) /
          bar.period_seconds;
      const double wave = (1 - std::cos(2 * std::numbers::pi * phase)) / 2;
      height = std::lerp(bar.rest_height, bar.middle_height,
                         static_cast<float>(wave));
    }
    canvas->DrawRoundRect(
        gfx::RectF(x, bounds.bottom() - height, kEqualizerBarWidth, height),
        kEqualizerBarWidth / 2, flags);
    x += kEqualizerBarWidth + kEqualizerBarGap;
  }
}

// Returns the tiles of the grid that `tab_view` is in, splits taken apart.
std::vector<TabView*> GetGridTiles(TabView& tab_view, views::View*& grid) {
  grid = tab_view.parent();
  if (grid && views::IsViewClass<SplitTabView>(grid)) {
    grid = grid->parent();
  }
  std::vector<TabView*> tiles;
  if (!grid) {
    return tiles;
  }
  for (views::View* child : grid->children()) {
    if (auto* tile = views::AsViewClass<TabView>(child)) {
      tiles.push_back(tile);
    } else if (views::IsViewClass<SplitTabView>(child)) {
      for (views::View* split_child : child->children()) {
        if (auto* split_tile = views::AsViewClass<TabView>(split_child)) {
          tiles.push_back(split_tile);
        }
      }
    }
  }
  return tiles;
}

}  // namespace

int GetEssentialTileHeight(bool collapsed) {
  return collapsed ? GetLayoutConstant(LayoutConstant::kVerticalTabPinnedHeight)
                   : GetEssentialTileExpandedHeight();
}

std::optional<int> GetEssentialTileCornerRadius(const views::View& tab_view) {
  const auto* const tile = views::AsViewClass<TabView>(&tab_view);
  if (!tile || !IsEssentialTile(*tile)) {
    return std::nullopt;
  }
  return GetTileCornerRadius(tab_view, GetTileController(*tile)->collapsed());
}

int GetEssentialTileRadiusDelta(const views::View& tab_view) {
  const std::optional<int> radius = GetEssentialTileCornerRadius(tab_view);
  // A tighter Compact row must also fit inside the layer's circular clip.
  const int standard =
      GetLayoutConstant(LayoutConstant::kVerticalTabCornerRadius);
  return radius.value_or(std::min(standard, GetVerticalTabRowCornerRadius())) -
         standard;
}

void UpdateEssentialTile(TabView& tab_view, TabIcon& icon, bool collapsed) {
  EssentialTileController* controller = GetTileController(tab_view);
  if (!controller) {
    const TabCollectionNode* const node = tab_view.collection_node();
    if (!tab_view.pinned() || !node ||
        node->orientation() != TabStripOrientation::kVertical) {
      return;
    }
    controller = tab_view.SetProperty(
        kEssentialTileControllerKey,
        std::make_unique<EssentialTileController>(tab_view));
  }
  controller->Update(icon, collapsed);
}

void LayOutEssentialTile(const TabView& tab_view,
                         bool collapsed,
                         views::ProposedLayout& layout) {
  if (collapsed || !IsEssentialTile(tab_view)) {
    return;
  }
  const int lift =
      GetTileGlyph(tab_view.data()) != TileGlyph::kNone ? kIconLift : 0;
  for (views::ChildLayout& child_layout : layout.child_layouts) {
    const views::View* const child = child_layout.child_view;
    if (views::IsViewClass<AlertIndicatorButton>(child)) {
      // Its glyph is painted under the favicon instead.
      child_layout.visible = false;
    } else if (views::IsViewClass<TabIcon>(child)) {
      const gfx::Size size = child->GetPreferredSize();
      child_layout.visible = true;
      child_layout.bounds = gfx::Rect(
          (layout.host_size.width() - size.width()) / 2,
          (layout.host_size.height() - size.height()) / 2 - lift, size.width(),
          size.height());
    }
  }
}

bool PaintEssentialTile(TabView& tab_view, gfx::Canvas* canvas) {
  // Every row paints through here, and its colors take several prefs to find.
  if (!IsEssentialTile(tab_view)) {
    return false;
  }
  const ui::ColorProvider* const color_provider = tab_view.GetColorProvider();
  if (!color_provider) {
    return false;
  }
  EssentialTileController& controller = *GetTileController(tab_view);
  const TileColors colors = GetTileColors(tab_view, *color_provider);

  // The tiles of a split share the fill that SplitTabView paints.
  if (!tab_view.split()) {
    const gfx::RRectF shape(
        gfx::RectF(tab_view.GetLocalBounds()),
        GetTileCornerRadius(tab_view, controller.collapsed()));
    // A change of radius can leave the bounds unchanged. Replace the old
    // mask after this paint, once the compositor is done with its layers.
    const SkPath clip = GetPath(shape);
    const bool masked = tab_view.clip_path() == clip;
    if (!masked) {
      base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE,
          base::BindOnce(
              [](std::unique_ptr<views::ViewTracker> tracker) {
                views::View* const view = tracker->view();
                if (!view) {
                  return;
                }
                // The strip may have moved again since paint. Use the
                // current radius for both the mask and the layer clip.
                const std::optional<int> radius =
                    GetEssentialTileCornerRadius(*view);
                if (!radius) {
                  return;
                }
                const gfx::RectF bounds(view->GetLocalBounds());
                view->SetClipPath(
                    views::SquircleRect(bounds, *radius).GetPath());
                if (ui::Layer* layer = view->layer()) {
                  layer->SetRoundedCornerRadius(gfx::RoundedCornersF(
                      views::SquircleRect::GetEnclosingCircularRadius(
                          *radius, bounds.size())));
                }
                view->SchedulePaint();
              },
              std::make_unique<views::ViewTracker>(&tab_view)));
    }
    // Drawing the same antialiased edge under its mask squares the
    // coverage. Paint to the bounds once the mask matches the tile.
    const SkPath fill = masked ? SkPath::Rect(clip.getBounds()) : clip;
    const tabs::TabInterface* const tab = tab_view.GetTabInterface();
    if (tab_view.IsActive() || (tab && tab->IsSelected())) {
      // The active tile tinted by its favicon, else the same fill as the
      // active (or selected) tab row.
      const std::optional<SkColor> tint =
          tab_view.IsActive() && UsesFlatTabRows()
              ? controller.GetFaviconLook(*color_provider, colors.dark).tint
              : std::nullopt;
      if (zelium::UsesSidebarSurface(tab_view) && tint) {
        PaintTintedActiveTile(canvas, shape, fill, *tint, colors);
      } else if (zelium::UsesSidebarSurface(tab_view)) {
        zelium::PaintSidebarCard(canvas, shape, *color_provider,
                                 tab_view.IsActive()
                                     ? zelium::SidebarRowState::kActive
                                     : zelium::SidebarRowState::kSelected,
                                 /*hover=*/0.0, colors.glass);
      } else {
        tab_view.tab_styling()->PaintTab(canvas);
      }
    } else {
      PaintTileFill(canvas, shape, fill, ShowsHibernated(tab_view),
                    GetHoverValue(tab_view), colors);
    }
  }

  PaintDarkIconPlate(tab_view, canvas, *color_provider, colors);
  return true;
}

void PaintEssentialTileBadges(TabView& tab_view, gfx::Canvas* canvas) {
  if (!IsEssentialTile(tab_view)) {
    return;
  }
  const ui::ColorProvider* const color_provider = tab_view.GetColorProvider();
  if (!color_provider) {
    return;
  }
  const EssentialTileController& controller = *GetTileController(tab_view);
  // The icon-only strip keeps the favicon's attention indicator and Helium's
  // alert indicator in place of the favicon.
  if (controller.collapsed()) {
    return;
  }

  if (!tab_view.IsActive() && HasAttention(tab_view)) {
    const gfx::Rect dot_bounds = tab_view.GetMirroredRect(gfx::Rect(
        tab_view.width() - kAttentionDotInset - 2 * kAttentionDotRadius,
        kAttentionDotInset, 2 * kAttentionDotRadius, 2 * kAttentionDotRadius));
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(views::GetCascadingAccentColor(&tab_view));
    canvas->DrawCircle(gfx::RectF(dot_bounds).CenterPoint(),
                       kAttentionDotRadius, flags);
  }

  const tabs::TabData& data = tab_view.data();
  const TileGlyph glyph = GetTileGlyph(data);
  if (glyph == TileGlyph::kNone) {
    return;
  }
  const gfx::Rect glyph_bounds = GetGlyphBounds(tab_view);
  if (glyph == TileGlyph::kEqualizer) {
    PaintEqualizer(
        canvas, glyph_bounds,
        WithAlpha(GetTileColors(tab_view, *color_provider).foreground,
                  kEqualizerAlpha),
        controller.GetEqualizerTime());
    return;
  }
  // Muted audio, capture (which wins over audio) and device alerts.
  const tabs::TabAlert alert = *data.alert_state;
  const SkColor color = color_provider->GetColor(tabs::GetAlertIndicatorColor(
      alert, tab_view.IsActive(), IsFrameActive(tab_view)));
  gfx::ScopedCanvas scoped_canvas(canvas);
  canvas->Translate(glyph_bounds.OffsetFromOrigin());
  gfx::PaintVectorIcon(canvas, tabs::GetAlertIcon(alert), kGlyphSize, color);
}

bool PaintEssentialSplitTile(SplitTabView& split_view, gfx::Canvas* canvas) {
  std::vector<TabView*> tiles;
  for (views::View* child : split_view.children()) {
    if (auto* tile = views::AsViewClass<TabView>(child)) {
      tiles.push_back(tile);
    }
  }
  const ui::ColorProvider* const color_provider = split_view.GetColorProvider();
  if (tiles.empty() || !IsEssentialTile(*tiles.front()) || !color_provider) {
    return false;
  }

  const gfx::RRectF shape(
      gfx::RectF(split_view.GetContentsBounds()),
      GetTileCornerRadius(split_view,
                          GetTileController(*tiles.front())->collapsed()));

  // The card of the active tile, or of a selected one.
  TabView* card_tile = nullptr;
  bool hibernated = true;
  for (TabView* tile : tiles) {
    hibernated = hibernated && ShowsHibernated(*tile);
    const tabs::TabInterface* const tab = tile->GetTabInterface();
    if (tile->IsActive() || (!card_tile && tab && tab->IsSelected())) {
      card_tile = tile;
    }
  }
  if (card_tile) {
    if (zelium::UsesSidebarSurface(split_view)) {
      // A split has no clip of its own. A single tile's cuts the compact
      // card's shadow off.
      gfx::ScopedCanvas scoped_canvas(canvas);
      canvas->ClipPath(GetPath(shape), true);
      zelium::PaintSidebarCard(canvas, shape, *color_provider,
                               card_tile->IsActive()
                                   ? zelium::SidebarRowState::kActive
                                   : zelium::SidebarRowState::kSelected,
                               /*hover=*/0.0,
                               zelium::IsOnFrostedGlass(split_view));
    } else if (const std::optional<SkColor> color =
                   card_tile->GetBackgroundColor()) {
      cc::PaintFlags flags;
      flags.setAntiAlias(true);
      flags.setColor(*color);
      canvas->DrawPath(GetPath(shape), flags);
    }
    return true;
  }

  // Hover is tracked by the split for both of its tiles.
  PaintTileFill(canvas, shape, GetPath(shape), hibernated,
                GetHoverValue(*tiles.front()),
                GetTileColors(split_view, *color_provider));
  return true;
}

bool HandleEssentialTileKey(TabView& tab_view, const ui::KeyEvent& event) {
  constexpr int kModifiers = ui::EF_SHIFT_DOWN | ui::EF_CONTROL_DOWN |
                             ui::EF_ALT_DOWN | ui::EF_COMMAND_DOWN;
  const bool up = event.key_code() == ui::VKEY_UP;
  if ((!up && event.key_code() != ui::VKEY_DOWN) ||
      (event.flags() & kModifiers) || !IsEssentialTile(tab_view)) {
    return false;
  }
  views::FocusManager* const focus_manager = tab_view.GetFocusManager();
  views::View* grid = nullptr;
  const std::vector<TabView*> tiles = GetGridTiles(tab_view, grid);
  if (!focus_manager || !grid) {
    return false;
  }

  // The nearest row in that direction, and in it the tile whose center is
  // closest to this one's: Up and Down move by a column.
  const gfx::Rect from = views::View::ConvertRectToTarget(
      &tab_view, grid, tab_view.GetLocalBounds());
  TabView* target = nullptr;
  int target_row_distance = 0;
  int target_column_distance = 0;
  for (TabView* tile : tiles) {
    if (tile == &tab_view || !tile->GetVisible() || tile->IsClosing()) {
      continue;
    }
    const gfx::Rect bounds =
        views::View::ConvertRectToTarget(tile, grid, tile->GetLocalBounds());
    const int row_distance =
        up ? from.y() - bounds.bottom() : bounds.y() - from.bottom();
    if (row_distance < 0) {
      continue;
    }
    const int column_distance =
        std::abs(bounds.CenterPoint().x() - from.CenterPoint().x());
    if (!target || row_distance < target_row_distance ||
        (row_distance == target_row_distance &&
         column_distance < target_column_distance)) {
      target = tile;
      target_row_distance = row_distance;
      target_column_distance = column_distance;
    }
  }
  if (!target) {
    return false;
  }
  focus_manager->SetFocusedViewWithReason(
      target, views::FocusManager::FocusChangeReason::kFocusTraversal);
  return true;
}

bool TitleHasUnreadCount(std::u16string_view title) {
  // Thousands separators: Latin, Swiss and the spaces some locales use.
  constexpr std::u16string_view kSeparators = u",.' \u00A0\u202F\u2009";
  constexpr size_t kGroupDigits = 3;

  if (title.empty() || title.front() != u'(') {
    return false;
  }
  size_t i = 1;
  bool nonzero = false;
  const auto read_digits = [&] {
    const size_t start = i;
    while (i < title.size() && base::IsAsciiDigit(title[i])) {
      nonzero = nonzero || title[i] != u'0';
      ++i;
    }
    return i - start;
  };

  const size_t first_group = read_digits();
  if (first_group == 0) {
    return false;
  }
  std::optional<char16_t> separator;
  while (i < title.size() && kSeparators.find(title[i]) != kSeparators.npos) {
    // All groups use the same separator, and the first has at most three
    // digits, so "(1,234.567)" isn't a count.
    if (separator ? title[i] != *separator : first_group > kGroupDigits) {
      return false;
    }
    separator = title[i];
    ++i;
    if (read_digits() != kGroupDigits) {
      return false;
    }
  }
  if (i < title.size() && title[i] == u'+') {
    ++i;
  }
  return nonzero && i + 1 < title.size() && title[i] == u')' &&
         title[i + 1] == u' ';
}

}  // namespace zelium
