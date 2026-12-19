# Tab rows

Patch `frame` (the `sidebar-hide` patch until 2026-12-14, which the native work of 2026-12-11
shared),
`chrome/browser/ui/views/frame/zelium/tab_rows.h`, `chrome/browser/ui/tabs/zelium/tab_row_prefs.h`.

The rows of the vertical tab strip and the Essentials tiles come in two sizes, a setting:
Comfortable, the default, measures as Zen does, and Compact is zelium's rows as they were before.
A second setting, the depth effect, off by default, gives either size zelium's older fills with
their edges and shadow in place of Zen's flat ones. Without a theme the user picked, the sidebar
takes Zen's default colours.

What the user asked, on 2026-12-11 and 12:

- "make a tab width setting too" (the height of a row, they said when asked), "I want to be able
  to have, and by default, a layout 1:1 as in Zen, nearly to the pixel. And remove these shadows
  and highlights from the tabs."
- After seeing it: "very nice", but the setting is "Tab Height", a choice of presets, not a
  number and not the sidebar's width: "I'd just make compact the second preset so it's like
  before". "And don't call it Zen." "Keep the silly outline around the tabs from before our
  changes" for Compact.
- "Make the default theme like Zen's, the dark one. Mine is a different, even darker one."
- On the Essentials in the floating card: "the padding from the Essentials is crooked", "the top
  has a completely different gap", "there is no outline based on the icon as in Zen", "make the
  roundings right so the radius matches by the formula".
- "Fix the transparency of the tabs in the sidebar": a dragged row or tile showed the one under it
  through its fill.
- "Make this depth effect toggleable, now it's only in Compact. Make it a separate toggle."

## The settings

- `zelium.tab_row_style` (`zelium::kTabRowStylePref`, values `zelium::TabRowStyle`) is an integer
  pref of the profile: 0 Comfortable, the default, 1 Compact. Any other value counts as 0. It sets
  sizes alone: heights, insets, fonts, corners, the close button on the active row.
- `zelium.tab_depth` (`zelium::kTabDepthPref`) is a boolean pref of the profile, on by default.
  It sets the fills alone, at either size.

Both are in `settings_private`'s list, as a number and a boolean.

`GetLayoutConstant()` has no profile to ask, so the style and the depth in force are one for the
whole browser. Each window watches the prefs of its own profile (`zelium::WatchTabRowStyle()`, from
BrowserView's constructor, before the tab strip is made). When one changes, the window sets them
and walks its views: the titles and the "New Tab" row take the style's font, colours and insets,
and every view's layout is invalidated, so rows, their containers, the tree's guide lines, the
Essentials grid and drag and drop take the new sizes at once. Then it applies the theme again
(`Widget::ThemeChanged()`), which works the fills and the titles' colours out anew and repaints
them: a change of depth alone moves nothing. Two profiles with different settings share the last
one set, and a window of the other profile takes it the next time it is laid out.

## The two sizes

Sizes in DIP. A screenshot pixel at the user's display scale of 1.25 is 0.8 DIP.

| What | Comfortable | Compact |
| --- | --- | --- |
| Row view | 38: a 36 fill and a line above and below | 30: a 29 fill and the last line free |
| Between two fills | 4 | 3 |
| Corner radius | 11 | 8 |
| Favicon | 16, 9 from the fill's edge | 16, 7 from the edge |
| Favicon to title | 10 | 7 |
| Title font | the system's family at 13 | Chromium's label font, 15 on the test screen |
| Close button | under the pointer or the focus only | also on the active row |
| "New Tab" row | the title's font, 8 from icon to text | Chromium's button font, 7 from icon to text |
| Essentials tile | 46 tall, the sidebar's radius (11 without the sidebar surface) | 44 tall, the sidebar's radius (12 without it) |

Both sizes share the sidebar's padding and the Essentials spacing (below).

Compact's sizes are those before commit `f2a36cd` of the native mirror, Helium's rows of the normal
density and the Lumen tiles, with two differences: the tiles are 8 DIP apart, as the spacing below
wants (they were 6), and a floating card keeps 8 DIP on both sides (it kept 6). Compact with the
depth effect is that state's look.

## Depth

| What | Flat, the default | With depth |
| --- | --- | --- |
| Hover fill | white at 7% on a dark strip, black at 7% on a light one | the card colour (`kColorZeliumSidebarCard`) at 33% (dark) or 50% (light) |
| Active fill | white at 17% (dark) or 80% (light) | the card colour, with a 1 DIP highlight along the top of a dark card, a hairline and a shadow around a light one |
| Title colour | the text colour, 85% on a row that isn't active | Chromium's tab colours |
| "New Tab" row | text and icon at 60% of the text colour | Helium's dim icon colour |
| Tile fill | white at 12.5% (dark), black at 8% (light), 7% more under the pointer | Lumen's: an outlined well while asleep, a plate with an edge or highlight when loaded ([`essentials-behaviour.md`](essentials-behaviour.md)) |
| Active tile | tinted by its favicon, as Zen does (below) | the active row's card |

Either way the fills are opaque (below).

## Comfortable: where the numbers come from

Two sources, which agree where both say something:

- Zen's source, `github.com/zen-browser/desktop` as of 2026-12-11: `src/zen/tabs/zen-tabs/vertical-tabs.css`,
  `src/zen/common/styles/zen-theme.css`, `src/zen/spaces/zen-workspaces.css`,
  `src/zen/common/styles/zen-tokens.css` and `src/zen/common/sys/ZenCustomizableUI.sys.mjs`.
- The user's screenshot of Zen in the dark theme, taken at a display scale of 1.25, measured pixel
  by pixel.

| What | Zen's CSS | Measured on the screenshot |
| --- | --- | --- |
| Row fill height | `--tab-min-height` 36px | 45 px |
| Between two fills | `--tab-margin-block: 2px` above and below | 50 px pitch, 40 DIP |
| Corner radius | `--border-radius-medium: 14px` with `corner-shape: superellipse(1.3)` | the corner fits a circle of 14 px |
| Favicon | 16px; `.tab-content` padding 8, fill margin 2, icon margin 10/3 | 20 px, 11 px from the edge |
| Favicon to title | `--toolbarbutton-padding-inner: 10px` | title starts 45 px from the edge |
| Title font | the system font, Noto Sans 10 pt (13.33 px) on the user's desktop | "Notifications" 96 px wide |
| Title colour | `--toolbox-textcolor` | 218 of 255 on a black strip, 255 on the active row |
| Close button | `.tab-close-button` visible on `:hover` | not shown on the active row |
| Hover fill | `--tab-background-color-hover`: `--zen-branding-bg-reverse` at 7% | |
| Active fill | `--tab-background-color-selected`: white 15% / 80% with 5% / 2% of the theme colour, and `--tab-box-shadow-selected` | (45, 45, 46) on (2, 2, 3): 17% |
| "New Tab" row | a row of the same size | text at 154 of 255, starting 2 px before the titles |
| Essentials tile | `#zen-essentials { --tab-min-height: 46px }` | 58 px tall, 10 to 11 px apart |
| Tile fill | `--zen-toolbar-element-bg`: text colour at 8% / 15% mixed in oklch | (34, 34, 35) on (2, 2, 3) |
| Active tile | `zen.theme.essentials-favicon-bg`: the favicon blurred behind a fill inset 2px, `rgba(68, 64, 64, 0.85)` dark, white at 85% light, radius `r - 2px` | |
| Sidebar padding | `--zen-toolbox-padding` plus the 2px margin | 9 px on both sides |

Left out on purpose:

- The active row's shadow (`0 0.8px 1.5px`) and the theme colour mixed into its fill. The user
  asked for flat fills, and zelium has no space colour.
- The separator between pinned rows and the rest. zelium's pins are all Essentials tiles, so there
  is nothing for it to separate. The space name above the rows: zelium has no spaces.
- The original 11 DIP circle matches Zen's 14px superellipse to a pixel along the screenshot's
  corners. It now supplies the base radius for [both corner styles](squircles.md).
- Chromium's labels came out at 15 DIP with the system font set to Noto Sans 10 pt, where Zen's
  titles are 13.33. Comfortable gives the titles 13 DIP, the nearest whole size.

## The active tile's favicon tint

Zen draws the active Essential over its favicon, blurred and scaled to twice the tile, and covers
it with a fill inset by 2px, so the favicon's colours show as a rim and 15% through the fill.
Without depth the active tile is a rim of the favicon's colour at 90% over the surface, and inside
it, 2 DIP in, Zen's fill: (68, 64, 64) at 85% in dark themes, white at 85% in light ones. The
colour is the average of the favicon's colourful pixels (chroma at least 0.25), the analysis the
tiles already make for their dark-icon plate, done once per favicon and theme. A favicon with
fewer than a quarter of its pixels colourful, a grey or black one, or none, leaves the tile with
the active row's fill. A tile that is selected but not active never has the tint, as in Zen.

## Spacing and corners

The sidebar's content keeps one distance from its edges, 8 DIP, the page card's inset from the
window's edges (`kPageCardInset`). It is made of Helium's strip padding
(`LayoutConstant::kVerticalTabStripHorizontalPadding`, 6 in the normal density) and 2 DIP of room
on top of it:

- docked, the strip keeps the room at the window's edge (`GetStripRoomAtWindowEdge()`), and the
  page card keeps it from the strip (`UpdatePageInsetsBesideStrip()`). The page's shadow falls
  into that room on its side facing the strip;
- floating, hidden or in compact mode, the card keeps the room on both sides
  (`GetStripRoomAtPageSide()`), as it has no page beside it.

For a while the strip padding was 8 on both sides with no room, which left the page card no room
beside the strip and cut its shadow off on that side (the user saw it on build 76, "you broke the
shadow on the right"). Build 77 has the 6 and 2 again, with the room on both sides of a floating
card.

The Essentials grid uses that value on every side, in the docked strip and in the floating card,
at both styles:

- between two tiles, across and down (`zelium::GetEssentialTileExpandedGap()`);
- from the strip's or the card's sides to the tiles, where the rows start too;
- above the tiles: from the address field when the toolbar is in the strip (the field's own gap,
  `kSidebarAddressGap`), else from the strip's or the card's top edge. The region moves the grid up
  by the room it has above its tiles (`VerticalTabStripRegionView::CalculateProposedLayout`), which
  is why a card whose top padding is its corner radius had 14 DIP above its tiles before;
- below the tiles to the first row's fill (`GetEssentialsBottomPadding()`, less the row's own
  line above its fill in Comfortable).

The strip and its tiles follow the window corner setting.

- The floating card has the page card's radius (`window-corners.md`), including when the sidebar
  is hidden or compact. The inset is 7 DIP, giving a 13 DIP card at the default 20 DIP.
- An expanded Essentials tile is concentric with the floating card's corner, into which the first
  tile sits 8 DIP from both edges (`GetEssentialTileExpandedCornerRadius(view)`,
  `zelium::GetConcentricRadius()`): the gap between the two is as wide around the corner as along
  the edges. In Round that is `card - 8`. A squircle's corner is no offset of another squircle, so
  in Squircle the tile takes the squircle that crosses the diagonal 8 DIP from the card's, which
  keeps the gap within 0.2 DIP of 8 along the whole corner: `card - 7`, 6 DIP in the default 13 DIP
  card, where Round gives 5. The reach less the gap, `card - 5`, left the gap 0.9 DIP wider on the
  diagonal, and the 7 DIP of the scaled formula before it 0.45 DIP wider (the user, 2026-12-18,
  "разве не кривой радиус у essentials? concentric надо"). A tile corner that comes out under 6 DIP
  is the circle that crosses the diagonal there, at most 5 DIP. The radius goes to 0 with the card
  and stops at half the tile's height, and it is the same docked and floating, with the toolbar on
  top or in the sidebar. `TabRowStyleWatcher` repaints tiles when `kZeliumWindowCornerRadius`
  changes, even with `rounded_frame` off. Without the sidebar surface the style supplies 11 or 12
  DIP.
- A tile in one of the card's corners would take, at that corner alone, the radius concentric with
  the card's for its inset, `max(dx, dy)` from the card's edges (`GetConcentricRadius()`), up to half the tile's side, but never less than
  its own radius (`zelium::GetCornersInStrip()`): one corner squarer than the other three looks
  chipped. An expanded tile's own radius is already that, so it applies to the icon-only strip's
  smaller tiles in a card with a large radius. The tile clips itself with that shape, worked out
  when it paints, and the region repaints its tiles when the card's radius or style changes, and
  when the page card's radius does (`zelium::RepaintCornersInStrip()`).
- A docked strip has the window's corners: a tile in one of them takes, at that corner, the
  window's radius less its inset, as in the card's (`zelium::GetWindowCornerRadius()`, the pref's
  radius, 0 in a maximized or fullscreen window and under the system title bar). That is the
  docked strip under a top bar that slides over the page, whose first tiles are 8 DIP from the
  window's top: at a radius of 22 the tile's corner there is 14 DIP and its other three keep 8 in either shape.
  With the card's rule alone the tile came out nearly square in the window's corner, and the user
  set the radius to 26 to make it look right, which then made the floating card too round (the
  user, 2026-12-17, with screenshots of both at 22 and 26: "здесь неправильные корнер-радиусы").
  The tiles repaint when the window maximizes, restores or goes fullscreen, when the strip
  moves against the window's corners (changes sides, a bar above it comes or goes), and when the
  pref changes even if their own radius doesn't (`TabRowStyleWatcher::GetCornersKey()`). The
  browser view's corners stand for the window's: a frameless window has nothing of the frame
  around it. While a sidebar docks the
  rounder of the two corners counts, which goes from the card's to the window's.
- History: from build 0090f5a the card had the tiles' radius plus the padding, 11 + 8 = 19 DIP in
  Comfortable and 20 in Compact, which kept the tiles concentric at any setting. That is the
  user's "вот как должно быть" of 2026-12-14. The page card under it kept following the setting
  (12 at the default), so its white corner showed as a crescent at the card's corner under a
  pinned top bar (the user, 2026-12-12, "почему у меня не респектится Corner Radius на флоатинг
  сайдбаре?"). Then the card had the page card's radius, but at least those 19 DIP, since the
  tiles in its corners came out nearly square below that, 1 DIP at the default setting (the user,
  2026-12-12, "это неправильное закругление"). That brought the crescent back under the toolbar on top, where the card is level
  with the page card (the user, 2026-12-13, with a screenshot of it). Then the card had the page
  card's radius alone and the tiles kept at least their own, and on 2026-12-13 the card's radius
  itself ("сделай еще пж чтоб закругления essentials совпадало с corner radius сайдбара"): equal
  radii 8 DIP apart, the gap between them widening around the corner, and in a maximized window,
  which held both at 10 DIP, every setting looked the same. The user, 2026-12-14, with a screenshot of
  10 DIP tiles in a 10 DIP card: "оно же должно подгонять ессеншлс под радиус окна, чтоб красиво
  было". Now the tiles are concentric with the card at every setting, and the setting works in a
  maximized window (window-corners.md). Before all that the card took the window's radius less
  its gap, at least 12, and put 11 DIP tiles 6 px into a 12 DIP corner.
- The active tile's flat fill is the tile's radius less its 2 DIP rim.
- The page card already had the window's corner radius less its inset (`GetPageCardRadius()`).
- Rows and the address field never sit in a rounded corner: the strip is a column of the window,
  and the card's corners hold its first row of buttons or its tiles at the top and its foot at
  the bottom. They keep the style's radius.

## Opaque fills

Every fill of a row and a tile is painted as the colour it gives over the sidebar's surface
(`kColorZeliumSidebar`), not as a translucent wash. A row or a tile dragged over another one hides
it. The colours on screen are the same as before. A sleeping tile with depth, which had no fill
under its hairline, has the surface's colour as its fill.

## Zen's default theme

With zelium's own theme, the "Zelium" colour of "Customize Chrome" that a new profile and an
incognito window have ([`themes.md`](themes.md)), with normal contrast and no forced colours,
zelium takes Zen's default theme with no space gradient (`zen-theme.css`) in
`zelium_color_mixer.cc`. Every other theme (the "Helium" colour, an extension theme, "Use GTK",
"Use Qt", a colour of the user's) goes without it:

| What | Dark | Light | Zen's variable |
| --- | --- | --- | --- |
| Sidebar surface, the frame around the page (`kColorZeliumSidebar`) | `#1b1b1b` | `#ebebeb` | `--zen-main-browser-background` |
| Tab text (`kColorTabForeground*`) | `#d1d1d1` | `#2f2f2f` | `--toolbar-text-color`: white or black at 80% over the surface |
| Address field (`kColorZeliumSidebarField`) | `#181818` | `#f4f4f4` | `--zen-urlbar-background`, without its 3 to 4% of the accent colour |
| Powerbar card and suggestions popup (`kColorOmniboxResultsBackground` and the rows' colours) | `#1a1a1a` | `#ffffff` | `--zen-urlbar-background-base`, see [`powerbar.md`](powerbar.md) |

The row fills are the alphas of the table above over this surface: in dark the active row is
(65, 65, 65), a row under the pointer (43, 43, 43), a tile (56, 56, 56). For the WebUI tokens:
Zen's menus (`--arrowpanel-background`) are `#1f1f1f` and `#f4f4f4`, and its branding colours
`#101010` and `#e2e2e2`. zelium does not colour menus from this mixer, so they keep Helium's
colours.

The user's own Zen theme is darker, (2, 2, 3), and is not the target.

## The sidebar's width

`vertical_tabs.uncollapsed_width` (`prefs::kVerticalTabsUncollapsedWidth`, Chromium's) is the
width of the docked sidebar in DIP, and of the card of a hidden one. It ranges over 160 to 400 and
defaults to 260, the width of the user's Zen (`GetVerticalTabStripDefaultUncollapsedWidth()`;
Helium's is 200, 220 in the spacious density; Zen's own code default is 186px on Linux and 230px
on macOS). It is not a setting: dragging the strip's edge sets it.

Chromium keeps the width per window: a new window takes the pref, a restored one its session's,
and every change of a window's width writes both. Each window's state controller also watches the
pref and takes a new value, clamped, and the strip region takes the controller's width when it
changes outside a drag of its edge. So a drag of one window's edge resizes the other windows of
the profile when it ends. The drag snaps to the default near 260. A profile that ran with
Helium's default keeps the 200 it wrote.

## How it is done

- `LayoutConstant::kVerticalTabHeight` is `zelium::GetTabRowViewHeight()`. Everything that sized a
  row by it follows: the row's view, the containers' minimum heights, the "New Tab" row.
- `VerticalTabStyleViews` asks `zelium::GetTabRowContentsInsets()` for where the favicon and the
  close button go and `zelium::GetTabRowCornerRadius()` for the corners. `TabViewVerticalLayout`
  asks `zelium::GetTabRowIconGap()` for the gap to the title at every layout,
  `zelium::ShowsCloseButtonOnActiveRow()` for the close button, and gives the title its font
  through `zelium::StyleTabRowTitle()`.
- `zelium::PaintSidebarRow()` fills the row's fill bounds (`GetTabRowFillBounds()`), and
  `PaintSidebarCard()` paints flat or, with depth, the card with its edge and shadow
  (`zelium::UsesFlatTabRows()`). The flat colours are `kColorZeliumSidebarSelected` and
  `kColorZeliumSidebarHover` in `zelium_color_mixer.cc`; depth's are computed from
  `kColorZeliumSidebarCard` in `sidebar_surface.cc`.
- The title's colour comes from `zelium::GetSidebarRowTextColor()` in
  `VerticalTabStyleViews::CalculateTargetColors()`.
- The tiles' height and radius come from `tab_rows.h` through `essentials_grid.cc` and
  `essentials_tile.cc`; `PaintTileFill()` paints flat or Lumen's well and plate.
- `zelium::StyleNewTabRow()` gives the "New Tab" row the style's height, corners, favicon place,
  gap, font and colour, when it is made and when the style changes. Comfortable fades its text and
  icon layers to 60%.
- The close button and a pinned tab's "−" share one plate under the pointer
  (`zelium::PaintTabRowButtonPlate()` in `tabs/zelium/tab_row_buttons.cc`): the whole 26 DIP
  button in the glyph's colour at 10%, 20% while pressed, with corners concentric with the row's
  (`GetConcentricRadius()` for the button's distance from the fill's edges, 6.7 DIP in
  Comfortable, 6.3 in Compact). `zelium::StyleTabRowCloseButton()` turns off Chromium's ink drop,
  a smaller round rect with 4 DIP corners, and drops the button's padding so all of the plate is
  its target, as the "−"'s is. The user asked for it on 2026-12-19 ("сделай крестик таким же, а не
  только unload", "почини здесь раундинг тоже").

## Verified

The builds of the queue, packed and run on the owner's desktop on 2026-12-11 and 12, in a headless
sway of `gui`'s at 1800x1125 and a scale of 1.25 (the screenshot's), Wayland, GPU, through
`steam-run`, with a profile of its own and the desktop's GTK font settings (Noto Sans 10). Local
pages with coloured favicons, three to five of them in Essentials. Prefs were changed live through
`chrome.settingsPrivate.setPref()` on the settings page over the DevTools protocol, and the
pointer and the keys came from `gui`. Screenshots were measured with ImageMagick against the
user's screenshot of Zen. Pixels below are screenshot pixels.

Build 42, Comfortable against Zen, dark theme of the time:

- Row fills 45 px tall at a 50 px pitch, the corner a 14 px circle, the favicon's middle 21 px from
  the fill's edge, titles 45.5 px from it (Zen 46), "Notifications" 95 px wide (Zen 96), "New Tab"
  63 px (Zen 64) and starting 1.5 px before the titles (Zen 2).
- Essentials tiles at 260 DIP: three tiles 95 px wide (Zen 95), 57 to 58 px tall (Zen 58).
- No shadow, edge or highlight: a column through the active row and a tile goes from the surface to
  the fill in one antialiased pixel at the top and the bottom, in dark and light.

Build 46, the styles switched live: Compact gave fills 36 to 37 px tall (29 DIP) at a 40 px pitch,
tiles 55 px tall (44 DIP), titles at 15 DIP ("Notifications" 109 px), the close button on the
active row, the dim "New Tab" row, and the tree's guide line followed. Back to Comfortable, the rows
were Zen's again.

Build 57, everything in this document:

- Zen's theme, dark: surface (27, 27, 27), address field (24, 24, 24), active row (65, 65, 65).
  Light: surface 235, field 244, active row 251, tile 217.
- Docked strip, Comfortable, toolbar in the strip, three tiles: field to tiles 10 to 11 px, window
  edge to tiles 10 px, tiles to the page 10 px, between tiles 10 px, tiles to the first row's fill
  10 px. Four tiles in a row: sides 10 px, gaps 10 px. Five tiles, wrapped into 3 and 2: 10 px
  between the rows too.
- Floating card of the hidden sidebar, toolbar in the strip: card edge to tiles 10 px on both
  sides, between tiles 10 px, field to tiles 10 to 11 px. With the toolbar on top, the user's case:
  the card's top edge to the tiles 10 px, the same as its sides (the user's screenshot had 17 px
  above and 6 px beside). The card's corner is visibly rounder, 19 DIP.
- Compact, docked, at the time tied to the depth look: tiles 55 px tall, 10 px apart; loaded
  tiles a plate with a top highlight, hibernated ones an outlined well; the active row the card
  colour (58, 60, 60) with a highlight line along its top.
- The active tile with a cyan favicon has a cyan rim and a faintly cyan fill, (164, 208, 218)
  around (221, 240, 244) in light; an orange favicon an orange rim. Dark too.
- A row dragged over another, shot with the button held: its fill hides the row under it.
- Ctrl+S hid the sidebar and the window's edge brought the card, Ctrl+S docked it again.

Build 70, the four combinations switched live in dark, with three windows open: Comfortable flat
(flat tiles, the active tile's orange favicon rim, the active row flat at (65, 65, 65)), Comfortable
with depth (outlined wells for sleeping tiles, the active tile and row the card colour (58, 60, 60)
with a highlight line along the top, the dim "New Tab" row), Compact flat (Compact's sizes with
flat fills and the rim) and Compact with depth. Every window took each change at once. A row
dragged with depth on, shot with the button held, hid the row under it.

Build 77, the page's shadow: on its side facing the docked strip it falls 2 to 3 px into the
room before the strip (the strip on the left and on the right, flat and with depth), as on the
window's side, where it is 4 px. The strip's content and Essentials kept their spacing: on the
right, page edge to tiles 10 px, between tiles 10 px, tiles to the window's edge 10 to 11 px,
field to tiles 10 to 11 px; in the floating card on the right, card edge to tiles 9.5 to 10 px on
both sides, between tiles 10 px.

Not seen run: the concentric tiles and the setting in a maximized window of 2026-12-14, RTL, X11, a window of another profile with another style, a split tile, the hover of
an Essentials tile, the floating card in compact mode, rows at Compact, the strip on the right since
build 42.

## Not done

- The "New Tab" row stays where Helium puts it, under the tabs. Zen has it above them.
- The title's size in Comfortable is 13 DIP whatever the system font is. Chromium has no integer
  size for 13.33 and does not tell zelium the system's size apart from its own scaling.
- The text colour is white or black at 80%, Zen's `--toolbar-text-color`; the user's screenshot has
  white titles on the active row, which is their theme's.
- The "New Tab" row's hover wash is the button's own, a little darker than a row's.
- Right after a session restore the docked strip sometimes shows an empty band under the
  Essentials, as tall as a row or two, until a tab is closed or moved. It was there before this
  work (build 42) and was not looked into.
- Menus keep Helium's colours in Zen's theme.
