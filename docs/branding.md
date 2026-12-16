# The logo

zelium's logo is a six-petal lotus. It replaces Helium's asterisk everywhere Helium puts its own:
the app icon, the tray icon, the new tab page's favicon, the vector icons of the omnibox and
notifications, the WebUI glyph and the wordmark of chrome://version. The user picked the lotus
on 2026-12-16 and asked for it in the development build the same day. A first build carried a
second tier of translucent petals; on a 22 px panel it blurred into a grey haze around the flower,
and the user took the drawing below (with its shaded petals) instead, the same day.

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

Up to 32 px the hairlines are under a pixel and the fold only greys half of each petal, so 16,
22, 24 and 32 px are a drawing of their own: discs and flat petals, the flower 1.15 times larger.
The discs are fainter (11%) and cut off 116 from the centre, since at that size their bulges
would reach the tile's sides and grey its edge. The tile is darker (#161616 to #070707) and its
lit edge fainter and wider (white at 14% to 7%): the full drawing's edge, a third of a pixel on a
22 px panel, greyed the border until the icon looked smaller than its neighbours, and with no edge
at all the tile vanished on a dark panel. 32 px is small too because it is also the 16 px icon of
a 200% screen. 48 px and up are the full drawing. The flat mark, the petals alone, is the tray
icon and favicon (in Helium's #3C4043), the vector icons and the WebUI glyph.

## Files

- `branding/gen.py` draws everything from the numbers above: the SVGs in `branding/svg/`,
  Chromium's vector icons in `branding/icon/` and, with `--png`, the PNGs in `branding/png/`
  (resvg; the wordmark needs Inter):

  ```
  nix shell nixpkgs#resvg -c python3 branding/gen.py --png \
    --fonts "$(nix build nixpkgs#inter --no-link --print-out-paths)"
  ```

- `branding/resources.txt` lists which file goes where in the Chromium tree. Its targets are
  those of Helium's own list, `helium-linux/helium-chromium/resources/helium_resources.txt`.
- `scripts/apply_branding.py` writes them. Helium's resources go into a tree once, when the tree
  is made; `scripts/remote.sh` runs `apply_branding.py` after them on every sync, and it writes a
  file only when its content differs, so an unchanged logo rebuilds nothing. Helium's mount tool,
  which copies `chromium/` in, can't replace these: a file Helium's resources put in the tree is
  not one it mounted, and it reports a conflict.
- The WebUI glyph `cr:chrome-product` (Settings rows of Helium's services and uBlock Origin) is
  the `zl:lotus` twin in `chromium/ui/webui/resources/cr_elements/zelium_icons.ts`, the path of
  `branding/svg/mark-24.svg`.

The development package (`scripts/pack`) carries `branding/png/` in every size, 22 px included,
and its installer puts them in the user's hicolor icon theme as `zelium-dev`, the name its
desktop entry gives. A desktop entry that names one 256 px file makes a 22 px panel scale that
down, full drawing and all.

## Not replaced

- Chromium's own logo animation (`product_logo_animation.svg`) on first-run pages Helium leaves
  in. Helium does not replace it either.
- The favicons of chrome:// pages other than the new tab page: they are Helium's page icons, not
  its logo.
