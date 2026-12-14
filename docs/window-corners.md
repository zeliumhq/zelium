# Window corners

Patch `linux-ui` (the `window-corners` patch until 2026-12-14), code in
`chrome/browser/ui/views/frame/zelium/window_corners.{h,cc}`.

## The problem

A desktop may round the window's corners far more than Chromium's own frame does: the
"Rounded Corners" KWin effect (default 20), Hyprland's `decoration:rounding`, niri's
`geometry-corner-radius`. zelium has two cards 8 DIP inside the window's edges: the floating tab
strip of compact mode (radius 8) and the page card (radius 10). In a corner of radius 20 or more
a card with a corner of 8 looks wrong: its corner nearly touches the window's curve while its
edges are 8 away. The user reported it on 2026-12-10 with a screenshot from KDE Plasma with that
effect ("у меня сильно большой угол скругления … выглядит не супер").

## What a browser can know

Nothing, in general:

- No Wayland protocol tells a client how the compositor rounds its window. (The corner-radius
  protocol proposed for xdg-shell in 2025 goes the other way: the client tells the compositor.)
- A client can't see what the compositor made of its window, and on Wayland doesn't know where
  the window is on the screen. Inside its own buffer the corners are always square.
- Measuring from a screenshot (paint the corner a marker colour, ask the screenshot portal,
  fit a circle) was considered and dropped on 2026-12-10: it saves choosing one number once per
  machine, and costs a permission prompt, many silent ways to be wrong (night light, HDR,
  fractional scale, an obscured corner, no portal) and code that can't be tested here.

So the radius is a setting.

An automatic value, which read the configuration of the "Rounded Corners" KWin effect from
kwinrc, was built on 2026-12-10 and taken out the same day at the user's word ("убери нахуй
автоматический режим пожалуйста. давай поставим по умолчанию 20 пх"). It could only ever know
that one effect, and guessed at whether the effect was installed.

## The setting

`zelium.window_corner_radius` (`prefs::kZeliumWindowCornerRadius`), integer, profile pref, not
synced. Settings > Appearance > Layout > "Window corner radius" (shown for the vertical layout,
the only one with these cards): 0 to 40 px. Any other value up to 40 can be put in the pref by
hand; the menu then shows it as custom. 40 is the most it is taken for
(`kMaxWindowCornerRadius`): what is in a card's corner has no room of its own there, and was
looked at up to a card radius of 24.

- The default is 20 (`kDefaultWindowCornerRadius`), that of the KWin effect the user has: the
  floating tab strip and the page card have a radius of 12 out of the box, on every desktop. In
  a window with square corners that is a slightly rounder card than Helium's, nothing worse.
- A maximized or fullscreen window has square corners whatever the pref says. Not a tiled one:
  the tiling compositors round tiled windows, and Chromium knows a tiled window only on
  Wayland. The KWin effect leaves a quick-tiled window square by default, and the cards keep
  their radius there.
- A negative value, which the build with the automatic value could store, is taken as the
  default.

It is a profile pref, as Helium's layout prefs are, though the radius is the desktop's: another
profile, and a Guest window, has its own value. Incognito reads the profile's.

## What follows the radius

`GetRadiusInWindowCorner(browser_view, gap, own_radius)` = `max(0, radius - gap)`: the corner
concentric with the window's for a card `gap` inside its edges, down to a square one. In a
maximized or fullscreen window, which has no rounded corner to follow, it is `own_radius` but
no more than that: `min(own_radius, max(0, radius - gap))`.

- The page card and the panes of a split: gap `kPageCardInset` (8), own radius
  `kPageCardRadius` (10). `ContentsContainerView` keeps the radius it was rounded with and takes
  a new one in `UpdateBorderAndOverlay()`; the card's shadow on the surface is painted with it.
- The floating tab strip (`FloatingStyle::kDetached`), hidden or in compact mode: the page
  card's radius (`GetFloatingSidebarCornerRadius()`), as it is as far from the window's edges
  (`kZenModeVTSPadding`, 8), with nothing added: the two meet corner to corner under a bar across
  the top. Its shadow has the same radius. See tab-rows.md for the tiles in its corners.
- The bar with the window buttons that slides over the page rounds what shows of the page card
  under it with the card's radius, and paints the card's outline and shadow there
  (compact-layout.md). So does the toolbar on top when it hides with the sidebar and slides over
  the page (frameless.md).

The cards had at least their own radius until 2026-12-12: every setting up to 18 gave the page
card Helium's 10, and 0 left the "rounded frame" rounded (the user, "почему corner radius 0 все
равно не 0? конкретно для rounded frame around the window"). A square window has square cards
now. A maximized window keeps Helium's 10 unless the setting gives less, so a square setting
stays square there too and the default one is as before.

All four corners of a card get the radius, also those not in a corner of the window: a card with
two kinds of corners looks broken.

Not touched: Helium's own `GetSystemWindowRadius()` users (side panel, drop target, the
horizontal layouts), which keep 8; the frame Chromium draws itself.

`WindowCornersWatcher` (a property of the `BrowserView`) watches the pref, the view's bounds and
the widget's show state, and when the pref or whether the window has square corners changed
has the page card's frame updated
and the browser view laid out. Bounds and state are looked at in a posted task: they change in the
middle of a layout, in either order.

## Verified

In the VM (sway, Wayland, 2026-12-10):

- With the automatic value still there: the row in Settings sets the pref; with 32 px the floating
  tab strip and its shadow have a radius of 24, and the strip's first row and foot still fit; the
  page card follows.
- Without it: a profile that never set the pref shows "20 px" in a menu of plain values, and its
  floating tab strip has a radius of 12.

Not verified: a real KDE session with the effect, a maximized or fullscreen window, a split view,
a display scale other than 1, X11; without the automatic value, the page card and a profile with
a stored value. The version with the automatic value was reviewed by Claude Opus in place of
Gemini 4 Neon, whose quota ran out on 2026-12-10; this one by Claude Sonnet 5.5, which the user
named for the time Neon is out.
