#!/usr/bin/env python3
"""Draws zelium's logo into every file Helium's branding replaces (docs/branding.md).

The mark is a six-petal lotus: six circles of radius R on a ring of radius RING around the centre,
the first 30 degrees right of up. Where two neighbours overlap they make a petal; a hexagonal
opening is cut out of the middle. The app icon puts it on a graphite tile over the faint discs of
the six circles, with a translucent second tier of petals between the front ones and the circles
drawn as hairlines. Small sizes drop the hairlines and the back tier and draw the flower larger.

    gen.py              writes svg/ and icon/ (no dependencies)
    gen.py --png        also renders png/ with resvg (`nix shell nixpkgs#resvg`); the wordmark
                        needs Inter: --fonts $(nix build nixpkgs#inter --no-link --print-out-paths)
"""

import argparse
import math
import shutil
import subprocess
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent

C = 128  # centre of the 256 canvas
RING, R = 60, 48  # front circles
APOTHEM = 24  # hexagonal opening
BACK_RING, BACK_R = 66, 50  # back tier: its circles sit behind the front petals
SMALL_SCALE = 1.15  # flower size in the small icon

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


def discs_svg(scale=1.0):
    """The outline of the six circles, with the opening cut out (even-odd)."""
    outer, _ = lens_tips(RING, R)
    r = f(R * scale)
    tips = [at(60 * k, outer * scale) for k in range(7)]
    path = f'M {p(tips[0])} ' + ' '.join(f'A {r} {r} 0 0 1 {p(t)}' for t in tips[1:]) + ' Z'
    return f'{path} {opening_svg(scale)}'


def back_svg():
    """The back tier: a lens between each pair of front petals, under them."""
    outer, inner = lens_tips(BACK_RING, BACK_R)
    r = f(BACK_R)
    out = []
    for k in range(6):
        angle = 30 + 60 * k
        a, b = at(angle, inner), at(angle, outer)
        out.append(f'M {p(a)} A {r} {r} 0 0 0 {p(b)} A {r} {r} 0 0 0 {p(a)} Z')
    return ' '.join(out)


def circles_svg():
    return ''.join(f'<circle cx="{f(x)}" cy="{f(y)}" r="{R}"/>'
                   for x, y in (at(30 + 60 * k, RING) for k in range(6)))


DEFS = f'''<clipPath id="tile"><path d="{TILE}"/></clipPath>
<linearGradient id="bg" x1="0" y1="0" x2="0" y2="256" gradientUnits="userSpaceOnUse"><stop offset="0" stop-color="#262626"/><stop offset="0.5" stop-color="#1B1B1B"/><stop offset="1" stop-color="#121212"/></linearGradient>
<linearGradient id="edge" x1="0" y1="0" x2="0" y2="256" gradientUnits="userSpaceOnUse"><stop offset="0" stop-color="#FFFFFF" stop-opacity="0.22"/><stop offset="1" stop-color="#FFFFFF" stop-opacity="0.08"/></linearGradient>
<linearGradient id="mark" x1="0" y1="38" x2="0" y2="218" gradientUnits="userSpaceOnUse"><stop offset="0" stop-color="#FAFAFA"/><stop offset="1" stop-color="#E0E0E0"/></linearGradient>'''


def icon(small=False):
    """The app icon; small: without hairlines and back tier, the flower SMALL_SCALE larger."""
    s = SMALL_SCALE if small else 1.0
    defs = DEFS
    body = []
    body.append(f'<path d="{discs_svg(s)}" fill="#FFFFFF" fill-opacity="0.14" fill-rule="evenodd"/>')
    if not small:
        # The hairlines stay out of the opening and out from under the back tier.
        defs += (f'\n<clipPath id="open"><path clip-rule="evenodd" d="M 0 0 H 256 V 256 H 0 Z '
                 f'{opening_svg()}"/></clipPath>'
                 f'\n<clipPath id="back"><path clip-rule="evenodd" d="M 0 0 H 256 V 256 H 0 Z '
                 f'{back_svg()}"/></clipPath>')
        body.append('<g clip-path="url(#open)"><g clip-path="url(#back)" stroke="#FFFFFF" '
                    f'stroke-opacity="0.16" stroke-width="1.25">{circles_svg()}</g></g>')
        body.append(f'<path d="{back_svg()}" clip-path="url(#open)" fill="#FFFFFF" fill-opacity="0.21"/>')
    body.append(f'<path d="{petals_svg(scale=s)}" fill="url(#mark)"/>')
    return svg(defs, f'<g clip-path="url(#tile)">\n<rect width="256" height="256" fill="url(#bg)"/>\n'
               + '\n'.join(body) + f'\n<path d="{TILE}" stroke="url(#edge)" stroke-width="4"/>\n</g>')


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
    outer, _ = lens_tips(RING, R)
    s = SMALL_SCALE
    r = num(R * s)
    tips = [at(60 * k, outer * s) for k in range(7)]
    discs = [f'MOVE_TO, {num(tips[0][0])}, {num(tips[0][1])},']
    discs += [f'ARC_TO, {r}, {r}, 0, 0, 1, {num(t[0])}, {num(t[1])},' for t in tips[1:]]
    discs.append('CLOSE,')
    corner = APOTHEM / math.cos(math.radians(30)) * s
    hole = [at(30 + 60 * k, corner) for k in range(6)]
    discs.append(f'MOVE_TO, {num(hole[0][0])}, {num(hole[0][1])},')
    discs += [f'LINE_TO, {num(q[0])}, {num(q[1])},' for q in hole[1:]]
    discs.append('CLOSE,')
    return vector_icon(['CANVAS_DIMENSIONS, 256,',
                        'NEW_PATH,', 'PATH_COLOR_ARGB, 0xFF, 0x1B, 0x1B, 0x1B,'] + tile +
                       ['NEW_PATH,', 'PATH_COLOR_ARGB, 0x24, 0xFF, 0xFF, 0xFF,'] + discs +
                       ['NEW_PATH,', 'PATH_COLOR_ARGB, 0xFF, 0xEE, 0xEE, 0xEE,'] +
                       petal_commands(C, C, s))


# Which drawing each app icon size gets.
SMALL_SIZES = (16, 24)
SIZES = (16, 24, 32, 48, 64, 128, 256)


def write_sources():
    (HERE / 'svg').mkdir(exist_ok=True)
    (HERE / 'icon').mkdir(exist_ok=True)
    files = {
        'svg/icon.svg': icon(),
        'svg/icon-small.svg': icon(small=True),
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
    }
    for name, text in files.items():
        (HERE / name).write_text(text, encoding='utf-8')


def render(source, out, size, fonts=None):
    cmd = ['resvg', '-w', str(size), '-h', str(size)]
    if fonts:
        cmd = ['resvg', '-w', str(size * 140 // 32) if 'wordmark' in source else str(size),
               '-h', str(size), '--skip-system-fonts', '--use-fonts-dir', fonts]
    subprocess.run(cmd + [str(HERE / source), str(HERE / out)], check=True)


def write_pngs(fonts):
    if not shutil.which('resvg'):
        raise SystemExit('gen.py: resvg is not on PATH; run in `nix shell nixpkgs#resvg`')
    (HERE / 'png').mkdir(exist_ok=True)
    for size in SIZES:
        source = 'svg/icon-small.svg' if size in SMALL_SIZES else 'svg/icon.svg'
        render(source, f'png/product_logo_{size}.png', size)
    render('svg/mono-22.svg', 'png/product_logo_22_mono.png', 22)
    render('svg/favicon-16.svg', 'png/favicon_ntp_16.png', 16)
    render('svg/favicon-32.svg', 'png/favicon_ntp_32.png', 32)
    fonts = str(Path(fonts) / 'share/fonts/truetype')
    render('svg/wordmark.svg', 'png/product_logo.png', 32, fonts)
    render('svg/wordmark.svg', 'png/product_logo_200.png', 64, fonts)
    render('svg/wordmark-white.svg', 'png/product_logo_white.png', 32, fonts)
    render('svg/wordmark-white.svg', 'png/product_logo_white_200.png', 64, fonts)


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
