# Frosted glass

Patches `glass`, `wayland-blur` and `window-glass`. Most of the code is in
`chromium/chrome/browser/ui/views/frame/zelium/glass_material.{h,cc}` (the watcher and the
painting), `zelium/window_glass.{h,cc}` (the window as glass, below),
`chromium/ui/compositor/zelium_backdrop.h` (a layer's backdrop saturation),
`chromium/ui/ozone/platform/wayland/host/zelium_background_effect_manager.{h,cc}` (the
compositor's blur), `chromium/ui/views/controls/menu/zelium_menu_glass.{h,cc}` (the menus, patch
`menu-glass`) and `chromium/chrome/browser/ui/tabs/zelium/glass_prefs.h` (the prefs).

What floats over the page can be frosted glass instead of an opaque card: the page under it shows
through, blurred and a little more vivid, with the surface's colour over it as a tint. It is the
look of Arc's sidebar, from `design/glass-playground.html`, without its liquid refraction. The
toggle "Frosted glass" (Settings > Appearance > Layout > Window) turns it on and off, at once. It
is on by default, and has one look. "Window background" below it sets the window's own glass,
whether the toggle is on or not.

## What is glass

- The sidebar card while it floats over the page: the detached card of Compact mode and the
  expand-on-hover card attached to the window's edge (`FloatingStyle` other than `kNone`).
- The powerbar's panel (powerbar.md).
- The Ctrl+Tab preview (tab-cycling.md).
- The media player's cards while they grow over the tabs of a sidebar of glass (media-player.md).

- With a translucent window background on Wayland, whether "Frosted glass" is on or not: the window
  itself, the docked sidebar, the toolbar and the room around the page (below, "The window as
  glass"), and the bars that slide over the page there.
- Where the compositor can blur behind a popup: the menus, the page's context menu and every other
  Views menu (below, "Frosted menus"), regardless of the window background.

What stays opaque: the pages, also the built-in ones (the new tab page, Settings), and bubbles;
the docked sidebar, the frame and the toolbar where the window can't be glass; the menus where the
compositor can't blur behind them.

## How it is drawn

Two parts, one in the compositor and one painted:

1. The view's layer gets a backdrop filter: a Gaussian blur, then a saturation, as CSS's
   `backdrop-filter: blur() saturate()`. `Layer::SetBackgroundBlur()` gives the blur,
   `SetLayerBackdropSaturation()` (below) the saturation. The backdrop's bounds are the card's
   shape (`Layer::SetBackdropFilterBounds()`), so the room a card's shadow takes in its view is
   not blurred, and its corners stay sharp. `Layer::SetBackdropFilterQuality()` sets how many of
   the page's pixels the blur reads. viz's `SkiaRenderer` clipped those bounds with the quad's
   own anti-aliasing, none for a quad on whole pixels, so a squircle's blur ended in steps;
   glass.patch anti-aliases any bounds that are not a rect, as `SoftwareRenderer` always does.
   cc scales the bounds, given in DIP, by the device scale factor, while views records a layer's
   paint at the size its edges round to in pixels (`views::PaintInfo`). At 1.25 the floating
   card's blur ran up to a pixel past its painted bottom edge, and over a light page the blurred
   page showed there as a light line under the card (seen 2026-12-19). The card's bounds are
   scaled to the painted size (`GetPaintScaleOverLayerScale()`), and taken again when a move
   rounds that size another way.

   cc's `Layer::SetBackdropFilterBounds()` only kept the new shape. The effect node takes it as
   the property trees are built, and a change of the shape alone did not have them built again,
   nor did the layer's new size, as the layer has no mask or clip. When the powerbar's card
   grew or shrank with its suggestions, its backdrop kept the old shape until something else
   rebuilt the trees, at the latest the caret's next blink: a blurred slab as high as the old
   card under the shorter one, and a grown card whose new rows let the sharp page through for
   up to 600 ms (measured 2026-12-21 in a niri window at 1.25x). glass.patch has a change of
   the bounds, or their removal, rebuild the trees, damage the layer and ask for a commit, as
   `SetBackdropFilters()` does, so the blur takes the card's shape in the frame it changes.

   The blur repeats the outermost column of pixels past the layer's edge. While the floating card
   slides, its outer end lies over the dark room between the page and the window's edge, so that
   column was the room's: over a white page the card darkened by up to a third over its last
   70 px, like a shadow inside it, and the dark went in one frame as the card came to rest on the
   page (seen 2026-12-26). `GetBackdropShiftOntoPage()` measures the part of the room under the
   card, and `SetLayerBackdropShift()` (below) moves the backdrop by it and 1 DIP more, so the
   blur starts from the page's edge all the way. A card at rest on the page's edge keeps the 1 DIP:
   at 1.25 the page's last column of pixels can be part room, which darkened the card's end by 4
   levels. Beside a side panel, and while the card docks, nothing is shifted. A split's panes have
   room of their own around the page, which is not measured, so over one the card's end stays
   darker, sliding and at rest alike.

   The blurred backdrop is dithered too. viz draws a render pass with a backdrop filter into a
   layer of its own: the filtered backdrop first, then the card over it, and the layer goes back
   onto the frame when it is restored. In an 8-bit layer each of the blur's downscaled passes
   rounded to whole levels, and the blend with the tint rounded again, so the soft gradient a
   blur makes near the window's edge came out as flat bands one level apart, tens of pixels
   wide, along the card's right side and around its top right corner. Measured 2026-12-20 over
   a flat #222 page in a niri window at 1.25x, the sidebar on the right: averaged down the card,
   its last 50 px fell from 28.6 to 27.6 and 26.6 in two steps, where the half float blur gives
   28.7 to 28.66. The sheen's dither can't help there: the tint's pixels are whole levels
   already, and a whole level added to the blend doesn't move where it rounds. Skia dithers a
   layer as it restores it only through the layer paint's image filter, so glass.patch changes
   `SkiaRenderer::PrepareCanvasForRPDQ()`: when the backdrop filters blur, the layer is in half
   floats (`kF16ColorType`), the blur and the blend keep their fractions, and the layer paint
   gets `MakeBackdropDither()`, a runtime image filter that adds interleaved gradient noise of
   one level to the premultiplied colour after any filter of the pass's own. A pass with a
   `filter` of its own keeps it: the dither takes the pass's image filter as its input, and
   that is set whenever its colour filter is, as the same filter. A GPU that can't render half
   floats gets an 8-bit layer from Skia, where the dither rounds back to what was there. The
   software compositor, a target deeper than 8 bits and a frame with HDR content keep the layer
   they had: the dither is one 8-bit level, and its clamp to the alpha would cut HDR colours.

   Only the browser's own blurred backdrops take that path (`HasUiBackdropBlur()`). A page's
   CSS `backdrop-filter`, a sticky header that blurs what scrolls under it, is drawn as
   Chromium draws it: in an 8-bit layer, without the dither's pass. Until 2026-12-21 it took
   the half float layer too, with twice the bytes a pixel, on every frame it was drawn. The
   two are told apart by the blur's tile mode, which goes with the backdrop filters from the
   layer to viz: `ui::Layer`'s background blur clamps at its bounds
   (`Layer::SetLayerBackgroundFilters()`), and Blink builds a page's `blur()` with the default,
   decal (`FilterEffectBuilder::BuildFilterOperations()`). On Linux, besides the glass, only
   the automatic picture-in-picture prompt (`AutoPipSettingOverlayView`) blurs a layer's
   backdrop. A flag of its own on `cc::FilterOperations` would say the same, but
   `cc/paint/filter_operations.h` is included by `ui/compositor/layer.h`, `cc/layers/layer.h`,
   viz's quads and Blink, and its mojom carries it to viz: most of the browser would build
   again. The clamp is a context line of glass.patch's hunk in `SetLayerBackgroundFilters()`: a
   Chromium that changes it no longer takes the patch, and the glass can't lose its dither
   unnoticed.
2. The view paints the glass over that (`PaintFrostedSurface()`):
   - the tint: the surface's colour, `kColorZeliumSidebar` for the sidebar and
     `kColorOmniboxResultsBackground` for the powerbar and the preview, at the glass's alpha;
   - the sheen: white from the top left corner, fading out 40% of the way along a 150° diagonal,
     as CSS's `linear-gradient(150deg, white, transparent 40%)`. Over dark glass that is 3.5% white,
     about eight levels spread over hundreds of pixels, and painted plain it came out as hard
     diagonal bands one level apart, plainest over a flat dark page. So it is dithered, and the
     tint and the sheen are one fill: a gradient from the white laid over the tint to the tint,
     interpolated in premultiplied colour, where that is linear. Skia's dither clamps each channel
     to the alpha (`make_dither_effect()` in `SkGr.cpp`), and white alone is at that limit: a
     dithered sheen of its own was pushed only downwards and kept half of every band. The layer's
     alpha, which the sheen raises from the tint's, is not dithered. Over a light page each of its
     steps lets one level more or less of the page through, a sawtooth of one level that was there
     before too, and over a dark page a tenth of a level. Until 2026-12-18 nothing was dithered,
     and the sidebar showed artifacts where the blur should be;
   - the rim: a line of white 1 DIP inside the edge, from the rim's alpha at the top to 40% of it at
     the bottom, or at `GlassLook::rim_fade` below the top where a surface sets it (the powerbar);
   - the hairline: black on the edge itself, 1 DIP wide, which keeps the glass off a page as light
     as it is.

The powerbar keeps both lines in either shape to separate it from the page. Other rounded
glass also uses both. On other squircle surfaces the lines can cancel each other as the curve
leaves the edge at 1x, so dark glass uses the white rim alone at the outer edge and light
glass the dark hairline alone. The floating sidebar uses the same contour for its edge and
the backdrop bounds (`GetFloatingCardShape()`). A shape that is only a path, as the top bar's over the
page, is inset as an `SkRRect`.

The glass powerbar has its own transparent layer. `PaintFloatingCard()` draws its shadows under the
whole card, with the looper's source transparent, and `PaintGlass()` fills the card with the tint in
`kSrc`: the tint replaces the shadow in one antialiased pass, and a pixel on the edge mixes the two.
The rim and the hairline go over it as on the other cards. With the shadow cut out by an inverse
clip and the tint painted over it, the two partial coverages let the page show through the seam,
even with both lines turned off: a pale stretch where the lower left corner joins the bottom edge
at 1x. Clipping the tint, the sheen and the rim to the inside of the hairline as well made the
hairline too dark on the turn: summed across the edge, 41 against 28 on the straight edge, where
it is now 26 to 31.

The Ctrl+Tab preview clips its shadows to the outside of the card. The looper's shadow
layers override its transparent source alpha. The sidebar card's shadow is a layer of its own
under the card (floating_strip_shadow.cc) whose nine-patch is already empty under the card.

`CustomCornersBackground::Paint()` paints the glass in place of the card's fill and outline while
the card is glass (`PaintFrostedBackground()`): the hairline and the rim replace the outline.

## The look

| Blur (sigma, DIP) | Saturation | Tint, light / dark | Highlight |
| --- | --- | --- | --- |
| 40 | 1.3 | 72% / 76% | 0.25 |

Until 2026-12-18 these were the "Heavy" of three presets (`zelium.glass_preset`), beside "Arc
frost" (30, 1.4, 55% / 60%, 0.35) and "Subtle" (16, 1.6, 40% / 48%, 0.55). Heavy was kept
alone, and the pref is gone: a profile that still has it ignores it.

A dark surface gets a little more tint, so light text keeps its contrast over a light page. The
highlight is the playground's: the sheen is 18% of it over a light surface and 10% over a dark
one, the rim 55% and 40%. The hairline is black at 8% over a light surface and 40% over a dark
one. Whether a surface is dark is `color_utils::IsDark()` of its colour.

"Reduced blur quality" (`zelium.glass_low_gpu`) sets the backdrop filter quality to 0.33, ChromeOS's
for its blurred shelf: the blur reads a third of the pixels, which a blur of 16 DIP or more hides.
Otherwise it is 1.

### The blur is CSS's

`Layer::SetBackgroundBlur()` takes the Gaussian's sigma in DIP, as CSS's `blur()` takes its
standard deviation, and the glass gives the playground's numbers unchanged. Measured on
2026-12-17 and 2026-12-18 on the test VM (software compositing, no GPU), with a page that has a
CSS card of `backdrop-filter: blur(30px) saturate(1.4)` beside the floating sidebar card at the
then Arc frost preset, over the same coloured stripes:

- a Gaussian fitted to the blurred edges of the stripes gives the same width under both cards
  (43.5 and 44 px for the red channel);
- at the same distance from a stripe's end, the two cards are within 5 levels of each other;
- near the card's own edge the CSS card's profile flattens and the layer's goes on falling: CSS
  mirrors the backdrop at the element's edge.

So the numbers are not scaled. A sharp step seen at a page element's right edge under the card
in an earlier capture did not show again with the card at rest. Under KWin the card's left and
bottom edges blur in the window's light margin beside the page, which is what glass over that
margin looks like.

### Denser glass for the powerbar

The powerbar's list is read for a while, as Arc's command bar is, so its card has more of its
colour than the sidebar's: `MakeGlassDense()` adds 13 points of tint over a light surface and 14
over a dark one, to at most 92% (`PowerbarPanel::UpdateGlass()`). The blur, the saturation and
the highlight stay the glass's.

## The prefs and the setting

| Pref | Type | Default |
| --- | --- | --- |
| `zelium.glass_enabled` | bool | true |
| `zelium.glass_low_gpu` | bool | false |
| `zelium.glass_window` | bool | true (whatever `glass_enabled` is) |
| `zelium.glass_window_blur` | int | 0 (Blurred), 1 (Transparent); any other value, as the old 2 of "Blurred (KWin)", counts as 0 |
| `zelium.glass_window_opacity` | int | 85 (the tint's opacity in percent, 25 to 100) |

They are registered with the tab strip's prefs (`tab_strip_prefs.h`) and allowed in Settings
(`zelium_prefs.h`). In Settings > Appearance > Window, "Frosted glass" is a toggle and "Reduced
blur quality" shows under it while it is on. "Window background" is a row of its own with native
radios (`settings-pref-segments`): Solid turns `zelium.glass_window` off, Transparent and Blurred
set `zelium.glass_window_blur` before they turn it on. "Window opacity" shows under it unless it
is Solid.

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

`SetLayerBackdropOpaque()` and `IsLayerBackdropOpaque()` work the same way, with a set of layers.
An opaque backdrop gets a colour matrix last, which keeps the unpremultiplied colours and sets
alpha to 1. cc crops a backdrop filter's input to its bounds, and where those take in something
translucent, the blurred result is partly transparent and the sharp content under the layer shows
through it: over black and white stripes, steps of about 9 levels under the top bar. Opaque, the
translucent part keeps the colour it had, averaged in by the blur. Only the top bar's backdrop is
opaque. The others lie over the page alone.

`SetLayerBackdropShift()` and `GetLayerBackdropShift()` keep a number of DIP in a map the same way.
`Layer::SetLayerBackgroundFilters()` puts an offset filter by it before the blur. viz crops a
backdrop filter's input to the backdrop's bounds and mirrors it there, so the few columns the
shift needs from past the card's other edge come from inside the card.

So the patch touches `layer.cc` and `ui/compositor/BUILD.gn` and no header of Chromium's:
`layer.cc` and the files that include `zelium_backdrop.h` build again, nothing else.

## Rows, tiles and fields over glass

Over the opaque surface, a tab row's hover and active fills are washes made opaque over the
surface's colour (`GetResultingPaintColor()`), so that a row dragged over another hides it. Over
glass that would cover the glass with the surface's colour, so they stay translucent:

- Tab rows: `PaintSidebarCard()` and `PaintSidebarRow()` take `on_glass` and leave the wash as it
  is: white at 0x2B (dark) or 0xCC (light) for the active row, black or white at 0x12 for hover.
  With the depth effect (`zelium.tab_depth`, on by default) the active row is a raised card of
  `kColorZeliumSidebarCard`, and over glass that card is a pane of glass itself
  (`GetGlassDepthCardLook()` in `sidebar_surface.cc`, painted with `PaintFrostedSurface()`): the
  card's colour at 60% over dark glass, lifted by 10% white, and at 70% over light glass, a sheen
  of 6% and 22%, a rim of 20% and 60% and a hairline of 22% and 6%. The blurred page shows through
  it, and the rim and the lighter tint still single it out from the glass and from a row under the
  pointer. Without the lift a vivid page made the dark card look darker than the glass around it.
  Its shadow over light glass lies around it only. It takes no backdrop of its own: what it lets
  through is the glass under it, already blurred. Until 2026-12-18 it stayed the opaque card, a
  solid grey slab on the dark glass. The active Essentials tile and a split's card with the depth
  effect are the same card.
- Essentials tiles: `OverSurface()` in `essentials_tile.cc` leaves their plates, wells, flat fills
  and tinted rims translucent over glass.
- The sidebar's address field: a white wash, 35% over light glass and 8% over dark, more under the
  pointer (`GetGlassFieldWash()`), with the focus as without it; opaque again while the suggestions
  are open under it (`ShouldUsePopupOpenAppearance()`), whose frame is opaque around the field.
  Until 2026-12-18 the focus alone made it opaque: `RefreshBackground()` passed the caret's
  visibility for the popup, and a click on the address turned the glass into a grey slab in one
  frame, with no suggestions open. The address keeps the contrast it has unfocused. The powerbar's
  field is transparent over its glass card, as it was the card's colour before, in both looks: the
  default look's background with the card's top corners (`HasPowerbarFieldLook()`) takes the same
  colour. Until 2026-12-18 that one, which came with the Aster look after the glass, stayed opaque:
  a dark slab over a dark glass card. Its fill is taken when the field's theme, bounds or focus
  change; the floating card has the field take it again as it starts or stops floating.
- The powerbar's rows and the preview's items: the row washes, from `GetGlassRowWash()`.
- Muted foregrounds, the "New Tab" row's (0.6 over the surface) and a workspace's name (0.7): over
  glass the page shows through and takes contrast, so they keep 40% of their fade
  (`GetMutedOpacity()`): 0.84 and 0.88. Over a light page that gives "New Tab" about the contrast
  it has over the opaque sidebar (2.1:1 against 2.3:1, measured on the screen).
- The sidebar's back and forward buttons while disabled: Chromium's inactive icon colour is opaque
  and made for the toolbar's own surface, a light grey that vanishes over light glass. Over glass
  `ToolbarButton` takes its enabled colour at half its alpha instead
  (`GetDisabledIconColorOnGlass()`, through `toolbar_button_hooks.h`).
- The Ctrl+Tab preview's thumbnail without a picture: a plate of the text colour at 6% over the
  card, made opaque, and at 92% over glass, so the page under the preview doesn't show through an
  empty tile. It has the thumbnail's concentric squircle (`tab_cycle_preview.cc`).

A muted foreground and a disabled button change when the sidebar card starts or stops floating,
which is no theme change. `RefreshOnGlassIn()` goes through the card as it does
(`FloatingStripGlass`) and through the window as the material changes: the address field takes
its fill, a `ToolbarButton` its icon (`UpdateIcon()`), and a view that set
`SetOnGlassChanged()` runs its callback (the "New Tab" row, a workspace's header).

The text's colours do not change: they are worked out over the opaque surface
(`GetSidebarRowBackgroundColor()`), which the tint is a translucent layer of.

The text over glass is greyscale. Subpixel text samples the pixels under it and needs them
opaque, and Chromium checks that after a `views::Label` paints: it walks up the label's parents
to the first one with an opaque background or a layer, and a layer there that is not opaque
stops the browser. Glass makes backgrounds translucent over such layers. The powerbar's field is
transparent over its card, and its `LocationBarView` paints to a layer of its own that is not
opaque. When typing brought up rich autocompletion's grey URL after the text, that label aborted
the browser (2026-12-18). glass.patch changes `Label::PaintText()` to make the same walk before
it draws and to turn subpixel rendering off for that paint wherever the walk ends on a layer that
is not opaque. That covers every label on glass or on any other translucent layer, the address
field's chips as they fade included. cc doesn't do it for them: the browser's compositor allows
LCD text in every layer, opaque or not (`layers_always_allowed_lcd_text` in
`ui/compositor/compositor.cc`), so text that isn't a label and isn't told otherwise, as the
powerbar's suggestions (`OmniboxTextView`), is drawn subpixel antialiased in any layer. It stays
right only where it is drawn over the opaque or nearly opaque pixels of its own surface in the
same layer ([powerbar.md](powerbar.md)).

Known limits: a row dragged over another shows it through, and the small plate under a tree
tab's chevron (tab_tree_views.cc) stays opaque.

## Frosted menus

Since 2026-12-18 menus are frosted as lightly as Sonora's context menu, on by default and with the
same setting. Sonora fills its menu with the popover colour at 82% (`POPOVER_FILL` in
`crates/ui/src/glass.rs`) over a backdrop blur of 8 px, and makes the fill opaque when blur is off.

A menu is a window of its own, a `MenuHost` widget that is an `xdg_popup` on Wayland, so a layer's
backdrop filter in it sees only the menu's own transparent pixels, not the page under it. The blur
comes from the compositor, as the window's glass does:

- `WaylandPopup` implements `ZeliumBackgroundBlurExtension` too. It claims blur only when the
  compositor announced `ext_background_effect_manager_v1` with `blur`. Hyprland, which the window's
  glass trusts without the protocol, leaves popups sharp unless its config says otherwise.
- `views::IsMenuGlass()` decides once per menu widget, as it is first painted or laid out: it asks
  the query the browser set (`views::SetMenuGlassQuery()`, from `WatchGlassMaterial()`) with the
  widget's parent and whether the popup's compositor blurs. The browser's answer walks up the
  parents to a browser window and says yes while its profile has `zelium.glass_enabled`. A menu
  of a dialog or of another menu finds the window through them.
- `MenuCardBackground` then fills the card with `kColorMenuBackground` at 82% of its alpha
  (`kMenuGlassFillOpacity`). The hairline, the rows' washes (already translucent) and the text keep
  their colours.
- `MenuScrollViewContainer` gives the popup's surface the card's outline as its blur region
  (`views::SetMenuBlurRegion()`): the card's rounded rect inside the bubble border's shadow, as
  the DIP that lie wholly in it, so the shadow and the corners outside the curve stay unblurred.
  Each DIP's four corners are tested 1/16 DIP inside the DIP, so a straight edge on whole DIP
  keeps the row along it. Until 2026-12-18 it took the DIP whose middles lie in the card, and a
  DIP on the curve then reached up to 0.7 DIP past the card's edge: at 1.25x the bare blur showed
  there as light specks along each corner of a menu. It does so as it joins a widget (a menu
  shown again at the same size gets no new bounds) and whenever its bounds change.
- The surface gets that region only once the menu has faded in. Chromium fades a translucent menu's
  window in over 150 ms and out again (wm's FADE visibility animation), and the compositor blurs at
  full strength from the first frame that carries a region: the protocol has no strength or opacity,
  and niri 26.04 draws a popup's blur without the popup's alpha. A region sent with the first frame
  showed a bright, saturated blurred patch under a card still nearly transparent, a flash as every
  menu opened (seen 2026-12-18). So `MenuHost::ShowMenuHost()` calls `views::OnMenuShown()`, which
  keeps the region back while the window's opacity animates and sends it in the frame after
  (`MenuBlur` in `zelium_menu_glass.cc`), and `HideMenuHost()` calls `views::OnMenuHiding()`, which
  takes it away as the fade-out starts. The menu fades over the sharp page as the opaque one did,
  and the blur comes in under a card that already hides 82% of it.

How strongly the compositor blurs is its own setting. The protocol has no radius, so Sonora's 8 px
can't be asked for. With `--zelium-force-window-glass` a menu is frosted without the protocol too,
translucent over a sharp page, which is only for trying it. On X11, Windows, macOS and a Wayland
compositor without the protocol the card stays as opaque as it was.

The text keeps its contrast, because at 82% the card is still mostly its own colour. Measured on
2026-12-18 in a nested niri 26.04 (`blur { passes 3; offset 3; }`) over a page of saturated
stripes and bold text, at scale 2: between the rows the dark card was at most grey 62, where the
text (0xFAFAFA) has 10:1, and the light card at least grey 217, where the text (0x171717) has
12.6:1. A disabled item's grey drops to 3.4:1 in the dark and 4.6:1 in the light at those worst
spots, from 5.8:1 and 6.5:1 over the opaque card.

`menu-glass` builds `wayland_popup.cc`, the views files that include
`menu_scroll_view_container.h` and `glass_material.cc` again, and links the views and Wayland
components.

## Hard invariants it keeps

- The sidebar card clips its layer to what is seen of it as it slides
  (`SetClipLayerToVisibleBounds()`); the backdrop is clipped with it.
- The card moves on every frame of its slide: only a new size gives it a new backdrop shape
  (`FloatingStripGlass::OnViewBoundsChanged()`). Docking into a window of glass, it takes a new one
  on every frame, the part of it over the pages (below).
- Nothing changes visibility in `Layout()`; `RestackBrowserOverlays()` is untouched.


## The window as glass

On Wayland, a browser with the sidebar surface can show the desktop through the sidebar, toolbar
and margins around the page, whether "Frosted glass" is on or not. Pages stay opaque. The bars
that slide over the page there frost it with the glass's look either way
(`GetWindowBarGlassLook()`). Fullscreen,
X11 and other platforms keep the solid window. Each profile chooses a window background.

- **Solid** turns off `zelium.glass_window`.
- **Transparent** keeps the tint and opaque page hints, removes the window blur request and works
  even without the blur protocol. A desktop rule that forces blur can still apply it.
- **Blurred** requests blur in surface coordinates. It needs the compositor's
  `ext_background_effect_manager_v1` blur capability, Hyprland's own blur or the test switch
  `--zelium-force-window-glass`. Without these the background stays solid.

On KDE Plasma (`base::nix::GetDesktopEnvironment()` says KDE 5 or 6), Blurred gives the blur region
relative to the visible frame instead of the surface (`IsKWin()` in `window_glass.cc`). KWin's blur
effect ([KDE 529559](https://bugs.kde.org/show_bug.cgi?id=529559)) and Better Blur DX read surface
coordinates this way, which shifts the blur right and down by the client shadow's insets. The
restored clip's origin in DIP is subtracted before scaling, for the blur alone. Maximized windows
have no offset. Until 2026-12-18 this was a third choice, "Blurred (KWin)"; nobody on KWin wants the
plain one now. The upstream fix is scheduled for KWin 6.8.5, and then KWin from that version on
needs the plain region again.

### The protocol (`wayland-blur`)

`ZeliumBackgroundEffectManager` binds `ext_background_effect_manager_v1` (staging, version 1)
through `WaylandConnection`'s global objects, as the other managers are, and keeps whether its
`capabilities` event had `blur`; the compositor sends it right after the bind, so during the
connection's first roundtrip. Nobody else in Chromium uses the protocol.

`WaylandSurface` keeps a blur region in its double-buffered `State`, next to the opaque region,
and gives it to the compositor with the frame it belongs to (`ApplyPendingState()`):

1. the first region that isn't empty creates the surface's `ext_background_effect_surface_v1`
   (`get_background_effect`), once: the protocol has no second one for a surface;
2. each region goes as a `wl_region` in the surface's coordinates, from pixels to DIP as the
   opaque region does (`CreateAndAddRegion()`, the enclosed rects), and again when the scale
   changes;
3. an empty region sends `set_blur_region(NULL)`, which takes the blur away, and keeps the object;
4. the object is a member declared after the `wl_surface`, so it is destroyed before it, as the
   protocol asks.

`ui::ZeliumBackgroundBlurExtension` (`ui/platform_window/extensions`, as
`WaylandToplevelExtension` is) is the narrow way in: `SupportsBackgroundBlur()` and
`SetBackgroundBlurRegion()` in pixels. `WaylandToplevelWindow` implements it.

A compositor that changes its capabilities while the browser runs is followed at the next frame
hints, as the window is resized or changes state.

### The regions

`BrowserDesktopWindowTreeHostLinux::UpdateFrameHints()` works out Chromium's opaque region and
hands it to `UpdateWindowGlassHints()`. While the window is glass that makes, in whole DIP of the
widget:

- inside: the pixels whose middles lie in the frame's clip. For a restored window with the
  client's frame that is `GetRestoredClipRegion()`, inside the frame's shadow, with each rounded
  corner cut row by row (`round(r - sqrt(r² - (r - i - 0.5)²))` DIP of row `i`); maximized, tiled
  or with the system's frame it is the whole widget.
- pages: the web contents of each page shown (`ContentsContainerView::GetContentsBounds()`, inside
  the card's outline), less a square as large as the card's corner radius at each of its corners.
- opaque region: pages within inside, in pixels as the enclosed rects;
- blur region for either blurred mode: inside less the opaque region, in pixels as the
  enclosing rects. Rects in whole DIP come back from Wayland's conversion as they were, so
  no strip is left unblurred along a page's edge.

The squares keep the opaque region off the page's rounded corners whatever their radius; the blur
goes under them, and under the card's outline and the page's corners.

While the window isn't glass the host's region stays and the blur region is taken away.

The pages move without the host knowing: the sidebar slides, a split opens, the window's corner
setting changes. `WindowGlass` watches the browser view, the `MultiContentsView` and its pages
(bounds and visibility), and gives the platform window both regions again
(`PlatformWindow::SetOpaqueRegion()` and the extension; not the host's `UpdateFrameHints()`,
whose size constraints would go to the compositor on every frame of a slide). That happens in the
layout, before the frame is drawn, and Wayland takes the regions with that frame.

The frame view is watched too. When the widget's frame type changes it makes a new frame view
(`NonClientView::UpdateFrame()`), and the host's `UpdateFrameHints()` can run before that view's
first layout, while it is 0x0. The regions inside it came out empty then, and Wayland got a null
opaque region and a null blur region. Nothing moved the pages afterwards, so the window kept its
tint without the compositor's blur until the sidebar was hidden and shown again or the window was
resized. It showed on every start with a maximized window under niri (2026-12-18). A log in
`GetRegions()` showed the frame at 2048x1152, then 0x0 with empty regions, then no further hints.
The bounds the frame view gets in its first layout now bring the regions back.

### The corners

A window of glass is translucent to its edge, so its corners are what the frame's clip makes them.
`UpdateWindowGlassCorners()` makes each corner as round as the desktop rounds a window (the Window
corner radius setting, window-corners.md), and at least as round as Chromium's, all four of them:
the page card is concentric with that. A corner a page reaches without a card concentric with it,
as the page without Helium's rounded frame reaches the window's top and bottom right, keeps
Chromium's: the page is opaque there and the frame's edge goes around it as before. The frame's
shadow and its 1 px edge are painted around the clip (`PaintRestoredFrameBorderLinux()`), so they
follow the corners and no shadow is painted inside the window.

### One tint, nothing opaque under it

- The frame (`OpaqueBrowserFrameView::OnPaint()`) has no frame colour and no theme images; it
  paints its shadow and its edge, then the glass (`PaintWindowGlass()`): the sidebar's colour at
  the window's tint (below) in the clip, or in its bounds while maximized. Without the sheen and
  the rim: as large as the window they would wash out the sidebar.
- `ThemedBackground::PaintBackground()` paints nothing and `GetBackgroundColor()` has none, as with
  Helium's native frame materials. So the browser view's edge, the docked strip, the toolbar, the
  top container, the room around the page (`MultiContentsBackgroundView`), a side panel's frame,
  the bookmarks bar and a split's mini toolbar are transparent over the one tint.
- The page cards' shadows are painted around the cards alone (`PaintPageShadows()`), not under
  them.
- Rows, tiles and the address field take their washes over glass: `IsOnFrostedGlass()` is true in
  a window of glass outside the views that are glass of their own.
- The docked strip has no backdrop of its own: what is behind it is the desktop, blurred by the
  compositor.
- A sidebar put back from its card stays a floating card until it docks
  (`GetSidebarCardMorph()`, sidebar-hide.md), and the page makes room under it as it grows. Over
  that room the card's own backdrop would blur the window's translucent glass and tint it again,
  nearly opaque, so the desktop showed only once the strip docked, in one frame. While it docks
  into a window of glass, its layer blurs and its tint covers only the part of the card that still
  lies over a page card (`GetDockingCardGlass()`, `GetPageCards()`), and its sheen, rim and
  hairline fade with `GetSidebarCardLook()`. The window's glass shows in the room the page leaves as
  the page leaves it. The card follows the pages' bounds as well as its own, since the pages are
  laid out after it.
- The row of window controls that slides over the page (frameless.md) frosts the page under it as
  the floating sidebar does (`UpdateGlassOverPage()`): its layer blurs the part of the page cards
  under its row, which it tints, with a hairline along the row's lower edge. Beside the cards it
  is transparent and the window's glass shows, so nothing is tinted twice. The cards' tops under
  the row are not painted (`PaintPageCardTops()`): the page goes on under the frosted row.
- The top bar of "Hide the top bar too" is glass all over, in the shape of its background
  (`UpdateTopBarGlass()`): its layer blurs the page and the window's glass beside and above the
  card alike, and `PaintTopBarGlass()` paints the tint and the hairline along its lower edge. The
  card's top and its corners lie a few DIP under the bar's top edge; a bar that frosted the card
  alone showed them as a line across it, with the address field half above it. The backdrop takes
  in the window's translucent glass, through which the page would show sharp, so it is made opaque
  (`SetLayerBackdropOpaque()`, below). The bar paints no card top in any window: it slides over
  the card, whose top keeps its place (frameless.md).
- The top bar slides in as its top container grows from the window's top edge, a size on every
  frame. The container repaints at each size, and its glass is painted before
  `CustomCornersBackground::Paint()` looks at whether it is visible: in a window with a top border
  the layout hides the background until the bar is all in (`ConfigureTopContainerBackground()`).
  Otherwise its first frames had the blur without the tint, light grey and too vivid.
- An inactive window looks the same: the sidebar's colour doesn't change with activation.

### Window opacity

"Window opacity" (`zelium.glass_window_opacity`), a slider under "Window background", sets the
opacity of the window's tint, from 25% to 100% in steps of 1 (`GetWindowGlassLook()`). 100 is a
solid window. The default is 85: at the old presets' 40% to 76% the desktop
showed through too much of a window. A value outside the range counts as the
nearest end. Only the frame's tint takes it.
The floating sidebar card, the powerbar, the Ctrl+Tab preview and the bars that frost the page
under them keep the glass's own tint: they lie over a page, which can be as light or as busy as
anything.

The lower end keeps the sidebar's text readable over a desktop of middling brightness. Over a
mid-grey desktop (128), a tint of 24% over a dark surface and 22% over a light one put the text of
the sidebar at about 3.7:1 and 4.6:1 against it, and 25% gives a little more. A darker desktop keeps
the dark theme's text clearer, a lighter one the light theme's.

The slider (`settings-slider`) sets the pref at each step as it is dragged, and the frame takes
each value as the other prefs of the glass do (below). Each of its 76 stops is a `SliderTick`
labelled with its percent, which `cr-slider` shows over the knob while the pointer is on the
slider or drags it. With plain numbers as ticks that label was empty, and zelium's padding drew
it as a small blank box over the knob. The label is styled after Sonora's volume bubble
(webui-design.patch): a popover with a hairline border, 18 px above the track's middle, which
leaves 10 px of air over the knob, and no fade.

### Live

A change of the prefs reaches `UpdateWindowGlass()` through `GlassMaterialWatcher`, and a change of
the surface through `UpdateSidebarSurface()`; both work out whether the window is glass, give the
platform window its regions and have the widget take its colours again
(`Widget::ThemeChanged()`). A change of the window's state, frame, scale or size comes through the
host's `UpdateFrameHints()`; when the window starts or stops being glass there, it takes its
colours too and the frame repaints. Nothing changes in a `Layout()` but the regions.

### Known limits

- How strongly the desktop is blurred is the compositor's (KWin: System Settings > Desktop
  Effects > Blur); the glass sets the tint, and "Reduced blur quality" only the bars' and cards'
  own blur.
- `BrowserView::FrameColorsChanged()` gives the widget the sidebar's colour for what shows before
  the views paint. On Linux `DesktopWindowTreeHostPlatform::SetBackgroundColor()` does nothing, so
  none of it reaches a window of glass; it is left as it is (ui/color has no transparent colour
  id, and a new one builds every user of `ui/color` again).
- The text's colours stay those worked out over the opaque surface, as over the floating card.
- Without viewporter at a fractional scale Wayland's buffer scale is rounded up, and a region may
  be a DIP short at an edge.

### Trying it

On KDE Plasma 6.8, `WAYLAND_DEBUG=1` shows the bind and `set_blur_region`, and
`--vmodule=zelium_background_effect_manager=1` logs the capabilities. The nested KWin 6.3 of the
test VM has no `ext-background-effect`: there `--zelium-force-window-glass` shows the window
translucent without a blur, which is enough for the painting and the regions.

To check the KWin correction, compare the `wl_region.add` requests for the region passed
to `set_blur_region` with `xdg_surface.set_window_geometry` at 100%. On KDE the rectangles
should be those of another compositor with the geometry origin subtracted, e.g. (16, 10) for
a restored window with the standard shadow and (0, 0) when maximized. Page opacity hints
must match in both captures. Switching to Transparent clears the request with a null
region. Starting in Transparent needs no effect object for the window.

### What builds again

`wayland-blur` builds the Wayland platform (`ui/ozone/platform/wayland`, about 170 files: its
`wayland_object.h` and `wayland_surface.h` are widely included there) and links the components
that depend on `ui/platform_window` again. `window-glass` touches four of Chromium's files
(`browser_desktop_window_tree_host_linux.cc`, `browser_frame_view_linux.cc`,
`opaque_browser_frame_view.cc`, `themed_background.cc`) through hooks headers of their own, and
`browser_view.cc` does not build again.
