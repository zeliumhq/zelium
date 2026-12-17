# Frosted glass

Patch `glass`. Most of the code is in
`chromium/chrome/browser/ui/views/frame/zelium/glass_material.{h,cc}` (the watcher and the
painting), `chromium/ui/compositor/zelium_backdrop.h` (a layer's backdrop saturation) and
`chromium/chrome/browser/ui/tabs/zelium/glass_prefs.h` (the prefs).

What floats over the page can be frosted glass instead of an opaque card: the page under it shows
through, blurred and a little more vivid, with the surface's colour over it as a tint. It is the
look of Arc's sidebar, from `design/glass-playground.html`, without its liquid refraction. The
setting "Frosted glass" (Settings > Appearance > Layout > Window) turns it on, at once. It is off
by default: everything stays as solid as it was.

## What is glass

- The sidebar card while it floats over the page: the detached card of Compact mode and the
  expand-on-hover card attached to the window's edge (`FloatingStyle` other than `kNone`).
- The powerbar's panel (powerbar.md).
- The Ctrl+Tab preview (tab-cycling.md).

What stays opaque: a docked sidebar, the window's frame and toolbar, the page cards, the built-in
pages (the new tab page, Settings), menus and bubbles. The top bar of the window controls
(frameless.md) is a bar across the top of the frame and not a card over the page, so it
stays solid too; it belongs to the docked surface of phase 3 (below).

## How it is drawn

Two parts, one in the compositor and one painted:

1. The view's layer gets a backdrop filter: a Gaussian blur, then a saturation, as CSS's
   `backdrop-filter: blur() saturate()`. `Layer::SetBackgroundBlur()` gives the blur,
   `SetLayerBackdropSaturation()` (below) the saturation. The backdrop's bounds are the card's
   shape (`Layer::SetBackdropFilterBounds()`), so the room a card's shadow takes in its view is
   not blurred, and its corners stay sharp. `Layer::SetBackdropFilterQuality()` sets how many of
   the page's pixels the blur reads.
2. The view paints the glass over that (`PaintFrostedSurface()`):
   - the tint: the surface's colour, `kColorZeliumSidebar` for the sidebar and
     `kColorOmniboxResultsBackground` for the powerbar and the preview, at the preset's alpha;
   - the sheen: white from the top left corner, fading out 40% of the way along a 150° diagonal,
     as CSS's `linear-gradient(150deg, white, transparent 40%)`;
   - the rim: a line of white 1 DIP inside the edge, from the rim's alpha at the top to 40% of it at
     the bottom;
   - the hairline: black on the edge itself, 1 DIP wide, which keeps the glass off a page as light
     as it is.

The rim and the hairline are the shape inset by 1 and 2 DIP, concentric with it: a
`views::SquircleRect` keeps its corners as it is inset (squircles.md), and the sidebar card's
path, a rounded rect with circular corners (`CustomCornersBackground::GetBackgroundPath()`), is
inset as an `SkRRect`.

The powerbar and the preview paint their shadows with the card cut out of them
(`PaintFloatingCard()`), so the shadow does not darken the page seen through the glass. The
shadow stays as crisp as before around the card. The sidebar card's shadow is a layer of its own
under the card (floating_strip_shadow.cc) whose nine-patch is already empty under the card.

`CustomCornersBackground::Paint()` paints the glass in place of the card's fill and outline while
the card is glass (`PaintFrostedBackground()`): the hairline and the rim replace the outline.

## Presets

`zelium.glass_preset`, the values of `zelium::GlassPreset`:

| Preset | Value | Blur (sigma, DIP) | Saturation | Tint, light / dark | Highlight |
| --- | --- | --- | --- | --- | --- |
| Arc frost (default) | 0 | 30 | 1.4 | 55% / 60% | 0.35 |
| Subtle | 1 | 16 | 1.6 | 40% / 48% | 0.55 |
| Heavy | 2 | 40 | 1.3 | 72% / 76% | 0.25 |

A dark surface gets a little more tint, so light text keeps its contrast over a light page. The
highlight is the playground's: the sheen is 18% of it over a light surface and 10% over a dark
one, the rim 55% and 40%. The hairline is black at 8% over a light surface and 40% over a dark
one. Whether a surface is dark is `color_utils::IsDark()` of its colour.

"Reduced blur quality" (`zelium.glass_low_gpu`) sets the backdrop filter quality to 0.33, ChromeOS's
for its blurred shelf: the blur reads a third of the pixels, which a blur of 16 DIP or more hides.
Otherwise it is 1.

## The prefs and the setting

| Pref | Type | Default |
| --- | --- | --- |
| `zelium.glass_enabled` | bool | false (solid) |
| `zelium.glass_preset` | int | 0 (Arc frost) |
| `zelium.glass_low_gpu` | bool | false |

They are registered with the tab strip's prefs (`tab_strip_prefs.h`) and allowed in Settings
(`zelium_prefs.h`). The Window group of Settings > Appearance > Layout has the toggle; the preset
and the quality toggle show under it while it is on (`zelium_layout_page.html.ts`).

`WatchGlassMaterial()` gives each browser window a watcher (`browser_view_parts.cc`, next to the
corner style's). When a pref changes it keeps the new material and calls `Widget::ThemeChanged()`:
the views that may be glass take their backdrop again in `OnThemeChanged()`
(`UpdateFrostedGlass()`), and what is painted on them repaints. Each window has its profile's
material.

As the theme changes, a view's children take their colours before the view itself does
(`View::PropagateThemeChanged()`). So whether a view is on glass (`IsOnFrostedGlass()`) is worked
out from the window's material as it is asked, and not kept by the view that is glass: a view that
may be glass carries `kGlassSurfaceKey`, and is glass while its window's material is.

## Solid costs nothing

With the material solid, `ApplyFrostedGlassToLayer()` leaves a layer that never had glass as it
is, and takes everything away from one that had: blur 0, saturation 1, no backdrop bounds. A layer
without backdrop filters has no render pass of its own and reads nothing behind it, as before the
patch. `IsOnFrostedGlass()` is false, so every row, tile and field is painted exactly as before:
opaque over the surface. What remains is a look-up of the material in the paints that ask for
it.

## Saturation without layer.h

`ui::Layer` has a blur, an inversion and a zoom for its backdrop and no saturation, and
`ui/compositor/layer.h` is not to change: every file that includes it would build again.
`zelium_backdrop.h` declares two free functions, `SetLayerBackdropSaturation()` and
`GetLayerBackdropSaturation()`, defined in `layer.cc`. The saturation of the layers that have one
lives in a map in `layer.cc`, keyed by the layer, and a layer leaves it in its destructor.
`Layer::SetLayerBackgroundFilters()` appends `cc::FilterOperation::CreateSaturateFilter()` after
the blur, `RecomputeBackdropFilterBounds()` counts a saturation as a backdrop filter, and
`Layer::Clone()` copies it, so the powerbar's fading copy (`wm::RecreateLayers()`) keeps its
glass. A change rebuilds the filters through `SetBackgroundBlur()` with the blur the layer has.

So the patch touches `layer.cc` and `ui/compositor/BUILD.gn` and no header of Chromium's:
`layer.cc` and the files that include `zelium_backdrop.h` build again, nothing else.

## Rows, tiles and fields over glass

Over the opaque surface, a tab row's hover and active fills are washes made opaque over the
surface's colour (`GetResultingPaintColor()`), so that a row dragged over another hides it. Over
glass that would cover the glass with the surface's colour, so they stay translucent:

- Tab rows: `PaintSidebarCard()` and `PaintSidebarRow()` take `on_glass` and leave the wash as it
  is: white at 0x2B (dark) or 0xCC (light) for the active row, black or white at 0x12 for hover.
  The raised tabs' active card is opaque either way.
- Essentials tiles: `OverSurface()` in `essentials_tile.cc` leaves their plates, wells, flat fills
  and tinted rims translucent over glass.
- The sidebar's address field: a white wash, 35% over light glass and 8% over dark, more under the
  pointer (`GetGlassFieldWash()`); opaque again while the popup is open. The powerbar's field is
  transparent over its glass card, as it was the card's colour before. Its fill is taken when the
  field's theme, bounds or focus change; the floating card has the field take it again as it
  starts or stops floating.
- The powerbar's rows and the preview's items: the row washes, from `GetGlassRowWash()`.

The text's colours do not change: they are worked out over the opaque surface
(`GetSidebarRowBackgroundColor()`), which the tint is a translucent layer of.

Known limits: a row dragged over another shows it through, and the small plate under a tree
tab's chevron (tab_tree_views.cc) stays opaque.

## Hard invariants it keeps

- The sidebar card clips its layer to what is seen of it as it slides
  (`SetClipLayerToVisibleBounds()`); the backdrop is clipped with it.
- The card moves on every frame of its slide: only a new size gives it a new backdrop shape
  (`FloatingStripGlass::OnViewBoundsChanged()`).
- Nothing changes visibility in `Layout()`; `RestackBrowserOverlays()` is untouched.

## Phase 3: the docked sidebar

The docked sidebar sits on the window's own surface, so its glass would blur the desktop and not
the page: that is the compositor's blur (KWin's blur protocol, `ext-background-effect` on
Wayland). Where it would go:

- `UpdateFloatingStripGlass()` takes `floating`: a docked strip clears its glass there today. A
  docked branch would ask the frame for the compositor's blur and paint the same
  `PaintFrostedBackground()`.
- Upstream already has the pieces of a blurred strip: `CustomCornersBackground::SetUseBackgroundBlur()`
  (a fixed 5 DIP blur, unused), `VerticalTabStripBackgroundBlurBackdrop` and the macOS glass frame
  (`features::IsGlassFrameEnabled()`).
- `GlassLook` and `PaintFrostedSurface()` are independent of where the blur comes from; a new pref
  (say `zelium.glass_docked`) would sit in `glass_prefs.h` next to the others.
