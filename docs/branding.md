# The logo

zelium's logo is a six-petal lotus. It replaces Helium's asterisk everywhere Helium puts its own:
the app icon, the tray icon, the new tab page's favicon, the vector icons of the omnibox and
notifications, the WebUI glyph and the wordmark of chrome://version; on Windows also the icon of
the exe and of the files it opens, on macOS the app bundle's icon file. It also replaces
Chromium's logo where Helium leaves it: the Windows Start menu tiles, chrome://version's favicon
and the payment request dialog's header.
The lotus was picked on 2026-12-16 and went into the development build the same day.
A first build carried a second tier of translucent petals; on a 22 px panel it blurred into a
grey haze around the flower, so the drawing below (with its shaded petals) replaced it the same
day.

## The drawing

Six circles of radius 48 sit on a ring of radius 60 around the centre of a 256 canvas, the first
30° right of up. Where two neighbours overlap they make a petal, and a hexagonal opening with an
apothem of 24 is cut out of the middle. The app icon puts the petals, light grey with a slight
gradient (#FAFAFA to #E0E0E0), on a near-black squircle tile (#202020 to #0C0C0C) with a lit
edge (white at 22% to 10%).
The half of each petal turned from the light, which comes from the upper left, is a shade darker
(#E4E4E4 to #CACACA), so the petal folds along its axis. Behind the petals are the faint discs of
the six circles (white at 14%) and the circles themselves as hairlines (white at 16%, kept out of
the opening).

Up to 40 px the hairlines are under a pixel and the fold only greys half of each petal, so these
sizes (16, 22, 24 and 32 px on Linux, 16 to 40 px in Windows' .ico) are a drawing of their own:
discs and flat petals, the flower 1.15 times larger. The discs are fainter (11%) and cut off 116
from the centre, since at that size their bulges would reach the tile's sides and grey its edge.
The tile is darker (#161616 to #070707) and its lit edge fainter and wider (white at 14% to 7%):
the full drawing's edge, a third of a pixel on a 22 px panel, greyed the border until the icon
looked smaller than its neighbours, and with no edge at all the tile vanished on a dark panel.
32 px is small too because it is also the 16 px icon of a 200% screen, 36 px the 24 px taskbar
icon of a 150% one. 48 px and up are the full drawing. The flat mark, the petals alone, is the
tray icon and favicon (in Helium's #3C4043), the vector icons and the WebUI glyph.

## Windows

Windows takes the app icon as one .ico, `branding/win/app.ico`, in every size it asks for at
100% to 250% scaling: 16, 20, 24, 30, 32, 36, 40, 48, 60, 64, 72, 80, 96, 128 and 256 px, each
drawn for its size and stored as a PNG, as Helium's .ico is. It is the exe's icon, so also its
windows' and taskbar buttons', its shortcuts' and the installers'.

The icon of the files zelium opens, `branding/win/document.ico`, is a page with its corner folded
and the app icon on it, for web pages and PDFs alike, as in Helium. Each size has a page edge of
one pixel, darker while the app icon on it is small (up to 80 px), and up to 32 px the app icon is
larger, so the page holds and the flower shows on a white folder.

The Start menu tiles, `branding/win/Logo.png` (600 px, the 150 px tile at 400%) and
`SmallLogo.png` (176 px, the 70 and 44 px ones), are the app icon centred on a transparent square
as large as Chromium's logo is on its own tiles; Windows puts them on Chromium's tile colour,
#5F6368. The small one is the small drawing: the icon on it is 30 to 47 px.

The installer's welcome and finish pages have a side panel, where NSIS would put its own picture.
`branding/win/installer/wizard_<scale>.bmp` fills it with the flower without its tile on the
tile's graphite (#202020 to #0C0C0C, the panel's height), the discs at half the icon's opacity,
and behind it the six circles again, 2.7 times larger, as faint hairlines (white at 6%) running
off the panel's edges. It replaced a light panel with the app icon on it on 2026-12-18, which
read as a sticker. The panel is 109 × 193 dialog units, so its size follows the dialog font:
164 × 314 px at 100%, but 191 × 386 at 125%, a narrower shape. NSIS stretches the picture to the
panel, so there is one for each scale from 100 to 300%, at the panel's size there as measured in
the installer under Wine, and zelium-windows' `installer/zelium.nsi` puts the one for the screen's
scale in place of MUI's. Under Wine each is drawn pixel for pixel; Windows' own dialog font may be
a pixel off, which the stretch absorbs. They are 24-bit BMPs, which NSIS's pages load.

zelium-windows runs `scripts/apply_branding.py` after helium-windows' resources, as zelium-linux
does after Helium's; the installer's panels go beside the exe's icon in the tree, where its
packaging finds them.

## macOS

macOS takes the app icon from `branding/mac/app.icns`, the bundle's `CFBundleIconFile`. It is the
tile on Apple's icon grid, as every Mac app's icon has been since Big Sur: 824 of a 1024 canvas
wide, in the middle, over a soft shadow (black at 30%, 10 of 1024 below the tile and blurred as
much), so it stands as large in the Dock and Finder as the apps beside it; full bleed it would be
a fifth larger. The tile's edges fall on whole pixels: it is 14 px wide in the 16 px picture and
104 in the 128 px one. A tile of up to 40 px (the 16 and 32 px pictures, 16 pt on a Retina
screen among them) is the small drawing. Every picture is a PNG, and `gen.py` writes the file
itself: icp4, icp5, icp6 and ic07 to ic10 hold the 16 to 1024 px pictures, ic11 to ic14 the same
pictures again as the @2x of 16 to 256 pt.

Since macOS 11 the system takes an app's icon from its asset catalog, `Assets.car`
(`CFBundleIconName`), before the `.icns`, and macOS 26 takes its Liquid Glass icon from the
`AppIcon.icon` package compiled into that catalog. Xcode's `actool` compiles it, through
Chromium's `tools/mac/icons/compile_car.py`, from `AppIcon.icon` and the fallback pictures in
`Assets.xcassets` beside it, so it is not drawn here. Helium's catalog holds Helium's icon: a
macOS build must not ship it, but compile one of zelium's with Xcode 26 or more, or leave the
catalog's icon out so that the `.icns` is the icon everywhere.

## Files

- `branding/gen.py` draws everything from the numbers above: the SVGs in `branding/svg/`,
  Chromium's vector icons in `branding/icon/` and, with `--png`, the PNGs in `branding/png/`,
  Windows' files in `branding/win/` and macOS' `branding/mac/app.icns` (resvg; the wordmark needs
  Inter):

  ```
  nix shell nixpkgs#resvg -c python3 branding/gen.py --png \
    --fonts "$(nix build nixpkgs#inter --no-link --print-out-paths)"
  ```

- `branding/resources.txt` lists which file goes where in the Chromium tree. Its targets are
  those of Helium's own list, `helium-linux/helium-chromium/resources/helium_resources.txt`,
  Chromium's logo where Helium leaves it, and chrome://setup's logo and tab icon in Helium's
  onboarding (`components/helium_onboarding/`, [onboarding.md](onboarding.md)).
- `scripts/apply_branding.py` writes them. Helium's resources go into a tree once, when the tree
  is made; `apply_branding.py` runs after them on every sync, and it writes a
  file only when its content differs, so an unchanged logo rebuilds nothing. Helium's mount tool,
  which copies `chromium/` in, can't replace these: a file Helium's resources put in the tree is
  not one it mounted, and it reports a conflict.
- The WebUI glyph `cr:chrome-product` (Settings rows of Helium's services and uBlock Origin) is
  the `zl:lotus` twin in `chromium/ui/webui/resources/cr_elements/zelium_icons.ts`, the path of
  `branding/svg/mark-24.svg`.

The development package carries `branding/png/` in every size, 22 px included,
and its installer puts them in the user's hicolor icon theme as `zelium-dev`, the name its
desktop entry gives. A desktop entry that names one 256 px file makes a 22 px panel scale that
down, full drawing and all.

## Not replaced

- Chromium's own logo animation (`product_logo_animation.svg`) on first-run pages Helium leaves
  in, and the first-run intro's illustration (`refresh_showcase_illustration_chromium.png`).
  Helium does not replace them either.
- macOS' asset catalog, `chrome/app/theme/chromium/mac/Assets.car`, and what it is compiled from
  (`AppIcon.icon`, `Assets.xcassets`): Xcode compiles it, see macOS above.
- The favicons of chrome:// pages other than the new tab page: they are Helium's page icons, not
  its logo.
