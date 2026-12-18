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
- It is taken in every state of the window, maximized and fullscreen too, though no desktop is
  known to round those: it is also how round the user wants the cards, and the setting must
  visibly do something where they use the browser. See "Maximized and fullscreen" below.
- A negative value, which the build with the automatic value could store, is taken as the
  default.

It is a profile pref, as Helium's layout prefs are, though the radius is the desktop's: another
profile, and a Guest window, has its own value. Incognito reads the profile's.

## What follows the radius

`GetRadiusInWindowCorner(browser_view, gap)` uses exact Euclidean concentricity (`radius - gap`)
once `radius >= 2 * gap` (16 for an 8 DIP gap), and scales proportionally (`round(radius / 2)`)
between 0 and `2 * gap` so small rounded windows (such as 8 px on Windows 11) keep gentle rounded
cards instead of collapsing to 0 px squares while `0` stays strictly square, whatever the window's
state.

- The page card and the panes of a split: gap `kPageCardInset` (8). `ContentsContainerView` keeps
  the radius it was rounded with and takes a new one in `UpdateBorderAndOverlay()`; the card's
  shadow on the surface is painted with it.
- The floating tab strip (`FloatingStyle::kDetached`), hidden or in compact mode: the page
  card's radius (`GetFloatingSidebarCornerRadius()`), as it is as far from the window's edges
  (`kZenModeVTSPadding`, 8), with nothing added: the two meet corner to corner under a bar across
  the top, and a floating card rounder than the page card shows the page's corner beside its own
  (tab-rows.md has the history). Its shadow has the same radius.
- The Essentials tiles, docked or floating: exact concentricity (`card - 8`) once the card reaches
  18 DIP (tile 10), and scaled proportionally (`round(card * 10 / 18)`) below that down to 0, capped
  at half the tile's height (`GetEssentialTileExpandedCornerRadius(view)`, tab-rows.md). This avoids
  both the equal-radius corner wedge (`card == tile`) and 0–4 DIP square-tile collapse at 16–20 px.
- The bar with the window buttons that slides over the page rounds what shows of the page card
  under it with the card's radius, and paints the card's outline and shadow there
  (compact-layout.md). So does the toolbar on top when it hides with the sidebar and slides over
  the page (frameless.md).

| Setting | Page card | Floating card | Essentials tile |
| --- | --- | --- | --- |
| 0 | 0 | 0 | 0 |
| 8 | 4 | 4 | 2 |
| 12 | 6 | 6 | 3 |
| 16 | 8 | 8 | 4 |
| 20 (default) | 12 | 12 | 7 |
| 24 | 16 | 16 | 9 |
| 28 | 20 | 20 | 12 |
| 32 | 24 | 24 | 16 |
| 40 | 32 | 32 | 23 (Comfortable) / 22 (Compact): half the tile, 1 DIP short of concentric |

The same in a normal, a maximized and a fullscreen window. The look of the user's reference
screenshot of 2026-12-14 ("вот как должно быть": card 19, tiles 11) is a setting of 27, between
the menu's 26 (card 18, tiles 10) and 28 (card 20, tiles 12).

These are the radii asked for. In the Squircle corner style, the default, every corner of these
radii is iOS's continuous corner of the same radius, which leaves the edges up to 1.52 times as
far from the corner (squircles.md). The page card takes it through a mask on the web contents'
layer, and the floating card, which meets it corner to corner, takes the same shape.

The cards had at least their own radius until 2026-12-12: every setting up to 18 gave the page
card Helium's 10, and 0 left the "rounded frame" rounded (the user, "почему corner radius 0 все
равно не 0? конкретно для rounded frame around the window"). A square window has square cards
since.

### Maximized and fullscreen

Until 2026-12-14 a maximized or fullscreen window held the cards at Helium's 10 DIP at most
(`min(10, radius - 8)`), as it has no rounded corner to follow. Every setting from 18 to
40 then gave the same 10 DIP cards in a maximized window, which is how the user runs the browser:
their screenshots of 20 px and 40 px, maximized on KDE Plasma at a scale of 1.25, were the same
to the pixel around the floating card and its tiles, and 16 px only took the corners to 8 ("бро
посмотри у нас сломан корнер радиус вообще"). The pref is now taken in every state. In
fullscreen this also keeps the cards from changing as F11 is pressed, which the user asked of
fullscreen in general (fullscreen.md).

All four corners of a card get the radius, also those not in a corner of the window: a card with
two kinds of corners looks broken.

Not touched: Helium's own `GetSystemWindowRadius()` users (side panel, drop target, the
horizontal layouts), which keep 8; the frame Chromium draws itself.

`WindowCornersWatcher` (a property of the `BrowserView`) watches the pref and, when it changes,
has the page card's frame updated and the browser view laid out. It watched the window's bounds
and show state too while those could square the cards.

## Verified

In the VM (sway, Wayland, 2026-12-10):

- With the automatic value still there: the row in Settings sets the pref; with 32 px the floating
  tab strip and its shadow have a radius of 24, and the strip's first row and foot still fit; the
  page card follows.
- Without it: a profile that never set the pref shows "20 px" in a menu of plain values, and its
  floating tab strip has a radius of 12.

The user's screenshots of 2026-12-14 (KDE Plasma, maximized, scale 1.25, toolbar on top, floating
sidebar on the right), measured with a circle fit along the card's outline and the tile's
coverage: at 16 px card and tile both 8 DIP, at 20 px and 40 px both 10 DIP and the crops equal
to the pixel; the card's outline 11 px (its 1 px outline and 8 DIP) from the first tile, above as
beside it. The build of that day's reference screenshot had a 19 DIP card and 11 DIP tiles.

Not verified: a real KDE session with the effect, the fix of 2026-12-14 on a build, a split view,
X11; without the automatic value, the page card and a profile with a stored value. The version with the automatic value was reviewed by Claude Opus in place of
Gemini 4 Neon, whose quota ran out on 2026-12-10; this one by Claude Sonnet 5.5, which the user
named for the time Neon is out.
