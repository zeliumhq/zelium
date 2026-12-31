// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_GLASS_MATERIAL_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_GLASS_MATERIAL_H_

#include <optional>

#include "base/functional/callback_forward.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/gfx/shadow_value.h"
#include "ui/views/zelium_squircle.h"

class BrowserView;
class SkPath;

namespace cc {
class PaintFlags;
}  // namespace cc

namespace gfx {
class Canvas;
}  // namespace gfx

namespace ui {
class Layer;
}  // namespace ui

namespace views {
class View;
}  // namespace views

// zelium: the material of what floats over the page in a window: solid, as
// it was, or frosted glass. Glass blurs the page under it and makes its
// colours more vivid (ui::Layer's backdrop filter, with the saturation of
// ui/compositor/zelium_backdrop.h), then paints the surface's colour over
// that as a tint, a sheen from the top left corner and a rim of light along
// the edge. The floating sidebar card, the powerbar and the Ctrl+Tab preview
// have it. The window itself, with its docked sidebar, is glass too where the
// desktop's compositor can blur behind it (window_glass.h), and opaque
// elsewhere; the pages stay opaque. The prefs are in
// chrome/browser/ui/tabs/zelium/glass_prefs.h; solid is the default. See
// docs/glass.md.
namespace zelium {

// How frosted glass looks over one surface, lighter or darker as the surface
// is.
struct GlassLook {
  // The page under the glass is blurred by a Gaussian of this sigma, in DIP,
  // as CSS's blur() does.
  float blur_sigma = 0.0f;
  // And saturated by this much after the blur (CSS's saturate()).
  float saturation = 1.0f;
  // The surface's colour lies over that with this alpha.
  SkAlpha tint_alpha = SK_AlphaOPAQUE;
  // White at this alpha in the top left corner, fading out along a diagonal
  // as CSS's linear-gradient(150deg) does by 40% of the way across.
  float sheen_alpha = 0.0f;
  // White at this alpha in a line 1 DIP wide just inside the edge, at the
  // top; it fades to 40% of that towards the bottom.
  float rim_alpha = 0.0f;
  // How far down from the top the rim takes to fade, in DIP. 0 is the
  // shape's height.
  float rim_fade = 0.0f;
  // Black at this alpha on the edge itself, 1 DIP wide, so the glass stands
  // off a page as light as it is.
  float hairline_alpha = 0.0f;
  // ui::Layer::SetBackdropFilterQuality(): the share of the page's pixels
  // the blur reads.
  float quality = 1.0f;
  // Keep the outside hairline and the inside rim together on the powerbar.
  bool outlined = false;
};

// Takes the material from the prefs of `browser_view`'s profile, now and
// whenever they change, and has the window take it at once:
// Widget::ThemeChanged(), whereupon what has glass gives its layer the
// backdrop again and repaints (UpdateFrostedGlass()). Once per BrowserView.
// Each window has its profile's material. Also has the menus of the window
// follow it (views::SetMenuGlassQuery(), zelium_menu_glass.h).
void WatchGlassMaterial(BrowserView& browser_view);

// Whether the profile of `browser_view` wants the window itself to be glass
// (kGlassWindowPref), whatever kGlassEnabledPref is. Whether it is depends on
// more, see IsWindowGlass() in window_glass.h.
bool WantsWindowGlass(const BrowserView& browser_view);

// How the compositor should blur the desktop behind a translucent window.
enum class WindowBlur;
WindowBlur GetWindowBlur(const BrowserView& browser_view);

// The look of frosted glass over a surface of `surface`, its colour without
// glass, in the window `view` is in; none while that window's material is
// solid, or `view` is in no browser window.
std::optional<GlassLook> GetGlassLook(const views::View& view,
                                      SkColor surface);

// The look of a bar of a window that is glass itself where the bar lies over
// the page, as the top bar sliding in does, for a surface of `surface`: the
// look GetGlassLook() gives, but while the window wants glass
// (WantsWindowGlass()), whether what floats over the page is glass or not.
std::optional<GlassLook> GetWindowBarGlassLook(const views::View& view,
                                               SkColor surface);

// The look of the glass of the window `view` is in, over the desktop, for a
// surface of `surface`: GetWindowBarGlassLook() with the tint at the opacity
// that kGlassWindowOpacityPref asks for. None while the window wants no
// glass.
std::optional<GlassLook> GetWindowGlassLook(const views::View& view,
                                            SkColor surface);

// Gives `layer` the backdrop of `look` within `bounds`, in the layer's
// coordinates: the blur, the saturation, the quality and the bounds, outside
// which the page is not blurred, such as the room a card's shadow takes.
// Without a look it takes them all away, which leaves the layer with no
// backdrop filter: no render pass of its own and no read of what is behind
// it. Setting what the layer already has changes nothing.
void ApplyFrostedGlassToLayer(ui::Layer& layer,
                              const SkPath& bounds,
                              const std::optional<GlassLook>& look);

// For a view with a layer that paints a surface of `surface` in `shape`, in
// its own coordinates, over the page: gives the layer the backdrop of the
// glass of the view's window (ApplyFrostedGlassToLayer()), or takes it away
// while the material is solid, and marks the view as one that is glass while
// the material is (IsOnFrostedGlass()). For the view's OnThemeChanged() and
// OnBoundsChanged(), which a change of the material and of the shape come
// with. Returns the look, which the view paints with PaintFrostedSurface().
std::optional<GlassLook> UpdateFrostedGlass(views::View& view,
                                            const SkPath& shape,
                                            SkColor surface);

// Whether `view`, or a view it is in, is glass now (UpdateFrostedGlass()),
// or lies in a window that is glass (IsWindowGlass(), window_glass.h), as
// the docked sidebar does: what it paints lies over the glass and not over
// the opaque surface, so a fill meant to look the same over both is
// translucent. Follows the material at once, before the view that is glass
// has taken its backdrop again: as the theme changes, a view's children take
// their colours before it does.
bool IsOnFrostedGlass(const views::View& view);

// Makes `look` the glass of a surface the eye reads off for a while, as the
// powerbar's list of suggestions: the same blur under a denser tint, 13%
// more over a light surface and 14% over a dark one, as Arc's command bar
// has more of its colour than its sidebar.
void MakeGlassDense(GlassLook& look, SkColor surface);

// The opacity a muted foreground that is `opacity` over an opaque surface,
// such as the "New Tab" row and a workspace's name, has in `view`: more over
// frosted glass (IsOnFrostedGlass()), where the page shows through and takes
// the contrast a faded foreground keeps over a flat surface. Over glass the
// foreground keeps 40% of its fade.
float GetMutedOpacity(const views::View& view, float opacity);

// For ToolbarButton::GetForegroundColor(): the colour of a disabled toolbar
// button over frosted glass, its enabled colour `normal` half translucent
// as a muted foreground is there; none elsewhere, where the inactive colour,
// which is opaque and made for the toolbar's own surface, stays.
std::optional<SkColor> GetDisabledIconColorOnGlass(const views::View& button,
                                                   SkColor normal);

// Has `callback` run whenever `view` may have started or stopped lying over
// glass without its theme changing: the sidebar card starts or stops
// floating while the material is glass. It runs as the material changes too,
// after the theme has. For what takes a colour over glass outside
// OnThemeChanged(); replaces the view's callback.
void SetOnGlassChanged(views::View& view, base::RepeatingClosure callback);

// Paints frosted glass of `look` in `shape`, over the backdrop the view's
// layer blurred: the surface's colour `surface` as a tint and the sheen.
// Squircle glass has a light rim on dark glass or a dark hairline on light
// glass. The powerbar and rounded glass have both, the rim just inside.
// Reuse the background or shadow path for the outer edge. It can extend
// under a mask. The inner edge follows the complete shape unless a uniform
// inner corner radius is supplied for the single rim.
void PaintFrostedSurface(gfx::Canvas& canvas,
                         const views::SquircleRect& shape,
                         SkColor surface,
                         const GlassLook& look,
                         const SkPath& outer,
                         std::optional<float> rim_radius = std::nullopt);
// The same in `shape`, a rect or a rounded rect with circular corners, as
// CustomCornersBackground::GetBackgroundPath() gives. Any other shape gets
// the tint and the sheen alone.
void PaintFrostedSurface(gfx::Canvas& canvas,
                         const SkPath& shape,
                         SkColor surface,
                         const GlassLook& look);

// Paints a card of `surface` that floats over the page, in `shape`, with
// `shadows` around it, as the powerbar's panel and the Ctrl+Tab preview are:
// as frosted glass of `look`, with the shadows outside the card alone so the
// page shows through it, or opaque without one.
void PaintFloatingCard(gfx::Canvas& canvas,
                       const views::SquircleRect& shape,
                       SkColor surface,
                       const gfx::ShadowValues& shadows,
                       const std::optional<GlassLook>& look);

// The wash of a row or a tile over glass whose surface is `surface`: as the
// flat tab rows' washes over the sidebar's surface (kColorZeliumSidebarHover,
// kColorZeliumSidebarSelected), white or black at the alpha they have, here
// left translucent so the glass shows through. `active` for the active or
// selected one, else `hover` in [0, 1] of the hover wash.
SkColor GetGlassRowWash(SkColor surface, bool active, double hover);

// The wash of an address field over glass whose surface is `surface`, in
// place of a field lighter than the surface: white, more of it under the
// pointer (`hover` in [0, 1]), as the playground's field and active row.
SkColor GetGlassFieldWash(SkColor surface, double hover);

// For VerticalTabStripRegionView::SetFloatingStyleForLayout(): the strip
// `strip` floats over the page as a card, or is docked. A floating card is
// glass while the window's material is (UpdateFrostedGlass(), the card's
// shape CustomCornersBackground::GetBackgroundPath(), its surface
// kColorZeliumSidebar), and follows its bounds and the theme; a docked strip
// never is, so it has no backdrop at all. Call after the card's corners are
// set.
void UpdateFloatingStripGlass(views::View& strip, bool floating);

// For CustomCornersBackground: the shape of `view`'s background, `rect` with
// corners of `radii`, while `view` is the sidebar card floating over the page
// (UpdateFloatingStripGlass()): its corners are the corner style's, as the
// other cards over the page are, solid or glass (docs/squircles.md). None
// for any other view, whose corners stay circular.
std::optional<views::SquircleRect> GetFloatingCardShape(
    const views::View& view,
    const gfx::RectF& rect,
    const gfx::RoundedCornersF& radii);

// For CustomCornersBackground::Paint(): strokes the outline of the floating
// sidebar card (GetFloatingCardShape()) in `rect` with corners of `radii`
// with `flags`, along the sides that have it, and returns true; returns false
// and paints nothing for any other view.
bool PaintFloatingCardOutline(gfx::Canvas& canvas,
                              const views::View& view,
                              const gfx::RectF& rect,
                              const gfx::RoundedCornersF& radii,
                              bool top,
                              bool right,
                              bool bottom,
                              bool left,
                              const cc::PaintFlags& flags);

// For CustomCornersBackground::Paint(): paints `view`'s background, whose
// shape is `shape`, its local bounds with corners of `radii`, as frosted
// glass when the view is glass now (UpdateFloatingStripGlass()), in place of
// its fill and its outline, and returns true; returns false and paints
// nothing otherwise. The top bar over the page of a window of glass paints
// its own (PaintTopBarGlass(), window_glass.h).
bool PaintFrostedBackground(gfx::Canvas& canvas,
                            const views::View& view,
                            const SkPath& shape,
                            const gfx::RoundedCornersF& radii);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_GLASS_MATERIAL_H_
