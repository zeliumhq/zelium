# Squircles

Patch `squircles`. Most of the code is in `chromium/ui/views/zelium_squircle.{h,cc}`
(`views::SquircleRect`), `chromium/chrome/browser/ui/views/frame/zelium/corner_style.{h,cc}`
(the watcher) and `chromium/chrome/browser/ui/tabs/zelium/corner_style_prefs.h` (the pref).

The corners zelium draws are squircles as iOS draws them: UIKit's continuous corners
(`CALayerCornerCurve.continuous`, SwiftUI's `RoundedRectangle(style: .continuous)`). WebUI pages
draw the closest superellipse CSS has. The setting "Corner shape" (Settings > Appearance > Layout >
Window) turns them back into Chromium's circular corners, at once.

Until 2026-12-18 they were Zen's `superellipse(1.45)` with a radius a fifth larger. That stayed
within 0.05 r of the circle it replaced, the same as a circle is from iOS's corner: on an 8 to
11 DIP tab row less than half a pixel, so the setting changed nothing anyone could see (the user:
"как будто они абсолютно не меняют корнеры"). They asked for the corners iOS has.

## The curve

A continuous corner of radius r is a circular arc of radius r in its middle, between two cubic
Béziers whose curvature grows from 0 where the curve leaves the edge to 1/r where it meets the
arc. The curve leaves each edge about 1.52 r from the corner, where a circle leaves it at r, and its
middle is where the circle's is. Apple doesn't publish it. PaintCode measured the Béziers of
UIKit's rounded rect in 2013 ("Code for iOS 7 rounded rectangles"): each corner leaves the edge
at 1.52866 r, and every control point is a fixed multiple of r. iOS 26 (Liquid Glass) and iOS 27
kept the curve; iOS 26 added rules for which radius a shape gets (below).

zelium builds the corner as Figma's corner smoothing does (its article "Desperately seeking
squircles", figure 11.1; the construction of MartinRGB's approximation and the figma-squircle
libraries), which makes it a family: smoothing ξ in [0, 1], 0 a circle. With p = (1 + ξ) r, an
arc of θ = 90° (1 − ξ), and

```
arc   = sin(θ / 2) · r · √2          the arc's extent along each edge
α     = (90° − θ) / 2
c     = r · tan(α / 2) · cos(45° ξ)
d     = c · tan(45° ξ)
b     = (p − arc − c − d) / 3
a     = 2 b
```

the corner runs, in its own frame (u along the edge the outline comes in on, v along the one it
leaves on, both from the corner): from (p, 0) a cubic with control points (p − a, 0) and
(p − a − b, 0) to (d + arc, d) on the circle about (r, r); the arc to (d, d + arc), drawn as a
conic through the point on the diagonal where the arc's tangents meet; and the mirror image of the
first cubic to (0, p). `SquircleRect::kSmoothing` is 0.52, the ξ whose curve is nearest to
PaintCode's: within 0.0087 r of it everywhere. Figma's slider calls 60% "iOS"; 0.6 is 0.034 r
away, further than 0.52.

Measured on these curves, for r = 1:

| | from the circle of r | from UIKit's corner |
| --- | --- | --- |
| circle of r | 0 | 0.050 |
| zelium until 2026-12-18 (superellipse(1.45), 1.2 r) | 0.050 | 0.045 |
| continuous, ξ = 0.52 | 0.049 | 0.009 |
| CSS `superellipse(1.68)`, 1.52 r | | 0.015 |

So a continuous corner is about 5% of its radius away from a circle, at most: half a pixel on a
tab row, a pixel on the powerbar's 20 DIP card. That is the iOS corner; it shows on large radii
and on a 3x phone, and is a softness rather than a new shape on a desktop at 1x.

## How big a corner is

A continuous corner of radius r is drawn with radius r: its middle is the circle's, as in UIKit,
where `cornerRadius` means the same for both curves. It lies inside the circular corner of the same
radius everywhere (measured), and takes up to 1.52 r of each edge (`GetExtents()`).

A `SquircleRect` decides every corner once, when it is made, in DIP:

- In the Round style, a corner is a circle of the radius asked for, as before.
- A corner smaller than 6 DIP (`kMinRadius`) stays a circle. At that size the two shapes differ by
  a third of a DIP.
- Any other corner is continuous, of `min(r, half the shorter side)`.

Where an edge is too short for both of its corners to reach 1.52 r along it, the two are smoothed
less, sharing the room the edge has beyond their radii in proportion to what they asked for
(Figma's budget). A pill's ends, of half the shorter side, have no such room and are circles, as
iOS 26's capsules are; a card a little longer than its corners is a little less smooth.
`GetPath()` works the smoothing out from the rect and the radii as they are then.

`Inset()`, `Offset()` and `Scale()` keep each corner's kind, so a hairline inside a card and a card
drawn in pixels stay concentric with the card. `Concentric(rect, outer_radius, gap)` gives the
shape of something `gap` inside a card with corners of `outer_radius`: the radius
`outer_radius - gap`, iOS 26's rule for concentric shapes (WWDC25 "Get to know the new design
system": "concentric shapes calculate their radius by subtracting padding from the parent's").

`DrawSquircleRect()`, `CreateSquircleBackground()` and `CreateSquircleBorder()` replace
`DrawRoundRect()`, `CreateRoundedRectBackground()` and `CreateRoundedRectBorder()`. A shape whose
corners are all circles draws with `drawRRect`, as before. Fills and strokes are anti-aliased, and
a border is stroked half its width inside the edge.

A squircle is never stroked: `SquircleRect::Draw()` fills the band the stroke would cover
(`GetStrokePath()`, the shape outset and inset by half the width, even-odd), and the outline of the
page card (`ContentsContainerOutline`) and `SolidRoundRectPainter` fill it too. Skia's stroker
offsets the corner's Béziers in pieces, and along their flat start, where the curve leaves the
edge, a 1 px stroke had a pixel at 75 to 89% of its coverage every few pixels: the "clumps" the
user saw on the powerbar's edge on 2026-12-18. The filled band has the ramp of a fill, the round
corner's, a little longer.

A 1 px line still spreads over two rows of pixels where any corner leaves its edge, as
anti-aliasing does: for 7 px with a continuous corner of radius 20 at 100%, for 6 px with the
circle. The glass's hairline and rim, a dark and a light line side by side, blur into each other
there. At 200% the stretch is half as long, in pixels half the size.

A layer's fast rounded corners can only clip circles. A tab or tile with a layer clips with
`GetEnclosingCircularRadius()`: the corner's own radius, since the continuous corner lies inside
that circle, so the clip never cuts what the clip path and the fill draw.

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
  An Essentials tile in a corner of the floating card posts its own clip from its next paint
  (`essentials_tile.cc`).
- The window's WebContents are told their colors changed, and each WebUI page loads
  `chrome://theme/colors.css` again (`ColorChangeHandler`). `ThemeSource::SendColorsCss()` adds the
  corner style to that sheet (`zelium::GetCornerStyleCss()`, `zelium_corner_style_css.h`):
  `--zl-corner-shape` and `--zl-corner-scale` on `html:not(#z)`, which outranks the tokens' `html`.
  An open Settings page changes its corners once it has loaded the sheet again.

A window of another profile takes the other style the next time it paints.

## WebUI

CSS has no continuous corner: the CSS working group chose superellipses for `corner-shape` over
Apple's curve (csswg-drafts #10993). The closest one, fitted to UIKit's corner, is
`superellipse(1.68)` with a radius 1.52 times the circle's: it leaves the edges where the
continuous corner does and stays within 0.015 r of it (the table above). `zelium_tokens.css` has
`--zl-corner-shape: superellipse(1.68)` and `--zl-corner-scale: 1.52` as defaults, for pages that
don't load colors.css, and `GetCornerStyleCss()` gives the same, or `round` and 1. `--zl-radius-md`,
`-lg` and `-xl` are `6px`, `10px` and `12px` times the scale. `--zl-radius-sm` stays 4 px.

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
- menus: the card and its hairline, drawn on whole pixels as before (`MenuCardBackground`), and the
  hover fill of an item;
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
inside, under a page with a mask of its own: on glass the page's corners had a white rim (the
user's screenshot, "что здесь за белая залупа на rounded frame?"), and in the Round style a
fainter one.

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
  how far the corner's curve reaches along the edges (`GetExtents()`), up to 1.52 times the card's
  radius.

## The floating sidebar card

`CustomCornersBackground` paints the floating card (`custom_corners_background.cc`, in
`glass.patch`). While the strip floats, the view has `kFloatingStripGlassKey`, and
`zelium::GetFloatingCardShape()` turns its rect and radii into a `SquircleRect`:

- `GetBackgroundPath()` returns its path, which the fill is painted in. The frosted paint takes
  the same squircle (`PaintFrostedBackground()`), concentric for its rim and hairline.
- `FloatingStripGlass::Update()` takes the backdrop blur's bounds from the same path, so the blur
  stays inside the card and nothing reaches the shadow band of a CSD window.
- `PaintFloatingCardOutline()` strokes the outline half the stroke inside the squircle (a filled
  band, above). A side without an outline is clipped out of the stroke.

Docked, the strip has no such key and paints Chromium's shape. The floating card's shadow is still
the circular nine-patch; it is blurred too much for the difference to show.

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
  - The ink drop's mask follows that path. `InkDropHost::AddInkDropClip()` only clips with a
    layer's fast rounded corners when the shape is a round rect, so a squircle is masked.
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
