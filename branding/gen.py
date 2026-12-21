#!/usr/bin/env python3
"""Draws zelium's logo into every file Helium's branding replaces (docs/branding.md).

The mark is a six-petal lotus: six circles of radius R on a ring of radius RING around the centre,
the first 30 degrees right of up. Where two neighbours overlap they make a petal; a hexagonal
opening is cut out of the middle. The app icon puts it on a graphite tile over the faint discs of
the six circles, drawn as hairlines; the half of each petal turned from the light is a shade darker.
Small sizes (up to 40 px) drop the hairlines and the shading and draw the flower larger, on a darker
tile with a fainter rim, so the tile's edge holds on a panel, light or dark. Windows also gets the
icon as an .ico, a document icon for the files it opens, its Start menu tiles and the side panel of
its installer's welcome and finish pages; macOS gets it as an .icns, the tile on Apple's icon grid.

    gen.py              writes svg/ and icon/ (no dependencies)
    gen.py --png        also renders png/ with resvg (`nix shell nixpkgs#resvg`); the wordmark
                        needs Inter: --fonts $(nix build nixpkgs#inter --no-link --print-out-paths)
"""

import argparse
import math
import shutil
import struct
import subprocess
import tempfile
import zlib
from pathlib import Path

HERE = Path(__file__).resolve().parent

C = 128  # centre of the 256 canvas
RING, R = 60, 48  # front circles
APOTHEM = 24  # hexagonal opening
SMALL_SCALE = 1.15  # flower size in the small icon
# At SMALL_SCALE the discs would reach 3.8 of the 256 from the tile's sides and grey its edge, so the
# small icon cuts them off at this distance from the centre, a pixel inside the edge at 22 px.
SMALL_DISC_REACH = 116
DISC_OPACITY, SMALL_DISC_OPACITY = 0.14, 0.11  # the small icon's flower stands out more against less
TILE_BG = ('#202020', '#161616', '#0C0C0C')  # top, middle, bottom
SMALL_TILE_BG = ('#161616', '#0E0E0E', '#070707')
# The lit rim: top and bottom opacity, and stroke width (half of it is inside the tile).
RIM, SMALL_RIM = (0.22, 0.10, 4), (0.14, 0.07, 10)

TILE = 'M 76 0 L 180 0 C 232 0 256 24 256 76 L 256 180 C 256 232 232 256 180 256 ' \
       'L 76 256 C 24 256 0 232 0 180 L 0 76 C 0 24 24 0 76 0 Z'
MONO = '#3C4043'  # Helium's tray and new-tab-page glyph colour, kept


def at(angle, dist, cx=C, cy=C):
    """The point dist from (cx, cy), angle degrees clockwise from up."""
    a = math.radians(angle)
    return cx + dist * math.sin(a), cy - dist * math.cos(a)


def lens_tips(ring, r):
    """Outer and inner tip distance of the lens of two circles of radius r on a ring, 60 deg apart."""
    half = ring * math.sin(math.radians(30))
    mid = ring * math.cos(math.radians(30))
    reach = math.sqrt(r * r - half * half)
    return mid + reach, mid - reach


def f(v):
    return f'{v:.2f}'.rstrip('0').rstrip('.')


def p(xy):
    return f'{f(xy[0])} {f(xy[1])}'


def petal_points(angle, cx=C, cy=C, scale=1.0):
    """The front petal pointing at angle: (right foot, tip, left foot), feet on the opening."""
    outer, _ = lens_tips(RING, R)
    # The foot is where the circle on the other side crosses the opening's edge.
    half = RING * math.sin(math.radians(30))
    rise = RING * math.cos(math.radians(30)) - APOTHEM
    foot = -half + math.sqrt(R * R - rise * rise)
    span = math.hypot(foot, APOTHEM)
    side = math.degrees(math.atan2(foot, APOTHEM))
    return (at(angle + side, span * scale, cx, cy), at(angle, outer * scale, cx, cy),
            at(angle - side, span * scale, cx, cy))


def petals_svg(cx=C, cy=C, scale=1.0):
    """The six front petals as one SVG path."""
    r = f(R * scale)
    out = []
    for k in range(6):
        right, tip, left = petal_points(60 * k, cx, cy, scale)
        out.append(f'M {p(right)} A {r} {r} 0 0 0 {p(tip)} A {r} {r} 0 0 0 {p(left)} Z')
    return ' '.join(out)


def opening_svg(scale=1.0):
    corner = APOTHEM / math.cos(math.radians(30)) * scale
    pts = [at(30 + 60 * k, corner) for k in range(6)]
    return 'M ' + ' L '.join(p(q) for q in pts) + ' Z'


def disc_outline(scale=1.0, reach=None):
    """The outline of the six circles, clockwise from the top petal's tip: (start, [(radius, end)])
    for arcs of under 180 degrees. With reach, each circle's bulge is cut off by an arc of that
    radius around the centre."""
    outer, _ = lens_tips(RING, R)
    d, r = RING * scale, R * scale
    start = at(0, outer * scale)
    arcs = []
    for k in range(6):
        axis = 60 * k + 30
        if reach is not None and reach < d + r:
            delta = math.degrees(math.acos((d * d + reach * reach - r * r) / (2 * d * reach)))
            arcs += [(r, at(axis - delta, reach)), (reach, at(axis + delta, reach))]
        arcs.append((r, at(axis + 30, outer * scale)))
    return start, arcs


def discs_svg(scale=1.0, reach=None):
    """The outline of the six circles, with the opening cut out (even-odd)."""
    start, arcs = disc_outline(scale, reach)
    path = f'M {p(start)} ' + ' '.join(f'A {f(r)} {f(r)} 0 0 1 {p(t)}' for r, t in arcs) + ' Z'
    return f'{path} {opening_svg(scale)}'


def shade_svg():
    """The half of every front petal turned from the light, which comes from the upper left: the
    clockwise half of the petals at 0, 60 and 120 degrees, the other half of the rest."""
    r = f(R)
    out = []
    for k in range(6):
        angle = 60 * k
        right, tip, left = petal_points(angle)
        axis = at(angle, APOTHEM)
        if angle < 180:
            out.append(f'M {p(axis)} L {p(right)} A {r} {r} 0 0 0 {p(tip)} Z')
        else:
            out.append(f'M {p(axis)} L {p(tip)} A {r} {r} 0 0 0 {p(left)} Z')
    return ' '.join(out)


def circles_svg():
    return ''.join(f'<circle cx="{f(x)}" cy="{f(y)}" r="{R}"/>'
                   for x, y in (at(30 + 60 * k, RING) for k in range(6)))


def gradient(name, stops, y1=0, y2=256):
    out = [f'<linearGradient id="{name}" x1="0" y1="{y1}" x2="0" y2="{y2}" gradientUnits="userSpaceOnUse">']
    for offset, color in stops:
        rgb, _, opacity = color.partition('/')
        out.append(f'<stop offset="{offset}" stop-color="{rgb}"'
                   + (f' stop-opacity="{opacity}"' if opacity else '') + '/>')
    return ''.join(out) + '</linearGradient>'


def icon_layers(small=False):
    """The app icon's defs and body; small: without hairlines and shading, the flower SMALL_SCALE
    larger, on a darker tile whose rim is fainter and wider, so it shows on a dark panel without
    greying the edge on a lighter one."""
    s = SMALL_SCALE if small else 1.0
    bg, rim = (SMALL_TILE_BG, SMALL_RIM) if small else (TILE_BG, RIM)
    defs = [f'<clipPath id="tile"><path d="{TILE}"/></clipPath>',
            gradient('bg', zip((0, 0.5, 1), bg)),
            gradient('edge', ((0, f'#FFFFFF/{rim[0]}'), (1, f'#FFFFFF/{rim[1]}'))),
            gradient('mark', ((0, '#FAFAFA'), (1, '#E0E0E0')), 38, 218)]
    body = [f'<path d="{discs_svg(s, SMALL_DISC_REACH if small else None)}" fill="#FFFFFF" '
            f'fill-opacity="{SMALL_DISC_OPACITY if small else DISC_OPACITY}" fill-rule="evenodd"/>']
    if not small:
        # The hairlines stay out of the opening.
        defs += [f'<clipPath id="open"><path clip-rule="evenodd" d="M 0 0 H 256 V 256 H 0 Z '
                 f'{opening_svg()}"/></clipPath>',
                 gradient('shade', ((0, '#E4E4E4'), (1, '#CACACA')), 38, 218)]
        body.append('<g clip-path="url(#open)" stroke="#FFFFFF" stroke-opacity="0.16" '
                    f'stroke-width="1.25">{circles_svg()}</g>')
    body.append(f'<path d="{petals_svg(scale=s)}" fill="url(#mark)"/>')
    if not small:
        body.append(f'<path d="{shade_svg()}" fill="url(#shade)"/>')
    body.append(f'<path d="{TILE}" stroke="url(#edge)" stroke-width="{rim[2]}"/>')
    return '\n'.join(defs), ('<g clip-path="url(#tile)">\n<rect width="256" height="256" '
                             'fill="url(#bg)"/>\n' + '\n'.join(body) + '\n</g>')


def icon(small=False):
    return svg(*icon_layers(small))


def placed_icon(x, y, size, small):
    """The app icon size wide at (x, y), as defs and body for another drawing."""
    defs, body = icon_layers(small)
    return defs, f'<g transform="translate({f(x)} {f(y)}) scale({f(size / 256)})">\n{body}\n</g>'


# The document icon: a page with its top right corner folded, the app icon on it.
PAGE_LEFT, PAGE_RIGHT, PAGE_TOP, PAGE_BOTTOM, FOLD, CORNER = 44, 212, 14, 242, 52, 10
# The app icon on the page: its width, larger up to 32 px so the flower still shows, and its bottom.
DOC_TILE, SMALL_DOC_TILE, DOC_TILE_BOTTOM = 120, 136, 212


def document(size=256):
    """Windows' icon for the files zelium opens, drawn for size px: the page's edge one pixel wide
    and darker while the app icon on it is small, so the page holds on a white folder."""
    tile = SMALL_DOC_TILE if size <= 32 else DOC_TILE
    small = size * tile / 256 <= SMALL_MAX
    l, r, t, b, k = PAGE_LEFT, PAGE_RIGHT, PAGE_TOP, PAGE_BOTTOM, CORNER
    page = (f'M {l + k} {t} L {r - FOLD} {t} L {r} {t + FOLD} L {r} {b - k} '
            f'A {k} {k} 0 0 1 {r - k} {b} L {l + k} {b} A {k} {k} 0 0 1 {l} {b - k} '
            f'L {l} {t + k} A {k} {k} 0 0 1 {l + k} {t} Z')
    flap = (f'M {r - FOLD} {t} L {r - FOLD} {t + FOLD - k} '
            f'A {k} {k} 0 0 0 {r - FOLD + k} {t + FOLD} L {r} {t + FOLD} Z')
    icon_defs, icon_body = placed_icon(C - tile / 2, DOC_TILE_BOTTOM - tile, tile, small)
    defs = [gradient('page', ((0, '#FFFFFF'), (1, '#F0F0F0')), t, b),
            gradient('flap', ((0, '#E4E4E4'), (1, '#D2D2D2')), t, t + FOLD), icon_defs]
    edge = (f'stroke="#000000" stroke-opacity="{0.32 if small else 0.2}" '
            f'stroke-width="{f(256 / size)}" stroke-linejoin="round"')
    return svg('\n'.join(defs), f'<path d="{page}" fill="url(#page)" {edge}/>\n'
               f'<path d="{flap}" fill="url(#flap)" {edge}/>\n{icon_body}')


# Windows' Start menu tiles, as Chromium draws its own: the icon centred on a transparent square,
# which Windows puts on the tile's colour (#5F6368, Chromium's VisualElementsManifest). Logo.png is
# the 150 px tile at 400%; SmallLogo.png the 70 and 44 px ones, where the icon is 30 to 47 px.
TILES = (('win/Logo.png', 600, 220, False), ('win/SmallLogo.png', 176, 118, True))


def tile_logo(canvas, size, small):
    offset = (canvas - size) / 2
    return svg(*placed_icon(offset, offset, size, small), size=canvas, view=canvas)


# The side panel of the Windows installer's welcome and finish pages (zelium-windows'
# installer/zelium.nsi): the flower without its tile on the tile's graphite, which runs the panel's
# height, and the six circles again, WIZARD_ECHO times larger and fainter, running off its edges.
# The panel is 109 x 193 dialog units, so its size in pixels follows the dialog font, not the scale
# alone, and its shape changes with it; NSIS stretches the picture to it. So each scale gets a
# picture of its own, of the panel's size there (as measured in the installer under Wine, whose
# dialog font has Windows' metrics to a pixel or so), and the installer takes the one for the
# screen's scale. The drawing grows with the panel's width and keeps its place in the height.
WIZARD_SIZES = {100: (164, 314), 125: (191, 386), 150: (245, 458), 175: (273, 555),
                200: (327, 603), 225: (382, 700), 250: (409, 796), 300: (491, 941)}
WIZARD_FLOWER, WIZARD_CY = 0.44, 146 / 314  # the flower's scale at 100%, its centre's height
WIZARD_DISC_OPACITY = 0.07  # half the icon's: the discs fill a larger part of a darker field
WIZARD_ECHO, WIZARD_ECHO_OPACITY = 2.7, 0.06


def wizard(scale=100):
    """The installer's side panel at scale, with the hairlines a pixel wide at 100%."""
    width, height = WIZARD_SIZES[scale]
    k = width / WIZARD_SIZES[100][0]
    cx, cy, s = width / 2, height * WIZARD_CY, WIZARD_FLOWER * k
    echo = s * WIZARD_ECHO

    def placed(scale):
        return f'translate({f(cx - C * scale)} {f(cy - C * scale)}) scale({f(scale)})'

    defs = [gradient('bg', zip((0, 0.5, 1), TILE_BG), 0, height),
            gradient('mark', ((0, '#FAFAFA'), (1, '#E0E0E0')), 38, 218),
            gradient('shade', ((0, '#E4E4E4'), (1, '#CACACA')), 38, 218),
            # The flower's hairlines stay out of the opening, as on the icon.
            f'<clipPath id="open"><path clip-rule="evenodd" d="M -256 -256 H 512 V 512 H -256 Z '
            f'{opening_svg()}"/></clipPath>']
    body = [f'<rect width="{width}" height="{height}" fill="url(#bg)"/>',
            f'<g transform="{placed(echo)}" stroke="#FFFFFF" '
            f'stroke-opacity="{WIZARD_ECHO_OPACITY}" stroke-width="{f(k / echo)}">'
            f'{circles_svg()}</g>',
            f'<g transform="{placed(s)}">',
            f'<path d="{discs_svg()}" fill="#FFFFFF" fill-opacity="{WIZARD_DISC_OPACITY}" '
            'fill-rule="evenodd"/>',
            f'<g clip-path="url(#open)" stroke="#FFFFFF" stroke-opacity="0.14" '
            f'stroke-width="{f(k / s)}">{circles_svg()}</g>',
            f'<path d="{petals_svg()}" fill="url(#mark)"/>',
            f'<path d="{shade_svg()}" fill="url(#shade)"/>', '</g>']
    return (f'<svg width="{width}" height="{height}" viewBox="0 0 {width} {height}" '
            'fill="none" xmlns="http://www.w3.org/2000/svg">\n<defs>\n' + '\n'.join(defs) +
            '\n</defs>\n' + '\n'.join(body) + '\n</svg>\n')


def png_pixels(data):
    """The width, height and RGBA rows of a PNG as resvg writes it (8-bit RGBA, not interlaced)."""
    pos, idat = 8, []
    while pos < len(data):
        length, kind = struct.unpack('>I4s', data[pos:pos + 8])
        chunk = data[pos + 8:pos + 8 + length]
        if kind == b'IHDR':
            width, height, depth, color, _, _, interlace = struct.unpack('>IIBBBBB', chunk)
            if (depth, color, interlace) != (8, 6, 0):
                raise ValueError(f'not an 8-bit RGBA PNG: depth {depth}, colour type {color}')
        elif kind == b'IDAT':
            idat.append(chunk)
        pos += 12 + length
    raw, stride, rows, prior = zlib.decompress(b''.join(idat)), width * 4, [], bytearray(width * 4)
    for y in range(height):
        start = y * (stride + 1)
        kind, line = raw[start], bytearray(raw[start + 1:start + 1 + stride])
        for i in range(stride):
            a = line[i - 4] if i >= 4 else 0
            b, c = prior[i], prior[i - 4] if i >= 4 else 0
            if kind == 1:
                line[i] = (line[i] + a) & 0xFF
            elif kind == 2:
                line[i] = (line[i] + b) & 0xFF
            elif kind == 3:
                line[i] = (line[i] + (a + b) // 2) & 0xFF
            elif kind == 4:
                pa, pb, pc = abs(b - c), abs(a - c), abs(a + b - 2 * c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 0xFF
            elif kind:
                raise ValueError(f'PNG row {y}: unknown filter {kind}')
        rows.append(line)
        prior = line
    return width, height, rows


def bmp(width, height, rows):
    """A 24-bit BMP of opaque RGBA rows, as NSIS's pages load it (LoadImage takes no PNG)."""
    pad = (4 - width * 3 % 4) % 4
    def bgr(row):
        return bytes(b for i in range(0, width * 4, 4) for b in (row[i + 2], row[i + 1], row[i]))

    pixels = b''.join(bgr(row) + b'\0' * pad for row in reversed(rows))
    header = struct.pack('<IiiHHIIiiII', 40, width, height, 1, 24, 0, len(pixels), 3780, 3780, 0, 0)
    return struct.pack('<2sIHHI', b'BM', 14 + len(header) + len(pixels), 0, 0, 54) + header + pixels


def svg(defs, body, size=256, view=256):
    return (f'<svg width="{size}" height="{size}" viewBox="0 0 {view} {view}" fill="none" '
            f'xmlns="http://www.w3.org/2000/svg">\n<defs>\n{defs}\n</defs>\n{body}\n</svg>\n')


def glyph_scale(height):
    outer, _ = lens_tips(RING, R)
    return height / (2 * outer)


def glyph(size, height, fill):
    """The flat mark, petals only, height tall and centred on a size square."""
    s = glyph_scale(height)
    c = size / 2
    path = petals_svg(c, c, s)
    return (f'<svg width="{size}" height="{size}" viewBox="0 0 {size} {size}" '
            f'xmlns="http://www.w3.org/2000/svg">\n<path d="{path}" fill="{fill}"/>\n</svg>\n')


def wordmark(color):
    """140x32: the mark and the name, like Helium's chrome://version logo."""
    s = glyph_scale(28)
    path = petals_svg(14, 16, s)
    return ('<svg width="140" height="32" viewBox="0 0 140 32" xmlns="http://www.w3.org/2000/svg">\n'
            f'<path d="{path}" fill="{color}"/>\n'
            f'<text x="35" y="27" font-family="Inter" font-weight="500" font-size="30" '
            f'letter-spacing="-0.4" fill="{color}">Zelium</text>\n</svg>\n')


def vector_icon(commands):
    lines = ['// Copyright 2026 The zelium Authors', '// Generated by branding/gen.py.', '']
    return '\n'.join(lines + commands) + '\n'


def num(v):
    s = f'{v:.2f}'.rstrip('0').rstrip('.')
    return s if '.' not in s else s + 'f'


def petal_commands(cx, cy, scale):
    r = num(R * scale)
    out = []
    for k in range(6):
        right, tip, left = petal_points(60 * k, cx, cy, scale)
        out += [f'MOVE_TO, {num(right[0])}, {num(right[1])},',
                f'ARC_TO, {r}, {r}, 0, 0, 0, {num(tip[0])}, {num(tip[1])},',
                f'ARC_TO, {r}, {r}, 0, 0, 0, {num(left[0])}, {num(left[1])},',
                'CLOSE,']
    return out


def mono_icon():
    """product_logo.icon: the flat mark on Chromium's 56 canvas, as tall as Helium's."""
    return vector_icon(['CANVAS_DIMENSIONS, 56,'] + petal_commands(28, 28, glyph_scale(54)))


def color_icon():
    """product_logo_color.icon: the small app icon, flat (vector icons have no gradients)."""
    tile = ['MOVE_TO, 76, 0,', 'LINE_TO, 180, 0,', 'CUBIC_TO, 232, 0, 256, 24, 256, 76,',
            'LINE_TO, 256, 180,', 'CUBIC_TO, 256, 232, 232, 256, 180, 256,', 'LINE_TO, 76, 256,',
            'CUBIC_TO, 24, 256, 0, 232, 0, 180,', 'LINE_TO, 0, 76,', 'CUBIC_TO, 0, 24, 24, 0, 76, 0,',
            'CLOSE,']
    s = SMALL_SCALE
    start, arcs = disc_outline(s, SMALL_DISC_REACH)
    discs = [f'MOVE_TO, {num(start[0])}, {num(start[1])},']
    discs += [f'ARC_TO, {num(r)}, {num(r)}, 0, 0, 1, {num(t[0])}, {num(t[1])},' for r, t in arcs]
    discs.append('CLOSE,')
    corner = APOTHEM / math.cos(math.radians(30)) * s
    hole = [at(30 + 60 * k, corner) for k in range(6)]
    # The tile in the middle stop's grey; the discs as translucent white.
    gray = ', '.join([f'0x{SMALL_TILE_BG[1][1:3]}'] * 3)
    alpha = f'0x{round(SMALL_DISC_OPACITY * 255):02X}'
    discs.append(f'MOVE_TO, {num(hole[0][0])}, {num(hole[0][1])},')
    discs += [f'LINE_TO, {num(q[0])}, {num(q[1])},' for q in hole[1:]]
    discs.append('CLOSE,')
    return vector_icon(['CANVAS_DIMENSIONS, 256,',
                        'NEW_PATH,', f'PATH_COLOR_ARGB, 0xFF, {gray},'] + tile +
                       ['NEW_PATH,', f'PATH_COLOR_ARGB, {alpha}, 0xFF, 0xFF, 0xFF,'] + discs +
                       ['NEW_PATH,', 'PATH_COLOR_ARGB, 0xFF, 0xEE, 0xEE, 0xEE,'] +
                       petal_commands(C, C, s))


# The largest size that gets the small drawing: the 24 px taskbar of a 150% screen is 36, and 32 is
# also the 16 px icon of a 200% screen.
SMALL_MAX = 40
# Chromium's resources take all but 22, which is only for the Linux icon theme (the development
# package and zelium-linux): a 22 px panel would otherwise scale another size.
SIZES = (16, 22, 24, 32, 48, 64, 128, 256)
# Windows' .ico: the sizes Windows asks for at 100% to 250% scaling (Microsoft's list), and 128.
ICO_SIZES = (16, 20, 24, 30, 32, 36, 40, 48, 60, 64, 72, 80, 96, 128, 256)


def ico(images):
    """An .ico of (size, PNG) pairs: PNG entries, which Windows reads in every size since Vista."""
    out = [struct.pack('<HHH', 0, 1, len(images))]
    offset = 6 + 16 * len(images)
    for size, png in images:
        out.append(struct.pack('<BBBBHHII', size % 256, size % 256, 0, 0, 1, 32, len(png), offset))
        offset += len(png)
    return b''.join(out + [png for _, png in images])


# macOS' app icon: the tile on Apple's grid (its icon template since Big Sur), 824 of a 1024 canvas
# wide in the middle, over a soft shadow, so that it is as large in the Dock and Finder as other
# apps' icons. Full bleed, it would stand a fifth larger than its neighbours.
MAC_TILE = 824 / 1024
MAC_SHADOW = (0.3, 10 / 1024, 10 / 1024)  # opacity, blur (standard deviation), drop; of the canvas
# app.icns: every image type and its size in pixels, all of them PNG. A @2x type has the picture of
# the 1x type twice its size.
ICNS_TYPES = (('icp4', 16), ('icp5', 32), ('icp6', 64), ('ic07', 128), ('ic08', 256),
              ('ic09', 512), ('ic10', 1024), ('ic11', 32), ('ic12', 64), ('ic13', 256),
              ('ic14', 512))


def mac_icon(size=256):
    """The macOS app icon drawn for size px: the small drawing while the tile is up to SMALL_MAX.
    The tile's edges fall on whole pixels: it is the next whole number of pixels wide whose parity
    is size's, 14 px at 16 and 104 at 128, and as Apple's grid has it from 256 up."""
    pixels = math.ceil(size * MAC_TILE)
    pixels += (size - pixels) % 2
    tile = 256 * pixels / size
    offset = (256 - tile) / 2
    opacity, blur, drop = MAC_SHADOW
    defs, body = placed_icon(offset, offset, tile, pixels <= SMALL_MAX)
    defs += f'\n<filter id="shadow"><feGaussianBlur stdDeviation="{f(blur * 256)}"/></filter>'
    shadow = (f'<g filter="url(#shadow)"><path d="{TILE}" fill="#000000" '
              f'fill-opacity="{opacity}" transform="translate({f(offset)} '
              f'{f(offset + drop * 256)}) scale({f(tile / 256)})"/></g>')
    return svg(defs, f'{shadow}\n{body}')


def icns(images):
    """An .icns of (type, PNG) pairs: a header and the images, each with its type and length."""
    chunks = [struct.pack('>4sI', kind.encode('ascii'), 8 + len(png)) + png for kind, png in images]
    return struct.pack('>4sI', b'icns', 8 + sum(map(len, chunks))) + b''.join(chunks)


def write_sources():
    (HERE / 'svg').mkdir(exist_ok=True)
    (HERE / 'icon').mkdir(exist_ok=True)
    files = {
        'svg/icon.svg': icon(),
        'svg/icon-small.svg': icon(small=True),
        'svg/document.svg': document(),
        # The mark on WebUI's 24 px grid: cr:chrome-product, the zl:lotus twin in
        # chromium/ui/webui/resources/cr_elements/zelium_icons.ts carries the same path.
        'svg/mark-24.svg': glyph(24, 22, 'currentColor'),
        'svg/mono-22.svg': glyph(22, 20, MONO),
        'svg/favicon-16.svg': glyph(16, 15, MONO),
        'svg/favicon-32.svg': glyph(32, 30, MONO),
        'svg/wordmark.svg': wordmark('#000000'),
        'svg/wordmark-white.svg': wordmark('#FFFFFF'),
        'icon/product_logo.icon': mono_icon(),
        'icon/product_logo_color.icon': color_icon(),
        'svg/wizard.svg': wizard(),
        'svg/icon-mac.svg': mac_icon(),
    }
    for name, canvas, size, small in TILES:
        files[f'svg/tile-{Path(name).stem}.svg'] = tile_logo(canvas, size, small)
    for name, text in files.items():
        (HERE / name).write_text(text, encoding='utf-8')


def render(source, out, size, fonts=None):
    cmd = ['resvg', '-w', str(size), '-h', str(size)]
    if fonts:
        cmd = ['resvg', '-w', str(size * 140 // 32) if 'wordmark' in source else str(size),
               '-h', str(size), '--skip-system-fonts', '--use-fonts-dir', fonts]
    subprocess.run(cmd + [str(HERE / source), str(HERE / out)], check=True)


def write_ico(out, drawing):
    """An .ico of ICO_SIZES, each rendered from the SVG drawing(size) returns."""
    with tempfile.TemporaryDirectory() as tmp:
        images = []
        for size in ICO_SIZES:
            source, png = Path(tmp) / f'{size}.svg', Path(tmp) / f'{size}.png'
            source.write_text(drawing(size), encoding='utf-8')
            render(source, png, size)
            images.append((size, png.read_bytes()))
    (HERE / out).write_bytes(ico(images))


def write_icns(out):
    """macOS' .icns of ICNS_TYPES, each size rendered once from mac_icon(size)."""
    (HERE / out).parent.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        pngs = {}
        for size in sorted({size for _, size in ICNS_TYPES}):
            source, png = Path(tmp) / f'{size}.svg', Path(tmp) / f'{size}.png'
            source.write_text(mac_icon(size), encoding='utf-8')
            render(source, png, size)
            pngs[size] = png.read_bytes()
    (HERE / out).write_bytes(icns([(kind, pngs[size]) for kind, size in ICNS_TYPES]))


def write_wizard():
    (HERE / 'win/installer').mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        for scale, (width, height) in WIZARD_SIZES.items():
            source, png = Path(tmp) / f'{scale}.svg', Path(tmp) / f'{scale}.png'
            source.write_text(wizard(scale), encoding='utf-8')
            subprocess.run(['resvg', '-w', str(width), '-h', str(height), str(source), str(png)],
                           check=True)
            picture = bmp(*png_pixels(png.read_bytes()))
            (HERE / f'win/installer/wizard_{scale}.bmp').write_bytes(picture)


def icon_drawing(size):
    return 'svg/icon-small.svg' if size <= SMALL_MAX else 'svg/icon.svg'


def write_pngs(fonts):
    if not shutil.which('resvg'):
        raise SystemExit('gen.py: resvg is not on PATH; run in `nix shell nixpkgs#resvg`')
    (HERE / 'png').mkdir(exist_ok=True)
    (HERE / 'win').mkdir(exist_ok=True)
    for size in SIZES:
        render(icon_drawing(size), f'png/product_logo_{size}.png', size)
    write_ico('win/app.ico', lambda size: icon(small=size <= SMALL_MAX))
    write_ico('win/document.ico', document)
    write_icns('mac/app.icns')
    for name, canvas, _, _ in TILES:
        render(f'svg/tile-{Path(name).stem}.svg', name, canvas)
    write_wizard()
    render('svg/mono-22.svg', 'png/product_logo_22_mono.png', 22)
    render('svg/favicon-16.svg', 'png/favicon_ntp_16.png', 16)
    render('svg/favicon-32.svg', 'png/favicon_ntp_32.png', 32)
    fonts = str(Path(fonts) / 'share/fonts/truetype')
    render('svg/wordmark.svg', 'png/product_logo.png', 32, fonts)
    render('svg/wordmark.svg', 'png/product_logo_200.png', 64, fonts)
    render('svg/wordmark-white.svg', 'png/product_logo_white.png', 32, fonts)
    render('svg/wordmark-white.svg', 'png/product_logo_white_200.png', 64, fonts)
    # The name logo of the payment request dialog's header, 22 px tall.
    render('svg/wordmark.svg', 'png/product_logo_name_22.png', 22, fonts)
    render('svg/wordmark.svg', 'png/product_logo_name_22_200.png', 44, fonts)
    render('svg/wordmark-white.svg', 'png/product_logo_name_22_white.png', 22, fonts)
    render('svg/wordmark-white.svg', 'png/product_logo_name_22_white_200.png', 44, fonts)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    parser.add_argument('--png', action='store_true', help='also render png/ with resvg')
    parser.add_argument('--fonts', help='the Inter package (for the wordmark)')
    args = parser.parse_args()
    write_sources()
    if args.png:
        if not args.fonts:
            parser.error('--png needs --fonts')
        write_pngs(args.fonts)


if __name__ == '__main__':
    main()
