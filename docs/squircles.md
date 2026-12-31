# Squircles

Patch `squircles`. Most of the code is in `chromium/ui/views/zelium_squircle.{h,cc}`
(`views::SquircleRect`), `chromium/chrome/browser/ui/views/frame/zelium/corner_style.{h,cc}`
(the watcher) and `chromium/chrome/browser/ui/tabs/zelium/corner_style_prefs.h` (the pref).

A full squircle corner uses CSS's `superellipse(1.55)` and reaches 1.6 times as far along
each edge as the original circular corner. Short controls in Views ease towards a capsule as
their corners meet. The setting "Corner shape" (Settings > Appearance > Layout > Window) turns
them back into Chromium's circular corners, at once.

## History

On 2026-12-18 the setting changed nothing that could be seen, and iOS's corners became the goal.
Two other shapes were tried that day, on the
powerbar at 1x, and dropped:

- iOS's continuous corner (UIKit's `CALayerCornerCurve.continuous`, as Figma's corner smoothing at
  0.52): a circle of the same radius in the middle, with long flat tails. On the diagonal it is
  exactly where the circle is, and the tails are less than a pixel from the edges, so it
  looked the same as Round.
- `superellipse(2)` (CSS's `squircle`) with a radius 1.4 or 1.6 times the circle's: a quarter
  squarer on the diagonal, and visibly a squircle, but its flat start is a long pale stretch at 1x
  (below) that made the corners look slightly bitten. Hinted, keeping the curve on its edge for its
  first half pixel, it lost that stretch and with it the squircle, and looked like Round with a
  smaller radius.

The first release used `superellipse(1.45)` at 1.2 times the circular radius. At 1x its
diagonal differed from Round by less than a pixel on the powerbar. Making the exponent larger
alone flattened tab ends. The current version gives the curve more room along the straight
edges, including on short rows.

## The curve

`superellipse(K)` in CSS is the curve |x|^e + |y|^e = 1 with the exponent e = 2^K
(`Superellipse::Exponent()` in Blink). superellipse(1) is a circle and superellipse(2) is CSS's
`squircle`. zelium uses 1.55, so e = 2^1.55 = 2.928 (`SquircleRect::kSuperellipseParameter`).

Blink does not draw the exact curve. It draws each corner as two cubic Béziers that meet at 45°
(`ApproximateSuperellipseHalfCornerAsBezierCurve()` in
`third_party/blink/renderer/platform/geometry/path_builder.cc`). The first half runs from the start
of the corner, (0, 1) in the corner's own square, to its middle (h, h), where h = 0.5^(1/e). Its
control points come from a fitted formula, with s = log2(e):

```
slope    = p0 + (p6 - p0) * 0.5 * (1 + tanh(p5 * (s - p1)))
base     = 1 / (1 + exp(-slope * (0 - p1)))
logistic = 1 / (1 + exp(-slope * (s - p1)))
a        = (logistic - base) / (1 - base)
b        = p2 * exp(-p3 * s^p4)
control points (a, 1) and (h - b, h + b), end (h, h)
```

`p` holds seven constants, the same in Blink and in zelium. The second half is the same curve with
x and y swapped. `ContouredRect::Corner::MapPoint()` maps the corner's square onto the rect:
center + x * (outer - start) + y * (start - center). A rect's path starts at the start of the top
right corner and goes clockwise.

`zelium_squircle.cc` copies that code with the same constants and the same float and double steps
(`GetHalfCornerBezier()`). For e = 2.928, a = 0.3083, b = 0.1978 and h = 0.7892.

## How big a squircle corner is

`SquircleRect` decides each corner in DIP. Round, radii below 6 DIP and pill ends stay
circular. Otherwise, for a requested radius `r` and half the shorter side `m`:

- The reach along each edge is `min(1.6 r, m)` (`kRadiusScale`). This is what `radii()` and
  `GetExtents()` report. A radius of 20 reaches 32 DIP and crosses the diagonal about 9.5 DIP
  from the outer corner, compared with 8.3 DIP in Round. The powerbar's card asks for 16 in
  Squircle, which reaches 25.6 and crosses the diagonal 7.6 DIP from the corner, because its
  field alone is 52 DIP high and a longer reach changed the corner's shape between that card
  and the taller one with suggestions. Its rows' highlight asks for 11, which reaches 17.6, the
  card's reach less the rows' inset of 8.
- While `r / m` is at most 0.6 (`kFullSquircleShare`), the parameter is 1.55. It falls
  linearly to 1 at `r / m = 1` (`kRoundShare`). A parameter within 0.01 of 1 uses the
  rounded rectangle fast path. The reach stays independent of that interpolation so the
  corners of a 36 DIP tab with radius 11 reach 17.6 DIP along each edge.
- Compact tabs use a 7 DIP base radius in Squircle. Each bend reaches 11.2 DIP, leaving
  6.6 DIP of straight edge on a 29 DIP fill. The old 8 DIP base left just 3.4 DIP.
  Round keeps its 8 DIP radius. Comfortable and other sidebar controls keep their sizes.
- Expanded Essentials share one radius across the grid. At the default frame radius this
  gives 12 DIP docked. Floating tiles follow the card's curvature 8 DIP inside it
  (`zelium::GetConcentricRadius()`), giving 6 DIP in Squircle and 5 DIP in Round at the
  default. No tile goes under 6 DIP, the smallest squircle. See [tab rows](tab-rows.md).

`Inset()`, `Offset()` and `Scale()` keep each corner's kind, so a hairline inside a card and a card
drawn in pixels stay concentric with the card. `Concentric(rect, outer_radius, gap)` gives the
shape of something `gap` inside a card with corners of `outer_radius`. With circles that is the
radius `outer_radius - gap`. A squircle's corners are larger than their radius says, so the ones
inside it have to be as much larger: Concentric() makes the outer shape and insets it. That keeps
the gap along the edges, but the inset squircle crosses the diagonal 1.12 times the gap from the
outer one. `zelium::GetConcentricRadius()` gives the radius whose squircle crosses it at the gap,
for the Essentials tiles in the floating card.

`DrawSquircleRect()`, `CreateSquircleBackground()` and `CreateSquircleBorder()` replace
`DrawRoundRect()`, `CreateRoundedRectBackground()` and `CreateRoundedRectBorder()`. A shape whose
corners are all circles draws with `drawRRect`, as before. Fills and strokes are anti-aliased, and
a border is stroked half its width inside the edge.

A squircle is never stroked: `SquircleRect::Draw()` fills the band the stroke would cover
(`GetStrokePath()`, the shape outset and inset by half the width, even-odd), and the outline of the
page card (`ContentsContainerOutline`) and `SolidRoundRectPainter` fill it too. Skia's stroker
offsets the corner's Béziers in pieces, and along their flat start, where the curve leaves the
edge, a 1 px stroke had a pixel at 75 to 89% of its coverage every few pixels: the "clumps" the
user saw on the powerbar's edge on 2026-12-18. The filled band has the ramp of a fill.

A 1 px line spreads across two rows where a curve first leaves a straight edge. Opposing
dark and light lines can cancel there. The powerbar keeps both lines to separate the card from the
page. Other squircle glass uses a single rim on dark surfaces and a single hairline on
light ones. Under the powerbar's lines, its tint replaces its shadow in one antialiased pass, so
no page shows through between them. See [glass](glass.md).

The mask of an Essentials tile supplies its outer contour. Once the mask matches the
tile, its well or plate fills to the bounds and clips out only the inside of the border.
Applying the outer shape twice would square its coverage at the edge. A split has no
mask and supplies its own outer path.

On a Compact squircle tab the top of the fill coincides with the view's clip.
The mask supplies that edge once. The fill and the outer edge of the glass rim paint
through the upper corners under the mask. The inner rim follows the full squircle.
The lower corners still need their own curve because the fill ends 1 DIP above
the bottom of the view.

Comfortable leaves 1 DIP above and below the fill. With raised squircle tabs,
`PaintSidebarRow()` snaps both edges of the fill to pixel boundaries using the
canvas's vertical scale. At 125% a 38 DIP row can occupy 48 pixels. Leaving the
gap at 48/38 pixels splits the straight highlight between two rows of pixels
while the corners still reach full brightness. On glass at fractional scales,
the inner edge uses `GetConcentricRadius()` to keep the rim close to 1 DIP
around the bend. An ordinary inset makes it about 11% wider on the diagonal.

For a dark plate or raised tab, the highlight uses a difference clip against a copy
shifted down by one DIP.

A layer's fast rounded corners can only clip circles. `TabView` passes its size and radius
to `GetEnclosingCircularRadius()` so the enclosing circle is measured on the same Béziers
as the tab or tile, including the reduction in curvature on short controls.

## The setting

`zelium.corner_style` (`zelium::kCornerStylePref`), an integer profile pref. Its values are those
of `zelium::CornerStyle`: 0 is Squircle (the default), 1 is Round, and any other value counts as
Squircle. It is registered with the window corner radius (`tab_strip_prefs.h`) and allowed in
`zelium_prefs.h`. The setting sits under Window, next to "Window corner radius".

The style in force is one for the whole browser, as the tab row style is:
`views::SquircleRect::SetUsesSquircles()`. `zelium::WatchCornerStyle()` (`corner_style.cc`) sets it
from the profile's pref for each window, and when the pref changes calls `Widget::ThemeChanged()`.
That does three things:

- Everything zelium paints works its corners out as it paints, so a repaint is enough.
- `TabView::OnThemeChanged()` takes its clip path and its layer's corners again (`squircles.patch`).
  When the grid radius changes without a resize, an Essentials tile updates its clip and
  enclosing layer radius after paint (`essentials_tile.cc`).
- The window's WebContents are told their colors changed, and each WebUI page loads
  `chrome://theme/colors.css` again (`ColorChangeHandler`). `ThemeSource::SendColorsCss()` adds the
  corner style to that sheet (`zelium::GetCornerStyleCss()`, `zelium_corner_style_css.h`):
  `--zl-corner-shape` and `--zl-corner-scale` on `html:not(#z)`, which outranks the tokens' `html`.
  An open Settings page changes its corners once it has loaded the sheet again.

A window of another profile takes the other style the next time it paints.

## WebUI

`zelium_tokens.css` has `--zl-corner-shape: superellipse(1.55)` and `--zl-corner-scale: 1.6` as
defaults, for pages that don't load colors.css, and `GetCornerStyleCss()` gives the same, or
`round` and 1. `--zl-radius-md`, `-lg` and `-xl` are `6px`, `10px` and `12px` times the scale.
`--zl-radius-sm` stays 4 px.

Every rule with a radius of 6 px or more adds `corner-shape: var(--zl-corner-shape);` next to it:

- in cr_elements: buttons, icon buttons, inputs, selects, chips, dialogs, action menus, toasts,
  tooltips, the slider's label, tabs, the toolbar's search field, nav menu items and actionable
  rows;
- the cards and rows of Settings, Extensions, Downloads, History and Bookmarks, which use
  `--cr-card-border-radius` or `--zl-row-radius`;
- zelium's own sheets: the card groups of Settings (`zelium_cards.ts`), hints, chips, the layout
  pictures, and the Downloads, History and Extensions overrides.

A hard-coded radius of 6 px or more is multiplied by `--zl-corner-scale`, as in
`calc(8px * var(--zl-corner-scale))`. Pills (`999px`, `9999px`), circles (`50%`), toggles,
checkboxes (4 px), avatars and radii under 6 px have no `corner-shape` and stay round.

The layout picture in Settings (`layout_miniature.css`) draws the Essentials, the tab rows, the page
card, the floating sidebar and the address field as squircles, as the browser does. Only the window
stays round: the desktop rounds it.

## What has squircle corners

Painted by zelium (`chromium/`):

- tab rows, flat and with depth: the fill, the highlight and the hairline (`sidebar_surface.cc`);
- Essentials tiles: plate, well, hover, the active tile and its tinted rim, splits, the drop slots
  and the outline of a full grid (`essentials_tile.cc`, `essentials_grid.cc`);
- the workspace switcher's plates and its plus button (`workspace_switcher.cc`). A button too narrow
  for its radius becomes a pill and stays round;
- the workspace header's plate, its actions button (concentric with the plate), and the creation
  form's name field and icon ring (`workspace_strip_views.cc`);
- the pin reset button's plate and its minus plate (`pin_reset_button.cc`);
- the plates of toolbar items being dragged between zones (`sidebar_toolbar_zones.cc`). A round
  button's plate stays round;
- the powerbar's card, with its shadow (`powerbar_panel.cc`);
- the Ctrl+Tab preview: the card with its shadow, the selection and the thumbnails, concentric
  (`tab_cycle_preview.cc`);
- the page card's shadow, its cutout from the shadow on glass, the strips that join its top to the
  sidebar and its outline (`sidebar_surface.cc`), and the corner squares `window_glass.cc` leaves
  out of the opaque region;
- the powerbar's placeholder in the toolbar, in the address field's shape (`powerbar_panel.cc`).

In Chromium's files (`squircles.patch`):

- `VerticalTabStyleViews::GetPath()`, the clip and hit-test path of a vertical tab, in DIP and in
  pixels;
- `TabView`: the layer's enclosing radius and a new clip on a theme change;
- omnibox and powerbar result rows (`OmniboxResultView::GetPopupCellBackground()`);
- `ThemeSource::SendColorsCss()`, for the pages;
- the page card, and every other web contents with rounded corners, through a mask (below);
- `ContentsContainerOutline`, the page card's outline and the border of a captured tab;
- Views' own shapes, below.

Left alone:

- small shapes: tree count badges (pills) and chevrons (4 DIP), the dark favicon plate (5 DIP),
  bars, dots and equalizer bars.
- the powerbar's input row, which is the card's own colour. Its placeholder in the toolbar is the
  address field's shape.

## The page card

A web contents is in a `NativeViewHost`, whose native view's layer clips it with rounded corners,
which `ui::Layer` only draws as circles. `ApplySquircleMask()` (`zelium_squircle_mask.{h,cc}`)
gives the layer a mask layer instead: a `ui::LayerTextured` as large as the layer that paints its
`SquircleRect` in black, and the layer keeps no rounded corners of its own.
`NativeViewHostAura::ApplyRoundedCorners()` calls it for every host whose corners are exact (not
`kNativeViewHostFastRoundedCornersKey`), so the side panel's web views and the omnibox popup's
WebUI get it.

The page card's page has no corners of its own: it takes those of `ContentsWebView`'s layer, the
solid layer of the background that shows where the page has no frame yet, which the page's layer
is in (`NativeViewHostAura::AttachNativeView()` adds it to the host's layer, a child of the web
view's). `ContentsWebView::SetBackgroundRadii()` gives that layer a mask through
`ApplySquircleMaskToOwnLayer()`, which follows the layer as the view is resized, or in the Round
style circular corners that are not fast rounded corners, and `ContentsContainerView` gives the
page none. One clip for both: clipped each on its own, each edge pixel of the page let the
background show through, by up to a quarter where the two covered half of it. Until 2026-12-18
the background had a fast rounded corner of the card's radius, a circle, which a squircle lies
inside, under a page with a mask of its own: on glass the page's corners had a white rim, and in the
Round style a fainter one.

- The mask is a property of the view that owns it (the host, or the web view),
  `views::SquircleMask`. It repaints only when the layer's size, the radii or the corner style
  change. `SetMaskLayer()` hands it the layer's device scale factor.
- In the Round style, under 6 DIP and for a pill the layer gets circular corners of its own
  instead. `NativeViewDetaching()` destroys a host's mask with the native view it was on.
- `CornerStyleWatcher::Update()` (`corner_style.cc`) sets every host's radii again and repaints
  the web view's mask (`RefreshNativeViewCorners()`), so the page switches between the two styles
  live.
- The scrim over the page while a tab-modal dialog is open takes the card's shape the same way
  (`ScrimView::SetRoundedCorners()`).

What is drawn around the page takes the same `SquircleRect(card, radius)`, so no corner shows a
gap:

- `PaintPageShadow()` draws the shadow from it. On glass, `PaintPageShadows()` cuts the card out of
  the shadow with the squircle's path.
- `PaintPageCardTops()` joins the card to the sidebar with the squircle's path, and strokes its
  outline half a hairline inside it.
- `ContentsContainerOutline::GetPath()` is the squircle, mirrored in RTL. The outline, and the
  border of a captured tab that is drawn from the same path, follow it.
- `window_glass.cc` leaves the card's corners out of the opaque region. A corner square's side is
  how far the corner's curve reaches along the edges (`GetExtents()`), up to 1.6 times the card's
  radius.

## The floating sidebar card

`CustomCornersBackground` paints the floating card (`custom_corners_background.cc`, in
`glass.patch`). While the strip floats, the view has `kFloatingStripGlassKey`, and
`zelium::GetFloatingCardShape()` turns its rect and radii into a `SquircleRect`:

- `GetBackgroundPath()` returns its path, which the fill is painted in. The frosted paint takes
  the same squircle (`PaintFrostedBackground()`), with its edge following that contour.
- `FloatingStripGlass::Update()` takes the backdrop blur's bounds from the same path, so the blur
  stays inside the card and nothing reaches the shadow band of a CSD window.
- `PaintFloatingCardOutline()` strokes the outline half the stroke inside the squircle (a filled
  band, above). A side without an outline is clipped out of the stroke.

Docked, the strip has no such key and paints Chromium's shape. The floating card's shadow is still
a circular nine-patch, but its hole has the radius of the squircle's reach (`GetExtents()`), not
the card's radius. A squircle corner lies inside the circle of its own radius, and that hole left
the page unshadowed between the two: a light crescent on each corner of the card over a light
page (seen 2026-12-18). The circle of the reach lies inside the
squircle, so the card covers the sliver of shadow left under its corners.

## Views' own shapes

`squircles.patch` changes the shapes Views draws for everyone. Every one of them goes through
`SquircleRect`, so a corner under 6 DIP, a pill and the Round style stay what Chromium drew.

- `RoundedRectBackground` and `RoundedRectBorder` (`background.cc`, `border.cc`), which
  `CreateRoundedRectBackground()` and `CreateRoundedRectBorder()` make.
- `BubbleBorder` and `BubbleBackground`: the shadow, the stroke and the fill of bubbles, menus
  that use them and the omnibox popup.
- `SolidRoundRectPainter` (`painter.cc`): the address field's background, which
  `LocationBarView::CreateRoundRectBackground()` makes, and the omnibox popup's cutout. Its corners
  are decided in DIP and drawn in pixels.
- `HighlightPathGenerator::GetHighlightPath()`: a round rect's highlight path is its squircle.
  - The ink drop's mask follows that path. A layer's fast rounded corners are circular, so
    `InkDropHost::AddInkDropClip()` masks a squircle path. It still gives the layer its clip, with
    the circular corners that enclose the squircle (`GetEnclosingCircularRadius()`): at 1.25 the
    mask alone let the edge column of a pressed ripple through as a strip beside the icon
    (`docs/bubbles.md`). A generator whose own path is a round rect, as the address field's icons'
    is, gets the clip alone.
  - `FocusRing` needs a round rect (`GetRingRoundRect()` checks `isRRect`). When a generator's path
    is not usable, the ring takes the round rect the generator made it from (`GetSquircleBase()`),
    and `DrawRing()` draws the squircle of that round rect grown by the ring's offset, concentric
    with the view's. The exported `views::GetHighlightPath()` keeps the squircle for the ink drop.
- `RoundedOmniboxResultsFrame`: the host of the popup's contents has the squircle mask instead of
  its layer's 12 DIP corners. The mask is applied again with each `Layout()`.

## Left round

- The window's outer corners, which the desktop rounds (KWin, Hyprland), and the window frame.
- A layer's fast rounded corners where a clip is enough, as `ClipViewToBackground()` for the tab
  organizer's panel.
- What Chromium draws with its own `DrawRoundRect()` calls outside the classes above.
- Native menus: the card, its hairline, its blur region and the hover fill of a row
  (`MenuCardBackground`, `MenuScrollViewContainer::UpdateCardBlurRegion()`,
  `MenuItemView::PaintBackground()`). At a scale of 1 or 1.25 a 10 DIP squircle's long start
  smeared the 1 px hairline across two pixels for several rows, and the 6 DIP fill of a row had a
  shelf of pixels at three quarters before its curve. The corners looked uneven on
  2026-12-18, and the menus went round rather than take the other fixes.
  The bubble border paints after the card, so its shadow, clipped around a squircle, would lie
  over the card's corners up to 0.63 DIP in. `MenuScrollViewContainer` sets
  `views::kCircularCornersKey`, and `BubbleBorder::Paint()` then draws the shadow around the
  card's circles.
