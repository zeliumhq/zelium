# Squircles

Patch `squircles`. Most of the code is in `chromium/ui/views/zelium_squircle.{h,cc}`
(`views::SquircleRect`), `chromium/chrome/browser/ui/views/frame/zelium/corner_style.{h,cc}`
(the watcher) and `chromium/chrome/browser/ui/tabs/zelium/corner_style_prefs.h` (the pref).

The corners zelium draws are squircles, the shape Zen gives its tabs and cards. Each corner is a
quarter of a superellipse, the corner CSS draws for `corner-shape: superellipse(1.45)`. A WebUI
card with that `corner-shape` has the same outline as one drawn in Views. The setting
"Corner shape" (Settings > Appearance > Layout > Window) turns them back into Chromium's circular
corners, at once.

## The curve

`superellipse(K)` in CSS is the curve |x|^e + |y|^e = 1 with the exponent e = 2^K
(`Superellipse::Exponent()` in Blink). superellipse(1) is a circle and superellipse(2) is the
"squircle" of iOS. zelium uses Zen's 1.45, so e = 2^1.45 = 2.732.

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

`zelium_squircle.cc` copies that code with the same constants and the same float and double steps.
`SquircleRect::GetSuperellipsePath()` builds exactly what Blink builds for
`border-radius: <radii>; corner-shape: superellipse(1.45)`. For e = 2.732, a = 0.2780,
b = 0.2066 and h = 0.7759. The two Béziers stay within 0.0009 of the radius from the true
superellipse.

## How big a squircle corner is

At the same radius, a superellipse reaches further into its corner than a circle does. Along the
diagonal its curve is 0.317 r from the corner, a circle's is 0.414 r. So a squircle corner is drawn
with a fifth more radius (`SquircleRect::kRadiusScale`, 1.2). Its middle then comes back close to
where the circle's was (0.034 r further out, 0.006 r further in elsewhere), and the curve starts
earlier along the edges, which is the softness a squircle is for. The WebUI tokens get the same
scale (`--zl-corner-scale`).

A `SquircleRect` decides every corner once, when it is made, in DIP:

- In the Round style, a corner is a circle of the radius asked for, as before.
- A corner smaller than 6 DIP (`kMinRadius`) stays a circle. At that size the two shapes differ by
  less than a pixel.
- A pill's ends and a circle stay round: a radius of half the shorter side, or within half a DIP of
  it. A superellipse of that size is a blob, and a larger one does not fit.
- Any other corner is a superellipse of `min(r * 1.2, half the shorter side)`.

`Inset()`, `Offset()` and `Scale()` keep these decisions, so a hairline inside a card and a card
drawn in pixels stay concentric with the card. `Concentric(rect, outer_radius, gap)` gives the
shape of something `gap` inside a card with corners of `outer_radius`. With circles that is the
radius `outer_radius - gap`. A squircle's corners are larger than their radius says, so the ones
inside it have to be as much larger: Concentric() makes the outer shape and insets it.

`DrawSquircleRect()`, `CreateSquircleBackground()` and `CreateSquircleBorder()` replace
`DrawRoundRect()`, `CreateRoundedRectBackground()` and `CreateRoundedRectBorder()`. A shape whose
corners are all circles draws with `drawRRect`, as before. Fills and strokes are anti-aliased, and
a border is stroked half its width inside the edge.

A layer's fast rounded corners can only clip circles. A tab or tile with a layer clips with
`GetEnclosingCircularRadius()`, 0.76 of the squircle's radius. Measured on the Béziers, a circle of
0.765 r lies outside the superellipse of radius r at every angle, so the clip never cuts the
squircle that the clip path and the fill draw.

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

`zelium_tokens.css` has `--zl-corner-shape: superellipse(1.45)` and `--zl-corner-scale: 1.2` as
defaults, for pages that don't load colors.css. `--zl-radius-md`, `-lg` and `-xl` are
`6px`, `10px` and `12px` times the scale. `--zl-radius-sm` stays 4 px.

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

The layout picture in Settings draws the Essentials and the tab rows as squircles. The window, the
page card, the floating sidebar and the address field stay round, as they are in the browser.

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
  (`tab_cycle_preview.cc`).

In Chromium's files (`squircles.patch`):

- `VerticalTabStyleViews::GetPath()`, the clip and hit-test path of a vertical tab, in DIP and in
  pixels;
- `TabView`: the layer's enclosing radius and a new clip on a theme change;
- menus: the card and its hairline, drawn on whole pixels as before (`MenuCardBackground`), and the
  hover fill of an item;
- omnibox and powerbar result rows (`OmniboxResultView::GetPopupCellBackground()`);
- `ThemeSource::SendColorsCss()`, for the pages.

Left alone:

- small shapes: tree count badges (pills) and chevrons (4 DIP), the dark favicon plate (5 DIP),
  bars, dots and equalizer bars.
- the powerbar's input row, which is the card's own colour. Its placeholder in the toolbar is the
  address field's shape.

## Not yet: Phase 4

These stay circular for now:

- **The page card**, with `PaintPageShadow()`, `PaintPageCardTops()` and
  `ContentsContainerOutline`. They are matched to the circle the web contents' layer clips to
  (`docs/window-corners.md`). A squircle shadow or outline around a circular page would show the
  gap.
- **The floating sidebar card.** It sits corner to corner over the page card, with the page card's
  inset and radius (`tab-rows.md`). It is painted by Chromium's `CustomCornersBackground` and
  clipped by its layer. Changing it alone would break that match.
- What Chromium paints: the address field (`LocationBarView`) and the powerbar's placeholder that
  copies it, the omnibox popup (`RoundedOmniboxResultsFrame`), focus rings and ink drops
  (highlight paths), the hover of the vertical new-tab button, bubbles and the window frame.
- The window's outer corners, which the desktop rounds (KWin, Hyprland).

Phase 4 is meant to give the page card squircle corners; its shadow, outline and the floating card
then follow it.
