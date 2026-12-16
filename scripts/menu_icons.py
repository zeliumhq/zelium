#!/usr/bin/env python3
"""Regenerates the lucide icons of menus in chromium/ui/views/controls/menu/menu_icons.{h,cc}.

    npm pack lucide-static@1.91.0 && tar -xzf lucide-static-1.91.0.tgz
    scripts/menu_icons.py package/icons

ICONS below lists them. Every element of an SVG becomes absolute commands of one stroked path on
lucide's 24 unit canvas, and a shorthand curve gets its reflected control point written out, since
gfx has no relative cubic shorthand. The script rewrites the paths, the enum, the MENU_ICON list
and the switch of the two files and leaves the rest of them as it is. See docs/menus.md.
"""
import re
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

# The enum name, the lucide file, and whether the icon flips in RTL.
ICONS = [
    ('kActivity', 'activity', False),
    ('kAppWindow', 'app-window', False),
    ('kArrowDownToLine', 'arrow-down-to-line', False),
    ('kArrowDownUp', 'arrow-down-up', False),
    ('kArrowLeft', 'arrow-left', True),
    ('kArrowLeftToLine', 'arrow-left-to-line', False),
    ('kArrowRight', 'arrow-right', True),
    ('kArrowRightLeft', 'arrow-right-left', False),
    ('kArrowRightToLine', 'arrow-right-to-line', False),
    ('kArrowUpToLine', 'arrow-up-to-line', False),
    ('kAudioLines', 'audio-lines', False),
    ('kBan', 'ban', False),
    ('kBookA', 'book-a', False),
    ('kBookmark', 'bookmark', False),
    ('kBookmarkPlus', 'bookmark-plus', False),
    ('kBookMinus', 'book-minus', False),
    ('kBookOpen', 'book-open', False),
    ('kBookOpenText', 'book-open-text', False),
    ('kBookPlus', 'book-plus', False),
    ('kBuilding2', 'building-2', False),
    ('kCaptions', 'captions', False),
    ('kCast', 'cast', False),
    ('kCheck', 'check', False),
    ('kChevronRight', 'chevron-right', True),
    ('kChevronsDown', 'chevrons-down', False),
    ('kChevronsUp', 'chevrons-up', False),
    ('kCircleCheck', 'circle-check', False),
    ('kCircleDot', 'circle-dot', False),
    ('kCircleSmall', 'circle-small', False),
    ('kClipboardPaste', 'clipboard-paste', False),
    ('kClipboardType', 'clipboard-type', False),
    ('kCodeXml', 'code-xml', False),
    ('kColumns2', 'columns-2', False),
    ('kCopy', 'copy', False),
    ('kCopyPlus', 'copy-plus', False),
    ('kCopyX', 'copy-x', False),
    ('kDownload', 'download', False),
    ('kEarth', 'earth', False),
    ('kEraser', 'eraser', False),
    ('kEye', 'eye', False),
    ('kEyeOff', 'eye-off', False),
    ('kFile', 'file', False),
    ('kFileCheck', 'file-check', False),
    ('kFileClock', 'file-clock', False),
    ('kFolderOpen', 'folder-open', False),
    ('kFolderPlus', 'folder-plus', False),
    ('kGlobe', 'globe', False),
    ('kGrid2x2Plus', 'grid-2x2-plus', False),
    ('kGrid2x2X', 'grid-2x2-x', False),
    ('kGrip', 'grip', False),
    ('kGroup', 'group', False),
    ('kHatGlasses', 'hat-glasses', False),
    ('kHistory', 'history', False),
    ('kHouse', 'house', False),
    ('kImage', 'image', False),
    ('kInfo', 'info', False),
    ('kKeyRound', 'key-round', False),
    # The keys of shortcuts, which never flip.
    ('kKeyBackspace', 'delete', False),
    ('kKeyDown', 'arrow-down', False),
    ('kKeyEnter', 'corner-down-left', False),
    ('kKeyLeft', 'arrow-left', False),
    ('kKeyRight', 'arrow-right', False),
    ('kKeyShift', 'arrow-big-up', False),
    ('kKeySpace', 'space', False),
    ('kKeyUp', 'arrow-up', False),
    ('kLanguages', 'languages', False),
    ('kLayersPlus', 'layers-plus', False),
    ('kLayoutGrid', 'layout-grid', False),
    ('kLibraryBig', 'library-big', False),
    ('kLink', 'link', False),
    ('kListTree', 'list-tree', False),
    ('kListX', 'list-x', False),
    ('kMaximize2', 'maximize-2', False),
    ('kMinimize', 'minimize', False),
    ('kMinimize2', 'minimize-2', False),
    ('kMinus', 'minus', False),
    ('kMoon', 'moon', False),
    ('kMoonStar', 'moon-star', False),
    ('kMousePointerClick', 'mouse-pointer-click', False),
    ('kPalette', 'palette', False),
    ('kPanelBottom', 'panel-bottom', False),
    ('kPanelBottomClose', 'panel-bottom-close', False),
    ('kPanelLeft', 'panel-left', False),
    ('kPanelLeftClose', 'panel-left-close', False),
    ('kPanelLeftOpen', 'panel-left-open', False),
    ('kPanelRight', 'panel-right', False),
    ('kPanelRightClose', 'panel-right-close', False),
    ('kPanelTop', 'panel-top', False),
    ('kPanelTopClose', 'panel-top-close', False),
    ('kPause', 'pause', False),
    ('kPencil', 'pencil', False),
    ('kPictureInPicture', 'picture-in-picture-2', False),
    ('kPilcrow', 'pilcrow', False),
    ('kPilcrowLeft', 'pilcrow-left', False),
    ('kPilcrowRight', 'pilcrow-right', False),
    ('kPin', 'pin', False),
    ('kPinOff', 'pin-off', False),
    ('kPlay', 'play', False),
    ('kPlus', 'plus', False),
    ('kPrinter', 'printer', False),
    ('kPuzzle', 'puzzle', False),
    ('kQrCode', 'qr-code', False),
    ('kRedo', 'redo-2', True),
    ('kRefreshCw', 'refresh-cw', False),
    ('kRepeat', 'repeat', False),
    ('kReplace', 'replace', False),
    ('kRotateCcw', 'rotate-ccw', False),
    ('kRotateCcwSquare', 'rotate-ccw-square', False),
    ('kRotateCw', 'rotate-cw', False),
    ('kRotateCwSquare', 'rotate-cw-square', False),
    ('kRows2', 'rows-2', False),
    ('kSave', 'save', False),
    ('kScanSearch', 'scan-search', False),
    ('kScissors', 'scissors', False),
    ('kSearch', 'search', False),
    ('kSend', 'send', False),
    ('kSettings', 'settings', False),
    ('kShield', 'shield', False),
    ('kSlidersHorizontal', 'sliders-horizontal', False),
    ('kSmile', 'smile', False),
    ('kSmilePlus', 'smile-plus', False),
    ('kSpellCheck', 'spell-check', False),
    ('kSpellCheck2', 'spell-check-2', False),
    ('kSquareArrowOutUpRight', 'square-arrow-out-up-right', False),
    ('kSquareMousePointer', 'square-mouse-pointer', False),
    ('kSquarePlus', 'square-plus', False),
    ('kStar', 'star', False),
    ('kTextSelect', 'text-select', False),
    ('kTrash', 'trash-2', False),
    ('kUndo', 'undo-2', True),
    ('kUngroup', 'ungroup', False),
    ('kUnlink', 'unlink', False),
    ('kUserRound', 'user-round', False),
    ('kVolume', 'volume-2', False),
    ('kVolumeX', 'volume-x', False),
    ('kWrench', 'wrench', False),
    ('kX', 'x', False),
    ('kZoomIn', 'zoom-in', False),
    ('kZoomOut', 'zoom-out', False),
]

TOKEN = re.compile(r'[MmLlHhVvCcSsQqTtAaZz]|[-+]?(?:\d*\.\d+|\d+\.?)(?:[eE][-+]?\d+)?')
ARITY = dict(M=2, L=2, H=1, V=1, C=6, S=4, Q=4, T=2, A=7, Z=0)


def num(value):
    value = round(float(value), 4)
    if value == int(value):
        return str(int(value))
    return ('%.4f' % value).rstrip('0').rstrip('.') + 'f'


def split_arc_flags(d):
    # Expand compact arc flags: after the 3rd number of an arc segment, flags are 0 or 1.
    out = []
    i = 0
    command = None
    count = 0
    pattern = re.compile(r'\s*,?\s*([MmLlHhVvCcSsQqTtAaZz]|[-+]?(?:\d*\.\d+|\d+\.?)(?:[eE][-+]?\d+)?)')
    while i < len(d):
        if command in ('A', 'a') and count % 7 in (3, 4):
            m = re.compile(r'\s*,?\s*([01])').match(d, i)
            if m:
                out.append(m.group(1))
                i = m.end()
                count += 1
                continue
        m = pattern.match(d, i)
        if not m:
            if d[i:].strip() == '':
                break
            raise ValueError('cannot parse %r at %d' % (d, i))
        token = m.group(1)
        i = m.end()
        if token.isalpha():
            command = token
            count = 0
        else:
            count += 1
        out.append(token)
    return out


def path_commands(d):
    tokens = split_arc_flags(d)
    out = []
    x = y = 0.0
    start = (0.0, 0.0)
    last_cubic = None
    last_quad = None
    i = 0
    command = None
    while i < len(tokens):
        if tokens[i].isalpha():
            command = tokens[i]
            i += 1
            if command in 'Zz':
                out.append(['CLOSE'])
                x, y = start
                last_cubic = last_quad = None
                continue
        upper = command.upper()
        rel = command.islower()
        args = [float(t) for t in tokens[i:i + ARITY[upper]]]
        i += ARITY[upper]
        cubic = quad = None
        if upper == 'M':
            nx, ny = (x + args[0], y + args[1]) if rel else args
            out.append(['MOVE_TO', nx, ny])
            x, y = nx, ny
            start = (x, y)
            command = 'l' if rel else 'L'
        elif upper == 'L':
            nx, ny = (x + args[0], y + args[1]) if rel else args
            out.append(['LINE_TO', nx, ny])
            x, y = nx, ny
        elif upper == 'H':
            x = x + args[0] if rel else args[0]
            out.append(['LINE_TO', x, y])
        elif upper == 'V':
            y = y + args[0] if rel else args[0]
            out.append(['LINE_TO', x, y])
        elif upper in 'CS':
            if upper == 'C':
                pts = args
                if rel:
                    pts = [pts[0] + x, pts[1] + y, pts[2] + x, pts[3] + y, pts[4] + x, pts[5] + y]
            else:
                c2x, c2y, ex, ey = args
                if rel:
                    c2x, c2y, ex, ey = c2x + x, c2y + y, ex + x, ey + y
                c1x, c1y = (2 * x - last_cubic[0], 2 * y - last_cubic[1]) if last_cubic else (x, y)
                pts = [c1x, c1y, c2x, c2y, ex, ey]
            out.append(['CUBIC_TO'] + pts)
            cubic = (pts[2], pts[3])
            x, y = pts[4], pts[5]
        elif upper in 'QT':
            if upper == 'Q':
                pts = args
                if rel:
                    pts = [pts[0] + x, pts[1] + y, pts[2] + x, pts[3] + y]
            else:
                ex, ey = args
                if rel:
                    ex, ey = ex + x, ey + y
                cx, cy = (2 * x - last_quad[0], 2 * y - last_quad[1]) if last_quad else (x, y)
                pts = [cx, cy, ex, ey]
            out.append(['QUADRATIC_TO'] + pts)
            quad = (pts[0], pts[1])
            x, y = pts[2], pts[3]
        elif upper == 'A':
            rx, ry, rot, large, sweep, ex, ey = args
            if rel:
                ex, ey = ex + x, ey + y
            out.append(['ARC_TO', rx, ry, rot, large, sweep, ex, ey])
            x, y = ex, ey
        last_cubic = cubic
        last_quad = quad
    return out


def element_commands(el):
    tag = el.tag.split('}')[-1]
    a = el.attrib
    f = lambda k, d=0: float(a.get(k, d))
    if tag == 'path':
        return path_commands(a['d'])
    if tag == 'circle':
        return [['CIRCLE', f('cx'), f('cy'), f('r')]]
    if tag == 'ellipse':
        return [['OVAL', f('cx'), f('cy'), f('rx'), f('ry')]]
    if tag == 'line':
        return [['MOVE_TO', f('x1'), f('y1')], ['LINE_TO', f('x2'), f('y2')]]
    if tag in ('polyline', 'polygon'):
        values = [float(v) for v in re.split(r'[\s,]+', a['points'].strip())]
        pts = list(zip(values[::2], values[1::2]))
        out = [['MOVE_TO', *pts[0]]] + [['LINE_TO', *p] for p in pts[1:]]
        if tag == 'polygon':
            out.append(['CLOSE'])
        return out
    if tag == 'rect':
        rx = f('rx', a.get('ry', 0))
        ry = f('ry', a.get('rx', 0))
        if rx != ry:
            raise ValueError('elliptic rect corners')
        if rx:
            return [['ROUND_RECT', f('x'), f('y'), f('width'), f('height'), rx]]
        x, y, w, h = f('x'), f('y'), f('width'), f('height')
        return [['MOVE_TO', x, y], ['LINE_TO', x + w, y], ['LINE_TO', x + w, y + h],
                ['LINE_TO', x, y + h], ['CLOSE']]
    raise ValueError('unknown element ' + tag)


def convert(path, flips):
    root = ET.parse(path).getroot()
    assert root.attrib.get('viewBox') == '0 0 24 24', path
    assert root.attrib.get('stroke-width') == '2', path
    lines = ['gfx::CANVAS_DIMENSIONS, 24,']
    if flips:
        lines.append('gfx::FLIPS_IN_RTL,')
    lines.append('gfx::STROKE, 2,')
    for el in root:
        # A filled dot smaller than the stroke is covered by the stroke alone.
        filled = 'fill' in el.attrib and el.attrib['fill'] != 'none'
        if filled and not (el.tag.endswith('circle') and float(el.attrib['r']) * 2 <= 2):
            raise ValueError('%s has a filled element' % path)
        for command in element_commands(el):
            lines.append(', '.join(['gfx::' + command[0]] + [num(v) for v in command[1:]]) + ',')
    lines[-1] = lines[-1].rstrip(',')
    return lines


def main():
    icons_dir = sys.argv[1]
    menu = Path(__file__).resolve().parent.parent / 'chromium/ui/views/controls/menu'
    names = [name for name, _, _ in ICONS]
    paths = []
    for name, file, flips in ICONS:
        paths.append('// lucide "%s".' % file)
        paths.append('constexpr gfx::PathElement %sPath[] = {' % name)
        paths += ['    ' + line for line in convert('%s/%s.svg' % (icons_dir, file), flips)]
        paths += ['};', '']

    header = (menu / 'menu_icons.h').read_text()
    header = re.sub(r'enum class MenuIcon \{\n.*?\n\};',
                    'enum class MenuIcon {\n%s\n};' % '\n'.join('  %s,' % n for n in names),
                    header, flags=re.S)
    (menu / 'menu_icons.h').write_text(header)

    cc = (menu / 'menu_icons.cc').read_text()
    start = cc.index('// clang-format off\n') + len('// clang-format off\n')
    end = cc.index('// clang-format on')
    cc = cc[:start] + '\n'.join(paths).rstrip() + '\n' + cc[end:]
    cc = re.sub(r'(MENU_ICON\(k\w+\)\n)+', ''.join('MENU_ICON(%s)\n' % n for n in names), cc)
    cc = re.sub(r'  switch \(icon\) \{\n.*?\n  \}\n',
                '  switch (icon) {\n%s\n  }\n' % '\n'.join(
                    '    case MenuIcon::%s:\n      return %sIcon;' % (n, n) for n in names),
                cc, flags=re.S)
    (menu / 'menu_icons.cc').write_text(cc)


if __name__ == '__main__':
    main()
