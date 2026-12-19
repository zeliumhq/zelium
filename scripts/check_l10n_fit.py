#!/usr/bin/env python3
"""Checks that the translated labels of zelium's own settings surfaces fit their place.

    check_l10n_fit.py                     every language, problems only
    check_l10n_fit.py --locale de,ru      some languages (English is always measured)
    check_l10n_fit.py --all               every measured label, also those that fit
    check_l10n_fit.py --json              the measurements as JSON
    check_l10n_fit.py --strict            exit 1 when a label overflows or wraps

It lays out copies of the Settings sidebar, the Browser language row and the Appearance page's
cards and chips in a headless Chromium, once for English and once for each language of
i18n/zelium (and es-419, fr-CA and zh-HK, which take a close one's), and measures the rendered
text against the room it has: the width of a sidebar item's name next to its icon, whether a
card's name or a row of chips breaks onto another line, whether "Browser language" still fits
beside Relaunch and the menu. The labels of the native sidebar (omnibox placeholder, a space's
New Tab row and its creation form) are measured as well, against estimated widths, as advice.

The copies use the stylesheets of this checkout where zelium owns them (zelium_tokens.css with
Inter, zelium_settings_menu.css, pref_chip.css, miniature_cards.css, zelium_layout_page.css,
zelium_browser_language.css) and, where the rules are Chromium's as webui-design.patch changes
them, the values below in MIRRORED_CSS; the run warns when the patch no longer has them. The
sidebar's items and the chips are read from zelium_tabs.ts and zelium_layout_page.html.ts.

zelium's strings come from i18n/zelium/<lang>.json as apply_i18n.py would write them. The
sidebar also shows Chromium's own page names (General, Search engine, Reset settings, About
Zelium...), which only a built tree has: they are read from its locales/<lang>.pak, from the tree
that --tree or ZELIUM_L10N_TREE names (local or HOST:SRC over ssh), and kept in
~/.cache/zelium/check_l10n_fit.json. Without one they stay English and the run says so.

See docs/translations.md.
"""

import argparse
import base64
import datetime
import json
import os
import re
import shlex
import shutil
import subprocess
import sys
import tempfile
import unicodedata
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import apply_i18n  # noqa: E402  (the translations as they go into the tree)

ROOT = apply_i18n.ROOT
SETTINGS = ROOT / 'chromium' / 'chrome' / 'browser' / 'resources' / 'settings'
CR_ELEMENTS = ROOT / 'chromium' / 'ui' / 'webui' / 'resources' / 'cr_elements'
INTER = ROOT / 'chromium' / 'ui' / 'webui' / 'resources' / 'inter' / 'inter-variable.woff2'
WEBUI_PATCH = ROOT / 'patches' / 'zelium' / 'webui-design.patch'
ZELIUM_SETTINGS_STRINGS = (ROOT / 'chromium' / 'chrome' / 'browser' / 'ui' / 'webui' / 'settings' /
                           'zelium_settings_strings.h')

# The built tree to read Chromium's labels from when --tree names none.
DEFAULT_TREE = os.environ.get('ZELIUM_L10N_TREE', '')
CACHE = Path(os.environ.get('XDG_CACHE_HOME') or Path.home() / '.cache') / 'zelium' / \
    'check_l10n_fit.json'

# The languages a pak of Chromium's is named after. fr-CA and zh-HK have no pak on Linux
# (build/config/locales.gni lists them as extended locales): Chromium shows fr and zh-TW there.
PAK_LOCALE = {'en': 'en-US', 'fr-CA': 'fr', 'zh-HK': 'zh-TW'}

# loadTimeData keys of Chromium's strings the surfaces show, as
# chrome/browser/ui/webui/settings/settings_localized_strings_provider.cc maps them, with their
# English for a run without a built tree. zelium's own keys come from zelium_settings_strings.h.
CHROMIUM_KEYS = {
    'generalPageTitle': ('IDS_SETTINGS_GENERAL', 'General'),
    'searchPageTitle': ('IDS_SETTINGS_SEARCH', 'Search engine'),
    'downloadsPageTitle': ('IDS_SETTINGS_DOWNLOADS', 'Downloads'),
    'languagesPageTitle': ('IDS_SETTINGS_LANGUAGES_PAGE_TITLE', 'Languages'),
    'peoplePageTitle': ('IDS_PROFILES_MENU_NAME', 'Profiles'),
    'appearancePageTitle': ('IDS_SETTINGS_APPEARANCE', 'Appearance'),
    'a11yPageTitle': ('IDS_SETTINGS_ACCESSIBILITY', 'Accessibility'),
    'privacyPageTitle': ('IDS_SETTINGS_PRIVACY', 'Privacy and security'),
    'siteSettings': ('IDS_SETTINGS_SITE_SETTINGS', 'Site settings'),
    'performancePageTitle': ('IDS_SETTINGS_PERFORMANCE_PAGE_TITLE', 'Performance'),
    'systemPageTitle': ('IDS_SETTINGS_SYSTEM', 'System'),
    'resetPageTitle': ('IDS_SETTINGS_RESET', 'Reset settings'),
    'extensionsPageTitle': ('IDS_SETTINGS_EXTENSIONS_CHECKBOX_LABEL', 'Extensions'),
    'aboutPageTitle': ('IDS_SETTINGS_ABOUT_PROGRAM', 'About Zelium'),
    'restart': ('IDS_SETTINGS_RESTART', 'Relaunch'),
    'browserZenMode': ('IDS_SETTINGS_BROWSER_ZEN_MODE', 'Compact mode'),
    'lightMode': ('IDS_NTP_CUSTOMIZE_CHROME_COLOR_SCHEME_MODE_LIGHT_LABEL', 'Light'),
    'darkMode': ('IDS_NTP_CUSTOMIZE_CHROME_COLOR_SCHEME_MODE_DARK_LABEL', 'Dark'),
    'systemMode': ('IDS_NTP_CUSTOMIZE_CHROME_COLOR_SCHEME_MODE_SYSTEM_LABEL', 'Device'),
}

# The title of the first page of a sidebar tab without a title of its own (route.ts).
ROUTE_TITLE_KEYS = {
    'SEARCH': 'searchPageTitle',
    'DOWNLOADS': 'downloadsPageTitle',
    'LANGUAGES': 'languagesPageTitle',
    'PEOPLE': 'peoplePageTitle',
    'APPEARANCE': 'appearancePageTitle',
    'ACCESSIBILITY': 'a11yPageTitle',
    'PRIVACY': 'privacyPageTitle',
    'PERFORMANCE': 'performancePageTitle',
    'SYSTEM': 'systemPageTitle',
    'RESET': 'resetPageTitle',
}

# The colour scheme cards over the theme, appearance_page.ts (Helium's, not in this checkout).
THEME_CARD_KEYS = ['lightMode', 'darkMode', 'systemMode']

# Labels of the native sidebar (Views, the system's UI font), measured against estimates of the
# room each has in a sidebar --sidebar-width wide: (slot, message, room = width - inset,
# font weight, font size, what the inset is made of). Advice only: the real room depends on the
# sidebar's width, the window's buttons and the font the desktop sets.
NATIVE_SLOTS = [
    ('omnibox.placeholder', 'IDS_ZELIUM_OMNIBOX_PLACEHOLDER_SHORT', 100, 400, 13,
     'address field with its icons at the end'),
    ('omnibox.placeholder_engine', 'IDS_ZELIUM_OMNIBOX_PLACEHOLDER_WITH_ENGINE', 60, 400, 13,
     'address field, "DuckDuckGo"'),
    ('space.new_tab', 'IDS_ZELIUM_WORKSPACE_NEW_TAB', 56, 400, 13, "a space's New Tab row"),
    ('space.default_name', 'IDS_ZELIUM_WORKSPACE_DEFAULT_NAME', 80, 500, 13,
     "a space's header beside its icon and menu"),
    ('space.create_title', 'IDS_ZELIUM_WORKSPACE_CREATE_TITLE', 22, 600, 15, 'creation form title'),
    ('space.name_placeholder', 'IDS_ZELIUM_WORKSPACE_NAME_PLACEHOLDER', 72, 400, 13,
     'creation form name field beside the icon'),
    ('space.create_button', 'IDS_ZELIUM_WORKSPACE_CREATE_BUTTON', 54, 500, 13,
     'creation form button'),
    ('space.cancel_button', 'IDS_ZELIUM_WORKSPACE_CANCEL', 54, 500, 13, 'creation form button'),
]
PLACEHOLDER_SAMPLES = {'SEARCH_ENGINE': 'DuckDuckGo'}

# Chromium's rules as webui-design.patch leaves them, reduced to what moves text: the sidebar's
# items (cr_nav_menu_item_style_lit.css), its column (settings_ui.css), the drawer
# (cr_drawer.css), a card's row (cr_shared_style_lit.css, settings_shared_lit.css), the select
# (md_select_lit.css) and the button (cr_button.css). MIRROR_CHECKS below holds the lines of the
# patch they were taken from.
MIRRORED_CSS = {
    'page':
    """
body { --cr-section-padding: 12px; }
""",
    'nav':
    """
.cr-nav-menu-item {
  align-items: center; box-sizing: border-box; color: var(--zl-sidebar-muted-foreground);
  display: flex; overflow: hidden; position: relative; text-decoration: none;
  border-radius: var(--zl-radius-md); font-size: 13px; font-weight: 400; gap: 10px;
  line-height: 20px; margin-block: 0 4px; margin-inline: 12px; min-height: 32px;
  outline: none; padding: 6px 10px; user-select: none;
}
.cr-nav-menu-item[selected] {
  background: var(--zl-sidebar-accent); color: var(--zl-sidebar-accent-foreground);
  font-weight: 500;
}
.cr-nav-menu-item cr-icon {
  display: block; flex-shrink: 0; height: 16px; margin: 0; width: 16px;
  background: currentColor; border-radius: 4px; opacity: .35;
}
""",
    'row':
    """
.cr-row { align-items: center; display: flex; min-height: var(--zl-row-height);
  padding: 0 var(--cr-section-padding); }
.cr-padded-text { padding-block: var(--cr-section-vertical-padding); }
.flex { flex: 1; }
.secondary { color: var(--zl-muted-foreground); font-weight: 400; }
cr-button { align-items: center; border: 1px solid transparent; border-radius: var(--zl-radius-md);
  box-sizing: border-box; display: inline-flex; flex-shrink: 0; font-family: var(--zl-font-sans);
  font-size: 13px; font-weight: 500; gap: 6px; height: var(--zl-control-height);
  justify-content: center; line-height: 20px; overflow: hidden; padding: 0 12px;
  white-space: nowrap; }
cr-button.action-button { background: var(--zl-primary); color: var(--zl-primary-foreground); }
.md-select { --md-arrow-width: 16px; --md-select-side-padding: 10px; appearance: none;
  background: var(--zl-control-background); border: 1px solid var(--zl-input);
  border-radius: var(--zl-radius-md); box-sizing: border-box; color: var(--zl-foreground);
  font-family: inherit; font-size: 13px; height: var(--zl-control-height); line-height: 20px;
  max-width: 100%; padding-block: 0;
  padding-inline-end: calc(var(--md-select-side-padding) + var(--md-arrow-width) + 4px);
  padding-inline-start: var(--md-select-side-padding); width: var(--md-select-width, 200px); }
""",
}

# (file, text it must contain) for the values MIRRORED_CSS and the layout below copy.
MIRROR_CHECKS = [
    (WEBUI_PATCH, '+  --settings-menu-width: 248px;'),
    (WEBUI_PATCH, '+  max-width: calc(680px + 96px);\n+  padding: 40px 48px 64px;'),
    (WEBUI_PATCH, '+  --cr-centered-card-max-width: 680px;\n+  --cr-section-padding: 12px;'),
    (WEBUI_PATCH, '+  border-inline-end: 1px solid var(--zl-sidebar-border);\n'
     '+  box-sizing: border-box;\n+  grid-area: menu;'),
    (WEBUI_PATCH, '+  border-radius: var(--zl-radius-md);\n+  font-size: 13px;\n'
     '+  font-weight: 400;\n+  gap: 10px;\n+  line-height: 20px;\n+  margin-block: 0 4px;\n'
     '+  margin-inline: 12px;\n+  min-height: 32px;\n+  outline: none;\n'
     '+  padding: 6px 10px;'),
    (WEBUI_PATCH, '+  height: 16px;\n+  margin: 0;\n   pointer-events: none;'),
    (WEBUI_PATCH, '   color: var(--cr-nav-menu-item-color-selected);\n+  font-weight: 500;'),
    (WEBUI_PATCH, '+  --md-arrow-width: 16px;'),
    (WEBUI_PATCH, '+  font-size: 13px;\n+  height: var(--zl-control-height);\n'
     '+  line-height: 20px;\n+  padding-inline-end: calc(var(--md-select-side-padding) +\n'
     '+      var(--md-arrow-width) + 4px);'),
    (WEBUI_PATCH, '+  font-size: 13px;\n+  gap: 6px;\n+  height: var(--cr-button-height, 28px);\n'
     '+  min-width: auto;\n+  padding: 0 12px;'),
    (CR_ELEMENTS / 'zelium_tokens.css', '--cr-section-vertical-padding: 12px;'),
    (SETTINGS / 'zelium_cards.ts', 'border-inline: 1px solid var(--zl-card-border) !important;'),
]

# Sheets of this checkout that the copies use as they are.
OWN_CSS = {
    'tokens': CR_ELEMENTS / 'zelium_tokens.css',
    'menu': SETTINGS / 'settings_menu' / 'zelium_settings_menu.css',
    'chip': SETTINGS / 'appearance_page' / 'pref_chip.css',
    'cards': SETTINGS / 'appearance_page' / 'miniature_cards.css',
    'layout': SETTINGS / 'appearance_page' / 'zelium_layout_page.css',
    'language': SETTINGS / 'languages_page' / 'zelium_browser_language.css',
}

# The page's column (#main: 680 px of 776 less 48 px each side), the sidebar's (248 px, less its
# 1 px edge), the drawer's.
CARD_WIDTH = 680
MENU_WIDTH = 248
DRAWER_WIDTH = 256

FAILING = ('OVER', 'SEL', 'WRAP')
STATUS_HELP = {
    'OVER': 'cut off: ellipsis, or text past its box',
    'SEL': 'cut off only while selected (bold)',
    'WRAP': 'breaks onto another line where English does not',
    'ADV': 'advice: past the estimated room of a native sidebar label',
    'TIGHT': 'fits with less than --tight px to spare',
    'OK': 'fits',
}


def fail(message):
    print(f'check_l10n_fit: {message}', file=sys.stderr)
    sys.exit(2)


def warn(message):
    print(f'check_l10n_fit: warning: {message}', file=sys.stderr)


# ---------------------------------------------------------------------------------------------
# What the surfaces show, read from the checkout


def zelium_keys():
    """{loadTimeData key: IDS name} of zelium_settings_strings.h"""
    text = ZELIUM_SETTINGS_STRINGS.read_text(encoding='utf-8')
    return dict(re.findall(r'\{"(\w+)",\s*(IDS_\w+)\}', text))


def sidebar_items():
    """The sidebar as settings-menu draws it: [('area' | 'tab', loadTimeData key)], in order,
    from getZeliumAreas() in zelium_tabs.ts and the menu's template (Extensions and About)"""
    text = (SETTINGS / 'zelium_tabs.ts').read_text(encoding='utf-8')
    start = text.find('export function getZeliumAreas')
    end = text.find('const result', start)
    if start < 0 or end < 0:
        fail('zelium_tabs.ts: getZeliumAreas() is not where this script looks for it')
    body = text[start:end]
    events = []
    for match in re.finditer(r"title: loadTimeData\.getString\('(\w+)'\),\s*tabs:", body):
        events.append((match.start(), ('area', match.group(1))))
    for match in re.finditer(r'\{([^{}]*?pages:\s*\[([^\]]*)\][^{}]*?)\}', body):
        fields = match.group(1)
        routes = re.findall(r'r\.(\w+)', match.group(2))
        title = re.search(r"title: loadTimeData\.getString\('(\w+)'\)", fields)
        label = re.search(r"label: loadTimeData\.getString\('(\w+)'\)", fields)
        key = (label or title).group(1) if (label or title) else ROUTE_TITLE_KEYS.get(routes[0])
        if not key:
            fail(f'zelium_tabs.ts: no title known for the tab of r.{routes[0]}; add it to '
                 'ROUTE_TITLE_KEYS')
        events.append((match.start(), ('tab', key)))
    items = [item for _, item in sorted(events)]
    template = (SETTINGS / 'settings_menu' /
                'zelium_settings_menu.html.ts').read_text(encoding='utf-8')
    for key in ('extensionsPageTitle', 'aboutPageTitle'):
        if f'$i18n{{{key}}}' not in template:
            warn(f'zelium_settings_menu.html.ts no longer shows $i18n{{{key}}}')
        items.append(('tab', key))
    if sum(1 for item in items if item[0] == 'tab') < 5:
        fail('zelium_tabs.ts: found too few tabs; the parsing needs a look')
    return items


def chip_rows():
    """[[(chip id, label key)]] of each <div class="chips"> of zelium_layout_page.html.ts"""
    text = (SETTINGS / 'appearance_page' / 'zelium_layout_page.html.ts').read_text(encoding='utf-8')
    rows = []
    for block in text.split('<div class="chips">')[1:]:
        block = block.split('</div>', 1)[0]
        chips = re.findall(r'<settings-pref-chip id="(\w+)"[^>]*?label="\$i18n\{(\w+)\}"', block,
                           re.S)
        if chips:
            rows.append(chips)
    if not rows:
        fail('zelium_layout_page.html.ts: no chips found; the parsing needs a look')
    return rows


def miniature_cards():
    """{group: [name keys]} of the layout page's miniature cards (zelium_layout_page.ts) and the
    colour scheme ones"""
    text = (SETTINGS / 'appearance_page' / 'zelium_layout_page.ts').read_text(encoding='utf-8')
    groups = {}
    for group, accessor in (('layout', 'layoutCards_'),):
        match = re.search(accessor + r': MiniatureCard\[\] = \[(.*?)\n  \];', text, re.S)
        if not match:
            fail(f'zelium_layout_page.ts: {accessor} not found')
        groups[group] = re.findall(r"name: loadTimeData\.getString\('(\w+)'\)", match.group(1))
    groups['theme'] = THEME_CARD_KEYS
    return groups


def check_mirror():
    for path, needle in MIRROR_CHECKS:
        try:
            text = path.read_text(encoding='utf-8')
        except OSError as error:
            warn(f'{path.relative_to(ROOT)}: {error}')
            continue
        if needle not in text:
            first = needle.splitlines()[0].lstrip('+ ')
            warn(f'{path.relative_to(ROOT)} no longer has "{first}" as this script copies it '
                 '(MIRRORED_CSS / MIRROR_CHECKS): the measurements may be off')


# ---------------------------------------------------------------------------------------------
# Strings


def locales():
    """English, every language of i18n/zelium, and the ones that take a close one's"""
    return ['en'] + sorted(list(apply_i18n.zelium_languages()) + list(apply_i18n.ALIASES))


class Strings:
    """The text of a message in a language, as the browser shows it"""

    def __init__(self, chromium):
        self.zelium = apply_i18n.Zelium()
        self.chromium = chromium  # {pak locale: {IDS: text}}
        self.keys = {key: ids for key, (ids, _) in CHROMIUM_KEYS.items()}
        self.keys.update(zelium_keys())
        self.english = {ids: english for ids, english in CHROMIUM_KEYS.values()}
        self.missing = set()

    def _zelium_message(self, name):
        if name in self.zelium.own:
            return self.zelium.own[name][0]
        for (_, patched_name), messages in self.zelium.patched.items():
            if patched_name == name:
                return messages[0]
        return None

    def get(self, locale, name):
        """(text with <ph name="X"/> left in, where it comes from)"""
        message = self._zelium_message(name)
        if message is not None:
            if locale != 'en':
                table = self.zelium.languages.get(apply_i18n.ALIASES.get(locale, locale), {})
                text = table.get(name)
                if (isinstance(text, str) and message.plain in self.zelium.english_variants(name)
                        and not apply_i18n.check_translation(message.plain, text)):
                    return text, 'zelium'
            return message.plain, 'zelium' if locale == 'en' else 'zelium (English)'
        pak = self.chromium.get(PAK_LOCALE.get(locale, locale), {})
        if name in pak:
            return pak[name], 'chromium'
        if name not in self.english:
            fail(f'{name}: no English known; add it to CHROMIUM_KEYS')
        self.missing.add(name)
        return self.english[name], 'chromium (English, no pak)'

    def by_key(self, locale, key):
        if key not in self.keys:
            fail(f'loadTimeData key {key} maps to no message; add it to CHROMIUM_KEYS')
        return self.get(locale, self.keys[key])


def display(text):
    """A message with its sample placeholders filled in; LANGUAGE stays for the page"""

    def fill(match):
        return PLACEHOLDER_SAMPLES.get(match.group(1), match.group(0))

    return re.sub(r'<ph name="(\w+)"\s*/>', fill, text)


# ---------------------------------------------------------------------------------------------
# Chromium's strings, from a built tree's locale paks

PAK_READER = r'''
import json, os, sys
tree, out, wanted, names = sys.argv[1], sys.argv[2], sys.argv[3].split(','), sys.argv[4].split(',')
if out == 'auto':
    found = [d for d in sorted(os.listdir(os.path.join(tree, 'out')))
             if os.path.isfile(os.path.join(tree, 'out', d, 'locales', 'en-US.pak'))]
    if not found:
        sys.exit('no out/*/locales/en-US.pak in ' + tree)
    out = os.path.join('out', 'Dev' if 'Dev' in found else found[0])
sys.path.insert(0, os.path.join(tree, 'tools', 'grit'))
from grit.format import data_pack
directory = os.path.join(tree, out, 'locales')
result = {'out': out, 'mtime': os.path.getmtime(os.path.join(directory, 'en-US.pak')),
          'strings': {}}
for locale in wanted:
    path = os.path.join(directory, locale + '.pak')
    if not os.path.isfile(path):
        continue
    ids = {}
    with open(path + '.info', encoding='utf-8') as info:
        for line in info:
            name, rid = line.rstrip('\n').split(',')[:2]
            ids[name] = int(rid)
    pak = data_pack.ReadDataPack(path)
    encoding = 'utf-16' if pak.encoding == data_pack.UTF16 else 'utf-8'
    texts = {}
    for name in names:
        data = pak.resources.get(ids.get(name))
        if data is not None:
            texts[name] = data.decode(encoding)
    result['strings'][locale] = texts
print(json.dumps(result, ensure_ascii=False))
'''


def fetch_chromium(tree, out_dir, pak_locales, names):
    host, _, path = tree.partition(':') if re.match(r'^[\w.@-]+:/', tree) else ('', '', tree)
    args = [path, out_dir or 'auto', ','.join(pak_locales), ','.join(sorted(names))]
    if host:
        command = [
            'ssh', '-o', 'BatchMode=yes', '-o', 'ConnectTimeout=8', host,
            ' '.join(shlex.quote(arg) for arg in ['python3', '-'] + args)
        ]
    else:
        command = [sys.executable, '-'] + args
    try:
        run = subprocess.run(command, input=PAK_READER, capture_output=True, text=True, timeout=120)
    except (OSError, subprocess.TimeoutExpired) as error:
        return None, str(error)
    if run.returncode != 0:
        return None, (run.stderr.strip().splitlines() or ['failed'])[-1]
    data = json.loads(run.stdout)
    data['source'] = f'{tree.rstrip("/")}/{data["out"]}/locales'
    data['fetched'] = datetime.datetime.now().isoformat(timespec='seconds')
    return data, None


def chromium_strings(args, pak_locales, names):
    """{pak locale: {IDS: text}} and a line on where they come from"""
    if args.no_chromium:
        return {}, 'not read (--no-chromium): Chromium\'s labels stay English'
    cached = None
    if CACHE.is_file() and not args.refresh:
        try:
            cached = json.loads(CACHE.read_text(encoding='utf-8'))
        except ValueError:
            cached = None
    if cached and (not args.tree or cached.get('tree') == args.tree):
        strings = cached.get('strings', {})
        if (all(locale in strings or locale in cached.get('absent', []) for locale in pak_locales)
                and set(names) <= set(cached.get('names', []))):
            return strings, f'{cached["source"]} (cached {cached["fetched"]})'
    tree = args.tree or DEFAULT_TREE
    if not tree:
        return {}, 'not read (no --tree or ZELIUM_L10N_TREE): Chromium\'s labels stay English'
    if args.offline:
        return {}, 'not read (--offline and nothing cached): Chromium\'s labels stay English'
    data, error = fetch_chromium(tree, args.out_dir, pak_locales, names)
    if data is None:
        warn(f'Chromium\'s strings could not be read from {tree}: {error}')
        return {}, f'not read ({tree}: {error}): Chromium\'s labels stay English'
    data['tree'] = args.tree
    data['names'] = sorted(names)
    data['absent'] = [locale for locale in pak_locales if locale not in data['strings']]
    try:
        CACHE.parent.mkdir(parents=True, exist_ok=True)
        CACHE.write_text(json.dumps(data, ensure_ascii=False, indent=1), encoding='utf-8')
    except OSError as error:
        warn(f'could not cache them in {CACHE}: {error}')
    return data['strings'], data['source']


# ---------------------------------------------------------------------------------------------
# The browser and its fonts


def nix_path(attribute):
    if not shutil.which('nix'):
        return None
    try:
        run = subprocess.run(['nix', 'build', '--no-link', '--print-out-paths', attribute],
                             capture_output=True,
                             text=True,
                             timeout=900)
    except (OSError, subprocess.TimeoutExpired):
        return None
    return run.stdout.strip().splitlines()[-1] if run.returncode == 0 and run.stdout else None


def find_chrome(path):
    if path:
        if not (shutil.which(path) or Path(path).is_file()):
            fail(f'--chrome {path}: no such program')
        return shutil.which(path) or path
    for variable in ('CHROME', 'CHROME_BIN', 'CHROME_PATH'):
        if os.environ.get(variable):
            return os.environ[variable]
    for name in ('chromium', 'chromium-browser', 'google-chrome-stable', 'google-chrome', 'chrome',
                 'helium', 'zelium', 'chrome-headless-shell'):
        if shutil.which(name):
            return shutil.which(name)
    store = nix_path('nixpkgs#chromium')
    if store and Path(store, 'bin', 'chromium').is_file():
        return str(Path(store, 'bin', 'chromium'))
    fail('no Chromium found: pass --chrome PATH (chromium, google-chrome or a built zelium), '
         'or install one (nix profile add nixpkgs#chromium)')


def font_config(directory, extra_dirs, nix_fonts):
    """A fontconfig file: the system's, the dirs given, and with nix Noto and Noto CJK, so that
    Chinese, Japanese and Korean fall back to the font most desktops have"""
    dirs = list(extra_dirs)
    if nix_fonts:
        for attribute in ('nixpkgs#noto-fonts-cjk-sans', 'nixpkgs#noto-fonts'):
            store = nix_path(attribute)
            if store:
                dirs.append(str(Path(store, 'share', 'fonts')))
    system = os.environ.get('FONTCONFIG_FILE') or '/etc/fonts/fonts.conf'
    lines = [
        '<?xml version="1.0"?>', '<!DOCTYPE fontconfig SYSTEM "urn:fontconfig:fonts.dtd">',
        '<fontconfig>'
    ]
    if Path(system).is_file():
        lines.append(f'  <include ignore_missing="yes">{system}</include>')
    lines += [f'  <dir>{d}</dir>' for d in dirs]
    lines += [f'  <cachedir>{directory}/fontconfig</cachedir>', '</fontconfig>']
    path = Path(directory, 'fonts.conf')
    path.write_text('\n'.join(lines) + '\n', encoding='utf-8')
    return path, dirs


# ---------------------------------------------------------------------------------------------
# The page that lays the surfaces out and measures them

PAGE_SCRIPT = r'''
const D = JSON.parse(document.getElementById('data').textContent);
const sheets = {};
for (const [name, css] of Object.entries(D.css)) {
  const sheet = new CSSStyleSheet();
  sheet.replaceSync(css);
  sheets[name] = sheet;
}
const results = [];

function el(tag, attrs = {}, children = []) {
  const node = document.createElement(tag);
  for (const [key, value] of Object.entries(attrs)) {
    if (value === true) node.setAttribute(key, '');
    else if (value !== false && value != null) node.setAttribute(key, value);
  }
  for (const child of [].concat(children)) {
    node.append(typeof child === 'string' ? document.createTextNode(child) : child);
  }
  return node;
}

function shadowHost(tag, sheetNames, children, attrs = {}) {
  const host = el(tag, attrs);
  const root = host.attachShadow({mode: 'open'});
  root.adoptedStyleSheets = sheetNames.map(name => sheets[name]);
  root.append(...[].concat(children));
  return host;
}

function capitalize(name, locale) {
  return name.replace(/\p{L}/u, letter => {
    try { return letter.toLocaleUpperCase(locale); } catch { return letter.toUpperCase(); }
  });
}

function fill(text, values) {
  return text.replace(/<ph name="(\w+)"\s*\/>/g, (all, name) => values[name] ?? all);
}

function textWidth(node) {
  const range = document.createRange();
  range.selectNodeContents(node);
  return range.getBoundingClientRect().width;
}

/** The width of an element's text on one line, in its own font. */
function naturalWidth(node) {
  const probe = node.cloneNode(true);
  probe.removeAttribute('id');
  probe.style.cssText += ';position:absolute;visibility:hidden;white-space:nowrap;' +
      'width:auto;min-width:0;max-width:none;left:0;top:0;padding:0;border:0;margin:0';
  node.parentNode.append(probe);
  const width = textWidth(probe);
  probe.remove();
  return width;
}

function contentWidth(node) {
  const style = getComputedStyle(node);
  return node.getBoundingClientRect().width - parseFloat(style.paddingLeft) -
      parseFloat(style.paddingRight) - parseFloat(style.borderLeftWidth) -
      parseFloat(style.borderRightWidth);
}

/** The room of a flex item: its width once it takes all the free space it can. */
function flexRoom(node) {
  const old = node.style.flex;
  node.style.flex = '1 1 100000px';
  const room = contentWidth(node);
  node.style.flex = old;
  return room;
}

function lineCount(node) {
  const range = document.createRange();
  range.selectNodeContents(node);
  const tops = new Set();
  for (const rect of range.getClientRects()) {
    if (rect.width > 0) tops.add(Math.round(rect.top));
  }
  return tops.size;
}

function record(loc, surface, slot, text, width, room, extra = {}) {
  results.push(Object.assign({locale: loc.code, surface, slot, text,
                              width: Math.round(width * 100) / 100,
                              room: Math.round(room * 100) / 100}, extra));
}

function buildMenu(loc, selected) {
  const menu = el('div', {id: 'menu'});
  for (const item of loc.sidebar) {
    if (item.kind === 'area') {
      menu.append(el('div', {class: 'area-name', 'data-slot': item.slot}, item.text));
      continue;
    }
    if (item.slot === 'tab:aboutPageTitle') menu.append(el('div', {class: 'menu-spacer'}));
    const children = [el('cr-icon'), el('span', {class: 'menu-label'}, item.text)];
    if (item.slot === 'tab:extensionsPageTitle') {
      children.push(el('cr-icon', {class: 'external'}));
    }
    menu.append(el('a', {class: 'cr-nav-menu-item', 'data-slot': item.slot, selected},
                   children));
  }
  return shadowHost('settings-menu', ['nav', 'menu'],
                    el('div', {role: 'navigation'}, menu), {style: 'width:100%'});
}

function measureMenu(loc, column, variant) {
  const menu = column.querySelector('settings-menu').shadowRoot;
  for (const area of menu.querySelectorAll('.area-name')) {
    record(loc, 'sidebar', area.dataset.slot, area.textContent, naturalWidth(area),
           contentWidth(area), {variant});
  }
  for (const item of menu.querySelectorAll('.cr-nav-menu-item')) {
    const label = item.querySelector('.menu-label');
    record(loc, 'sidebar', item.dataset.slot, label.textContent, textWidth(label),
           flexRoom(label), {variant, clipped: label.scrollWidth > label.clientWidth});
  }
}

function languageRow(loc, restart) {
  const row = el('div', {class: 'cr-row first'}, [
    el('div', {class: 'flex cr-padded-text'}, [
      el('div', {id: 'label'}, loc.language.label),
      el('div', {class: 'secondary', id: 'description'}, loc.language.description),
    ]),
  ]);
  if (restart) {
    row.append(el('cr-button', {id: 'restart', class: 'action-button'}, loc.language.restart));
  }
  const select = el('select', {id: 'select', class: 'md-select'},
                    el('option', {value: ''}, loc.language.system));
  row.append(select);
  return shadowHost('settings-zelium-browser-language', ['row', 'language'], row, {
    style: 'border-inline:1px solid var(--zl-card-border);box-sizing:border-box;' +
        'background:var(--zl-card);margin-bottom:8px',
  });
}

function measureLanguage(loc, host, restart) {
  const root = host.shadowRoot;
  const label = root.getElementById('label');
  const variant = restart ? 'with Relaunch' : 'without Relaunch';
  record(loc, 'language', 'label:zeliumBrowserLanguage', label.textContent, naturalWidth(label),
         contentWidth(label.parentNode), {variant, lines: lineCount(label)});
  const description = root.getElementById('description');
  record(loc, 'language', 'description', description.textContent,
         naturalWidth(description), contentWidth(description.parentNode),
         {variant, lines: lineCount(description)});
  if (restart) {
    const button = root.getElementById('restart');
    record(loc, 'language', 'button:restart', button.textContent,
           textWidth(button), contentWidth(button), {variant});
    const select = root.getElementById('select');
    const probe = el('span', {style: 'position:absolute;visibility:hidden;white-space:nowrap;' +
                                     `font:${getComputedStyle(select).font};` +
                                     `letter-spacing:${getComputedStyle(select).letterSpacing}`},
                     loc.language.system);
    root.append(probe);
    record(loc, 'language', 'select:system', loc.language.system, textWidth(probe),
           contentWidth(select), {variant});
    probe.remove();
  }
}

function cardsHost(cards, columns) {
  const group = el('div', {id: 'group'});
  for (const card of cards) {
    group.append(el('div', {class: 'card', 'data-slot': card.slot}, [
      el('div', {class: 'frame'}, el('div', {style: 'height:72px'})),
      el('div', {class: 'name'}, card.text),
    ]));
  }
  return shadowHost('settings-miniature-cards', ['cards'], group,
                    columns ? {columns: String(columns)} : {});
}

function chip(item) {
  const svg = document.createElementNS('http://www.w3.org/2000/svg', 'svg');
  svg.setAttribute('viewBox', '0 0 24 24');
  return shadowHost('settings-pref-chip', ['chip'],
                    el('button', {id: 'chip', type: 'button', 'aria-pressed': 'false'},
                       [svg, el('span', {id: 'label'}, item.text)]),
                    {'data-slot': item.slot});
}

function layoutPage(loc) {
  const children = [];
  for (const [group, cards] of Object.entries(loc.cards)) {
    children.push(el('div', {class: 'cards', 'data-group': group, style: 'margin:8px 0'},
                     cardsHost(cards, group === 'theme' ? 3 : 0)));
  }
  loc.chips.forEach((row, index) => {
    children.push(el('div', {class: 'chips', 'data-row': String(index)}, row.map(chip)));
  });
  return shadowHost('settings-zelium-layout-page', ['layout'], children);
}

function measureLayout(loc, host) {
  const root = host.shadowRoot;
  for (const holder of root.querySelectorAll('.cards')) {
    const cards = holder.querySelector('settings-miniature-cards').shadowRoot;
    for (const card of cards.querySelectorAll('.card')) {
      const name = card.querySelector('.name');
      record(loc, 'layout', card.dataset.slot, name.textContent, naturalWidth(name),
             contentWidth(name), {lines: lineCount(name)});
    }
  }
  for (const row of root.querySelectorAll('.chips')) {
    const chips = [...row.querySelectorAll('settings-pref-chip')];
    const tops = new Set(chips.map(chip => Math.round(chip.getBoundingClientRect().top)));
    const gap = parseFloat(getComputedStyle(row).columnGap) || 0;
    let total = 0;
    for (const chip of chips) {
      const width = chip.getBoundingClientRect().width;
      total += width;
      const label = chip.shadowRoot.getElementById('label');
      record(loc, 'layout', chip.dataset.slot, label.textContent, width, contentWidth(row),
             {chipText: textWidth(label)});
    }
    total += gap * (chips.length - 1);
    record(loc, 'layout', `chips:row ${Number(row.dataset.row) + 1}`,
           chips.map(chip => chip.shadowRoot.getElementById('label').textContent).join(' · '),
           total, contentWidth(row), {lines: tops.size});
  }
}

function nativeProbe(loc, item) {
  return el('div', {'data-slot': item.slot, style:
      `font-family:'Noto Sans',sans-serif;font-size:${item.size}px;font-weight:${item.weight};` +
      'letter-spacing:normal;white-space:nowrap;width:max-content'}, item.text);
}

async function main() {
  await Promise.all(['400', '500', '600'].map(
      weight => document.fonts.load(`${weight} 13px Inter`)));
  await document.fonts.ready;
  const meta = {inter: document.fonts.check('13px Inter'), userAgent: navigator.userAgent};
  const sections = [];
  for (const loc of D.locales) {
    // As l10n_util::GetDisplayNameForLocale() names it: "English (United States)".
    const language = new Intl.DisplayNames(
        [loc.system], {type: 'language', languageDisplay: 'standard'});
    loc.language.system = fill(loc.language.system, {
      LANGUAGE: capitalize(language.of(loc.system) || loc.system, loc.system),
    });
    const columns = {
      wide: el('div', {class: 'sidebar', style: `width:${D.menuWidth}px`}, buildMenu(loc, false)),
      wideSelected: el('div', {class: 'sidebar', style: `width:${D.menuWidth}px`},
                       buildMenu(loc, true)),
      drawer: el('div', {class: 'sidebar drawer', style: `width:${D.drawerWidth}px`},
                 buildMenu(loc, false)),
      drawerSelected: el('div', {class: 'sidebar drawer', style: `width:${D.drawerWidth}px`},
                         buildMenu(loc, true)),
    };
    const withRestart = languageRow(loc, true);
    const withoutRestart = languageRow(loc, false);
    const layout = layoutPage(loc);
    const native = el('div', {class: 'native', style: `width:${D.sidebarWidth}px`},
                      loc.native.map(item => nativeProbe(loc, item)));
    const main = el('div', {class: 'main', style: `width:${D.cardWidth}px`},
                    [withRestart, withoutRestart, layout]);
    const section = el('section', {lang: loc.lang, 'data-locale': loc.code}, [
      el('h1', {}, loc.code),
      el('div', {class: 'stage'}, [...Object.values(columns), main, native]),
    ]);
    document.body.append(section);
    sections.push({loc, columns, withRestart, withoutRestart, layout, native});
  }
  document.body.getBoundingClientRect();
  for (const {loc, columns, withRestart, withoutRestart, layout, native} of sections) {
    measureMenu(loc, columns.wide, 'wide');
    measureMenu(loc, columns.wideSelected, 'wide selected');
    measureMenu(loc, columns.drawer, 'drawer');
    measureMenu(loc, columns.drawerSelected, 'drawer selected');
    measureLanguage(loc, withRestart, true);
    measureLanguage(loc, withoutRestart, false);
    measureLayout(loc, layout);
    loc.native.forEach((item, index) => {
      const probe = native.children[index];
      record(loc, 'native', item.slot, item.text, textWidth(probe), item.room,
             {estimate: item.what});
    });
  }
  return {meta, results};
}

main().then(
    value => value,
    error => ({error: String(error && error.stack || error)})).then(value => {
  const out = document.createElement('script');
  out.type = 'application/json';
  out.id = 'l10n-fit-result';
  out.textContent = JSON.stringify(value).replace(/</g, '\\u003c');
  document.body.append(out);
});
'''

PAGE_STYLE = '''
body { background: var(--zl-background); color: var(--zl-foreground); margin: 16px; }
section { border-top: 1px solid var(--zl-border); padding: 8px 0 24px; }
section h1 { font-size: 16px; margin: 0 0 8px; }
.stage { align-items: flex-start; display: flex; gap: 24px; flex-wrap: wrap; }
.sidebar { background: var(--zl-sidebar); border-inline-end: 1px solid var(--zl-sidebar-border);
  box-sizing: border-box; padding-top: 8px; }
.sidebar.drawer { background: var(--zl-card); border: 0; }
.native { background: var(--zl-sidebar); display: flex; flex-direction: column; gap: 6px;
  padding: 8px; box-sizing: border-box; }
'''


def page_html(data):
    payload = json.dumps(data, ensure_ascii=False).replace('<', '\\u003c')
    return ('<!doctype html>\n<html zelium-ui lang="en"><head><meta charset="utf-8">\n'
            f'<style>{data["css"]["tokens"]}</style><style>{MIRRORED_CSS["page"]}{PAGE_STYLE}'
            '</style></head>\n<body>\n'
            f'<script type="application/json" id="data">{payload}</script>\n'
            f'<script>{PAGE_SCRIPT}</script>\n</body></html>\n')


def own_css():
    css = {}
    for name, path in OWN_CSS.items():
        try:
            css[name] = path.read_text(encoding='utf-8')
        except OSError as error:
            fail(f'{path}: {error}')
    font = 'data:font/woff2;base64,' + base64.b64encode(INTER.read_bytes()).decode('ascii')
    tokens, count = re.subn(r'url\(//resources/inter/inter-variable\.woff2\)', f'url({font})',
                            css['tokens'])
    if count != 1:
        fail('zelium_tokens.css: the @font-face of Inter is not where this script looks for it')
    css['tokens'] = tokens
    css.update({name: text for name, text in MIRRORED_CSS.items() if name != 'page'})
    return css


def run_page(chrome, html_path, font_conf, workdir, scale):
    env = dict(os.environ, FONTCONFIG_FILE=str(font_conf))
    command = [
        chrome, '--headless', '--no-sandbox', '--disable-gpu', '--no-first-run',
        '--no-default-browser-check', '--hide-scrollbars', '--mute-audio',
        f'--force-device-scale-factor={scale}', '--window-size=1800,1200',
        f'--user-data-dir={workdir}/profile', '--virtual-time-budget=30000', '--dump-dom',
        html_path.as_uri()
    ]
    try:
        run = subprocess.run(command, capture_output=True, text=True, env=env, timeout=300)
    except (OSError, subprocess.TimeoutExpired) as error:
        fail(f'{chrome}: {error}')
    match = re.search(r'<script type="application/json" id="l10n-fit-result">(.*?)</script>',
                      run.stdout, re.S)
    if not match:
        tail = '\n'.join(run.stderr.strip().splitlines()[-5:])
        fail(f'{chrome} gave no measurements (exit {run.returncode}):\n{tail}')
    value = json.loads(match.group(1))
    if 'error' in value:
        fail(f'the page failed: {value["error"]}')
    return value


# ---------------------------------------------------------------------------------------------
# Verdicts


def lines_text(count):
    return f'{count} line' + ('' if count == 1 else 's')


def worst_of_scales(runs):
    """One measurement per label from runs at several scales: the widest, cut off or wrapped
    if it is at any. At 1x Chromium on Linux rounds each glyph's advance to whole pixels, at 2x it
    places them by fractions, so a label can be a few pixels wider at either."""
    merged = {}
    for scale, results in runs:
        for result in results:
            key = (result['locale'], result['surface'], result['slot'], result.get('variant'))
            result = dict(result, scale=scale)
            if key not in merged:
                merged[key] = result
                continue
            old = merged[key]
            worst = dict(result if result['width'] > old['width'] else old)
            if 'clipped' in old:
                worst['clipped'] = old['clipped'] or result['clipped']
            if 'lines' in old:
                worst['lines'] = max(old['lines'], result['lines'])
            merged[key] = worst
    return list(merged.values())


def judge(results, tight):
    """One row per locale and slot, with a status, from the page's measurements"""
    by_key = {}
    for result in results:
        by_key.setdefault((result['locale'], result['surface'], result['slot']), []).append(result)
    english = {}
    for (locale, surface, slot), found in by_key.items():
        if locale == 'en':
            english[(surface, slot)] = found
    rows = []
    for (locale, surface, slot), found in by_key.items():
        variants = {result.get('variant'): result for result in found}
        base = found[0]
        row = {key: base[key] for key in ('locale', 'surface', 'slot', 'text', 'width', 'room')}
        row['spare'] = round(base['room'] - base['width'], 2)
        note = ''
        if surface == 'sidebar' and slot.startswith('tab:'):
            wide, selected = variants['wide'], variants['wide selected']
            drawer, drawer_selected = variants['drawer'], variants['drawer selected']
            row.update(width=wide['width'],
                       room=wide['room'],
                       spare=round(wide['room'] - wide['width'], 2),
                       selected_width=selected['width'],
                       drawer_room=drawer['room'])
            if wide['clipped']:
                status = 'OVER'
                note = 'also in the drawer' if drawer['clipped'] else 'fits the 256 px drawer'
            elif selected['clipped']:
                status = 'SEL'
                note = f'{selected["width"]:.1f} px bold'
                if drawer_selected['clipped']:
                    note += ', also in the drawer'
            else:
                status = 'OK'
                if selected['width'] > wide['width']:
                    note = f'{selected["width"]:.1f} px bold'
        elif surface == 'sidebar':  # an area's name over its items
            row.update(width=variants['wide']['width'], room=variants['wide']['room'])
            row['spare'] = round(row['room'] - row['width'], 2)
            status = 'OVER' if row['spare'] < 0 else 'OK'
        elif surface == 'language':
            worst = variants.get('with Relaunch', base)
            row.update(width=worst['width'],
                       room=worst['room'],
                       spare=round(worst['room'] - worst['width'], 2))
            if slot.startswith('label:'):
                plain = variants.get('without Relaunch', worst)
                if worst['lines'] > 1 and plain['lines'] > 1:
                    status, note = 'WRAP', f'{lines_text(plain["lines"])} even without Relaunch'
                elif worst['lines'] > 1:
                    status, note = 'WRAP', f'{lines_text(worst["lines"])} while Relaunch shows'
                else:
                    status = 'OK'
            elif slot.startswith('select:'):
                status = 'OVER' if row['spare'] < 0 else 'OK'
                note = 'the closed menu cuts it' if status == 'OVER' else ''
            elif slot == 'description':
                lines = worst['lines']
                base_lines = english.get((surface, slot), [worst])[0]['lines']
                status = 'OK'
                note = f'{lines_text(lines)} (English {base_lines})'
                row['lines'] = lines
            else:
                status, note = 'OK', 'button grows with its text'
        elif surface == 'layout' and slot.startswith('chips:'):
            row['lines'] = base['lines']
            base_lines = english.get((surface, slot), [base])[0]['lines']
            status = 'WRAP' if base['lines'] > base_lines else 'OK'
            note = f'{lines_text(base["lines"])} (English {base_lines})'
        elif surface == 'layout' and slot.startswith('chip:'):
            status = 'OVER' if row['spare'] < 0 else 'OK'
        elif surface == 'layout':  # a card's name
            row['lines'] = base['lines']
            status = 'WRAP' if base['lines'] > 1 else 'OK'
            if status == 'WRAP':
                note = f'{base["lines"]} lines'
        else:  # native: past the estimate and longer than English, which the design fits
            english_width = english.get((surface, slot), [base])[0]['width']
            status = 'ADV' if row['spare'] < 0 and base['width'] > english_width + 0.5 else 'OK'
            note = f'English {english_width:.0f} px; ≈ {base.get("estimate", "")}'
        # The room left to the label at its widest: bold, for a sidebar item.
        spare = row['room'] - max(row['width'], row.get('selected_width', 0))
        if (status == 'OK' and surface != 'native' and 0 <= spare < tight and not slot.startswith(
            ('chip:', 'description', 'button:'))):
            status = 'TIGHT'
        row['status'] = status
        row['note'] = note
        rows.append(row)
    return rows


SURFACES = [
    ('sidebar', 'Settings sidebar', '{menu} px column, a name has the item less its icon; '
     f'{DRAWER_WIDTH} px in the drawer'),
    ('language', 'Browser language row', f'a {CARD_WIDTH} px card on the Languages page, the '
     'label beside Relaunch and the 280 px menu'),
    ('layout', 'Appearance cards and chips', f'{CARD_WIDTH} px column, 2 or 3 cards a row, chips '
     'in rows that wrap'),
    ('native', 'Native sidebar (advice)', 'estimated room in a {sidebar} px sidebar, the '
     'system font (Noto Sans); only labels longer than English'),
]
SHOWN = FAILING + ('ADV', 'TIGHT')


def columns(text):
    """How many terminal columns text takes: CJK takes two"""
    return sum(2 if unicodedata.east_asian_width(char) in 'WF' else 1 for char in text)


def cell(text, width):
    """text cut to width columns, with an ellipsis, and padded to it"""
    if columns(text) > width:
        while columns(text) > width - 1:
            text = text[:-1]
        text += '…'
    return text + ' ' * (width - columns(text))


def print_table(rows, wanted, show_all, sources, meta, widths):
    order = {code: index for index, code in enumerate(locales())}
    shown = [
        row for row in rows if row['locale'] in wanted and (show_all or row['status'] in SHOWN)
    ]
    for surface, title, detail in SURFACES:
        group = sorted((row for row in shown if row['surface'] == surface),
                       key=lambda row: (order.get(row['locale'], 99), row['slot']))
        print(f'\n{title}: {detail.format(**widths)}')
        if not group:
            print('  nothing to report')
            continue
        print(f'  {"locale":<7}{"status":<7}{"slot":<32}{"text":<36}{"width":>7}{"room":>7}'
              f'{"over":>7}  note')
        last = None
        for row in group:
            locale = row['locale'] if row['locale'] != last else ''
            last = row['locale']
            over = max(row['width'], row.get('selected_width', 0)) - row['room']
            over_text = '' if row['slot'] == 'description' else (
                f'+{over:.1f}' if over > 0 else f'{over:.1f}')
            print(f'  {locale:<7}{row["status"]:<7}{cell(row["slot"], 31)} '
                  f'{cell(row["text"], 35)} {row["width"]:>7.1f}{row["room"]:>7.1f}'
                  f'{over_text:>7}  {row["note"]}')
    counts = {}
    for row in rows:
        if row['locale'] in wanted:
            counts[row['status']] = counts.get(row['status'], 0) + 1
    found = [
        f'{counts[status]} {status} ({STATUS_HELP[status]})'
        for status in ('OVER', 'SEL', 'WRAP', 'ADV', 'TIGHT') if counts.get(status)
    ]
    print('\nSummary: ' + (', '.join(found) if found else 'everything fits'))
    print(f'  {"locale":<8}' + ''.join(f'{surface:>10}' for surface, _, _ in SURFACES) +
          '   (OVER, SEL, WRAP or ADV)')
    for code in sorted(wanted, key=lambda code: order.get(code, 99)):
        cells = []
        for surface, _, _ in SURFACES:
            bad = sum(1 for row in rows if row['locale'] == code and row['surface'] == surface
                      and row['status'] in FAILING + ('ADV', ))
            cells.append(f'{bad or "·":>10}')
        print(f'  {code:<8}' + ''.join(cells))
    print(f'\n{sum(1 for row in rows if row["locale"] in wanted)} labels in {len(wanted)} '
          f'languages, laid out by {meta["browser"]} at '
          f'{", ".join(f"{scale:g}x" for scale in meta["scales"])} (each at its widest), '
          'Inter from the checkout'
          f'{"" if meta["inter"] else " (NOT LOADED)"}.')
    for line in sources:
        print(line)


def main():
    parser = argparse.ArgumentParser(
        description='Measures the translated labels of zelium\'s Settings sidebar, Browser '
        'language row and Appearance cards and chips (and, as advice, the native sidebar\'s) in '
        'a headless Chromium and lists those that overflow or wrap.',
        epilog='Statuses: ' + '; '.join(f'{key} {value}' for key, value in STATUS_HELP.items()) +
        '. Exit status: 0, or with --strict 1 when anything is OVER, SEL or WRAP; 2 when the run '
        'could not measure. See docs/translations.md.')
    parser.add_argument('--locale',
                        action='append',
                        default=[],
                        help='languages to report, comma-separated or repeated (default: all; '
                        'English is always measured as the baseline)')
    parser.add_argument('--all', action='store_true', help='list every label, also those that fit')
    parser.add_argument('--json', action='store_true', help='print the measurements as JSON')
    parser.add_argument('--strict',
                        action='store_true',
                        help='exit 1 when a label is OVER, SEL or WRAP')
    parser.add_argument('--tight',
                        type=float,
                        default=4.0,
                        metavar='PX',
                        help='call a label TIGHT with less spare room than this (default 4)')
    parser.add_argument('--chrome',
                        metavar='PATH',
                        help='the browser to lay out in: chromium, google-chrome, a built zelium '
                        '(default: $CHROME, then chromium/google-chrome/helium on PATH, then '
                        'nixpkgs#chromium)')
    parser.add_argument('--tree',
                        metavar='[HOST:]SRC',
                        help='a built Chromium tree for Chromium\'s labels (default: the cache, '
                        'else $ZELIUM_L10N_TREE)')
    parser.add_argument('--out-dir',
                        metavar='DIR',
                        help='its build directory, relative to SRC (default: out/Dev or the first '
                        'with locales)')
    parser.add_argument('--refresh',
                        action='store_true',
                        help='read Chromium\'s labels again instead of from the cache')
    parser.add_argument('--offline',
                        action='store_true',
                        help='no ssh: Chromium\'s labels from the cache or in English')
    parser.add_argument('--no-chromium',
                        action='store_true',
                        help='leave Chromium\'s labels in English')
    parser.add_argument('--font-dir',
                        action='append',
                        default=[],
                        metavar='DIR',
                        help='another directory of fonts for the fallback (CJK)')
    parser.add_argument('--no-nix-fonts',
                        action='store_true',
                        help='don\'t add nixpkgs\' Noto and Noto CJK to the system\'s fonts')
    parser.add_argument('--menu-width',
                        type=float,
                        default=MENU_WIDTH,
                        metavar='PX',
                        help=f'the Settings sidebar\'s column (default {MENU_WIDTH}; less a '
                        'scrollbar\'s width when the window is too short for the menu)')
    parser.add_argument('--sidebar-width',
                        type=int,
                        default=220,
                        metavar='PX',
                        help='the native sidebar\'s width for the advice (default 220)')
    parser.add_argument('--scale',
                        default='1,2',
                        metavar='S[,S...]',
                        help='device scale factors to lay out at; each label counts at its widest '
                        '(default 1,2: whole-pixel glyph advances at 1x, fractional ones at 2x)')
    parser.add_argument('--html',
                        metavar='PATH',
                        help='also keep the page, to look at the copies in a browser')
    args = parser.parse_args()

    all_locales = locales()
    wanted = set(all_locales)
    if args.locale:
        wanted = {
            code.strip()
            for value in args.locale
            for code in value.split(',') if code.strip()
        }
        unknown = wanted - set(all_locales)
        if unknown:
            fail(f'--locale {",".join(sorted(unknown))}: not one of {", ".join(all_locales)}')

    try:
        scales = [float(value) for value in args.scale.split(',') if value.strip()]
    except ValueError:
        fail(f'--scale {args.scale}: not a list of numbers')
    if not scales or any(scale <= 0 for scale in scales):
        fail(f'--scale {args.scale}: give one or more factors above 0')

    check_mirror()
    items = sidebar_items()
    rows_of_chips = chip_rows()
    cards = miniature_cards()

    keys = zelium_keys()
    names = {ids for ids, _ in CHROMIUM_KEYS.values()}
    pak_locales = sorted({PAK_LOCALE.get(code, code) for code in all_locales})
    chromium, chromium_source = chromium_strings(args, pak_locales, names)
    strings = Strings(chromium)
    sources = {}

    def text(locale, key):
        value, source = strings.by_key(locale, key)
        sources[source] = sources.get(source, 0) + 1
        return display(value)

    def text_ids(locale, name):
        value, source = strings.get(locale, name)
        sources[source] = sources.get(source, 0) + 1
        return display(value)

    for key in [key for _, key in items] + [key for row in rows_of_chips for _, key in row]:
        if key not in keys and key not in CHROMIUM_KEYS:
            fail(f'loadTimeData key {key} maps to no message; add it to CHROMIUM_KEYS')

    data_locales = []
    for code in all_locales:
        sidebar = [{
            'kind': kind,
            'slot': f'{kind}:{key}',
            'text': text(code, key)
        } for kind, key in items]
        language = {
            'label': text(code, 'zeliumBrowserLanguage'),
            'description': text(code, 'zeliumBrowserLanguageDescription'),
            'restart': text(code, 'restart'),
            'system': text(code, 'zeliumBrowserLanguageSystem'),
        }
        groups = {}
        for group, group_keys in cards.items():
            groups[group] = [{'slot': f'card:{key}', 'text': text(code, key)} for key in group_keys]
        chips = [[{
            'slot': f'chip:{key}',
            'text': text(code, key)
        } for _, key in row] for row in rows_of_chips]
        native = []
        for slot, name, inset, weight, size, what in NATIVE_SLOTS:
            native.append({
                'slot': slot,
                'text': text_ids(code, name),
                'room': args.sidebar_width - inset,
                'weight': weight,
                'size': size,
                'what': what
            })
        data_locales.append({
            'code': code,
            'lang': code,
            'system': PAK_LOCALE.get(code, code),
            'sidebar': sidebar,
            'language': language,
            'cards': groups,
            'chips': chips,
            'native': native
        })

    data = {
        'css': own_css(),
        'locales': data_locales,
        'menuWidth': args.menu_width,
        'drawerWidth': DRAWER_WIDTH,
        'cardWidth': CARD_WIDTH,
        'sidebarWidth': args.sidebar_width,
    }

    chrome = find_chrome(args.chrome)
    with tempfile.TemporaryDirectory(prefix='zelium-l10n-fit-') as workdir:
        font_conf, font_dirs = font_config(workdir, args.font_dir, not args.no_nix_fonts)
        html_path = Path(workdir, 'page.html')
        html_path.write_text(page_html(data), encoding='utf-8')
        if args.html:
            shutil.copyfile(html_path, args.html)
        runs = [(scale, run_page(chrome, html_path, font_conf, workdir, scale)) for scale in scales]
    meta = runs[0][1]['meta']
    meta['inter'] = all(run['meta']['inter'] for _, run in runs)
    meta['scales'] = scales
    results = worst_of_scales((scale, run['results']) for scale, run in runs)
    browser = re.search(r'(HeadlessChrome|Chrome)/([\d.]+)', meta.get('userAgent', ''))
    meta['browser'] = f'{Path(chrome).name} {browser.group(2) if browser else "?"}'
    if not meta['inter']:
        warn('Inter did not load: the widths are of a fallback font')
    rows = judge(results, args.tight)

    source_lines = [f'Chromium\'s labels: {chromium_source}.']
    if chromium and strings.missing:
        source_lines.append('  not in the paks, so measured in English: ' +
                            ', '.join(sorted(strings.missing)))
    if wanted & {code for code, pak in PAK_LOCALE.items() if pak != 'en-US'}:
        source_lines.append('fr-CA and zh-HK have no pak on Linux: Chromium shows fr\'s and '
                            'zh-TW\'s labels there, and zelium\'s strings take fr\'s and zh-TW\'s '
                            '(apply_i18n.ALIASES).')
    # A nix store path's name without its hash: noto-fonts-cjk-sans-2.004.
    added = [re.sub(r'^[0-9a-z]{32}-', '', Path(d).parent.parent.name) for d in font_dirs]
    source_lines.append('Fonts: the system\'s' + (f' and {", ".join(added)}' if added else '') +
                        '; Chinese, Japanese and Korean fall back past Inter to them.')

    if args.json:
        print(
            json.dumps(
                {
                    'meta':
                    dict(meta,
                         chromium=chromium_source,
                         fonts=font_dirs,
                         sources=sources,
                         menu_width=args.menu_width,
                         drawer_width=DRAWER_WIDTH,
                         card_width=CARD_WIDTH,
                         sidebar_width=args.sidebar_width),
                    'rows': [row for row in rows if row['locale'] in wanted],
                    'measurements':
                    [r for _, run in runs for r in run['results'] if r['locale'] in wanted],
                },
                ensure_ascii=False,
                indent=1))
    else:
        print_table(rows, wanted, args.all, source_lines, meta, {
            'menu': f'{args.menu_width:g}',
            'sidebar': args.sidebar_width
        })
    failing = [row for row in rows if row['locale'] in wanted and row['status'] in FAILING]
    return 1 if args.strict and failing else 0


if __name__ == '__main__':
    sys.exit(main())
