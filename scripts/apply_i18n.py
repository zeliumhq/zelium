#!/usr/bin/env python3
"""Writes Helium's translations and zelium's own into the .xtb files of a Chromium tree.

    apply_i18n.py --tree SRC [--quiet]  write them (on every sync of the tree)
    apply_i18n.py --tree SRC --check    check and count everything, writing nothing
    apply_i18n.py --check               check zelium's own translations, without a tree
    apply_i18n.py --write-source NAME   take the current English of NAME into source.json

    --helium PATH                       with --tree: Helium's helium-chromium checkout (default:
                                        helium-linux/helium-chromium), e.g. helium-macos' or
                                        helium-windows' copy of the same commit

Three sets of messages get translated:

- Helium's (the i18n directory of helium-chromium). Helium writes its translations in with
  utils/i18n_apply.py after its name substitution has turned "Chromium" into "Helium" in the
  tree, and finds a message by the fingerprint of the substituted text. zelium's tree keeps
  "Chromium" (grit puts the name in, docs/product-name.md), so each message is looked up by name,
  its text in the tree substituted the way Helium's tools do and compared with Helium's source,
  and the translation filed under the fingerprint of the text as the tree has it.
- zelium's own, the messages of chromium/chrome/app/zelium_strings.grdp, from i18n/zelium/<lang>.json.
  Their .xtb files are written whole, chrome/app/resources/zelium_strings_<lang>.xtb.
- Messages of Chromium's and Helium's that zelium's patches change in place. Their English no
  longer has the fingerprint the old translations are filed under, so they are translated in
  i18n/zelium/<lang>.json too and go into the .xtb files of the .grd they belong to.

In Chromium's and Helium's .xtb files only a block at the end, between two comments, is zelium's;
the translations above it are never changed, so taking the block out gives the file back as it
was. A file is written only when its content changes, and keeps its timestamp otherwise, so an
incremental build repacks nothing when nothing changed.

See docs/translations.md.
"""

import argparse
import collections
import hashlib
import json
import os
import re
import sys
import xml.etree.ElementTree as ET
from pathlib import Path
from xml.sax.saxutils import escape, unescape

ROOT = Path(__file__).resolve().parent.parent
HELIUM = ROOT / 'helium-linux' / 'helium-chromium'
I18N = ROOT / 'i18n' / 'zelium'
SOURCE = I18N / 'source.json'
PATCHES = ROOT / 'patches'
ZELIUM_GRD = ROOT / 'chromium' / 'chrome' / 'app' / 'zelium_strings.grd'
ZELIUM_GRDP = ZELIUM_GRD.with_suffix('.grdp')
STATE = '.zelium-i18n'  # in the tree: the .xtb files that have a block of zelium's

# Locales that take the translations of a close one rather than stay in English. Portuguese
# (Portugal) is not one of them: its words for a tab, a screen or a download differ from
# Brazil's, and a menu that mixes them reads worse than one in English.
ALIASES = {'es-419': 'es', 'fr-CA': 'fr', 'zh-HK': 'zh-TW'}

BLOCK_BEGIN = '<!-- zelium: translations of Helium and zelium, from scripts/apply_i18n.py -->\n'
BLOCK_END = '<!-- zelium: end of its translations -->\n'
BUNDLE_END = '</translationbundle>'

_COMMENT = re.compile(r'<!--.*?-->', re.S)
_MESSAGE = re.compile(
    r'<message\b((?:\s+[\w:.-]+\s*=\s*(?:"[^"]*"|\'[^\']*\'))*)\s*>(.*?)</message\s*>', re.S)
_ATTR = re.compile(r'([\w:.-]+)\s*=\s*(?:"([^"]*)"|\'([^\']*)\')')
_PH_TOKEN = re.compile(r'<ph name="([A-Za-z0-9_]+)"\s*/>')
_PH_GRD = re.compile(r'<ph name="([^"]+)">.*?</ph>', re.S)
_HUNK = re.compile(r'^@@ -\d+(?:,\d+)? \+(\d+)(?:,\d+)? @@')
_XTB_ID = re.compile(r'<translation id="(\d+)"')

# The name as Helium's translations write it, where grit's pattern in branding.patch keeps it:
# Helium's services, servers and partner, its GitHub, a link's text. Elsewhere it is the browser.
_HELIUM_KEPT = re.compile(r'Helium(?: (?:services|servers|partner|Authors)\b|\'s GitHub|</a>)')
_HELIUM = re.compile(r'Helium')
_HELIUM_GLUED = re.compile(r'(?<=\w)Helium|Helium(?=\w)')


def fail(message):
    sys.exit(f'apply_i18n: {message}')


class MessageError(Exception):
    """A message this script can't read"""


# ---------------------------------------------------------------------------------------------
# Messages as grit reads them


class Message:
    """A <message> of a .grd or .grdp file, as written there"""

    def __init__(self, name, meaning, raw, path):
        self.name = name
        self.meaning = meaning
        self.raw = raw  # the XML between <message> and </message>
        self.path = path
        try:
            self.element = ET.fromstring(f'<message>{raw}</message>')
        except ET.ParseError as error:
            raise MessageError(f'{path}: {name} is not well-formed XML: {error}') from error
        for child in self.element:
            if child.tag != 'ph' or not child.get('name'):
                raise MessageError(f'{path}: {name} has a <{child.tag}>, only <ph name> is known')

    def _parts(self, ph):
        parts = [self.element.text or '']
        for child in self.element:
            parts.append(ph(child.get('name').upper()))
            parts.append(child.tail or '')
        return _strip_grit_whitespace(''.join(parts))

    @property
    def id_text(self):
        """The text grit takes the fingerprint of: each placeholder by its name"""
        return self._parts(lambda name: name)

    @property
    def plain(self):
        """The English with each placeholder as <ph name="NAME"/>, whitespace runs as one space"""
        return re.sub(r'\s+', ' ', self._parts(lambda name: f'<ph name="{name}"/>'))

    @property
    def placeholders(self):
        return sorted(child.get('name').upper() for child in self.element)

    @property
    def id(self):
        return fingerprint(self.id_text, self.meaning)


def _strip_grit_whitespace(text):
    # grit strips the message, then a ''' that keeps whitespace at either end, then the message.
    text = text.strip()
    if text.startswith("'''"):
        text = text[3:]
    if text.endswith("'''"):
        text = text[:-3]
    return text.strip()


def fingerprint(text, meaning=''):
    """grit's message ID: grit.extern.tclib.GenerateMessageId()"""

    def signed(value):
        value = int(hashlib.md5(value.encode('utf-8')).hexdigest()[:16], 16)
        return value - (1 << 64) if value & (1 << 63) else value

    value = signed(text)
    if meaning:
        value = signed(meaning) + (value << 1) + (1 if value < 0 else 0)
    return str(value & 0x7FFFFFFFFFFFFFFF)


def read_messages(text, path, strict=True):
    """The messages of grit XML, in order. One this script can't read stops the run, or with
    strict=False is left out: a message of Chromium's that no translation here is for."""
    text = _COMMENT.sub('', text)
    messages = []
    for match in _MESSAGE.finditer(text):
        attrs = {
            key: unescape(dq if dq is not None else sq, {
                '&quot;': '"',
                '&apos;': "'"
            })
            for key, dq, sq in _ATTR.findall(match.group(1))
        }
        if 'name' not in attrs:
            fail(f'{path}: a <message> without a name')
        try:
            messages.append(Message(attrs['name'], attrs.get('meaning', ''), match.group(2), path))
        except MessageError as error:
            if strict:
                fail(error)
    return messages


def by_name(messages):
    grouped = collections.defaultdict(list)
    for message in messages:
        grouped[message.name].append(message)
    return grouped


def patched_messages():
    """{(path, name): [Message]} for the messages of Chromium's and Helium's that zelium's patches
    add or change: those of a hunk's new text with an added line in them"""
    series = [
        line.split('#', 1)[0].strip()
        for line in (PATCHES / 'series').read_text(encoding='utf-8').splitlines()
    ]
    found = collections.defaultdict(list)
    for name in filter(None, series):
        for path, new_lines in _hunks(PATCHES / name):
            if not path.endswith(('.grd', '.grdp')):
                continue
            text = ''.join(line for line, _ in new_lines)
            added = [i for i, (_, is_added) in enumerate(new_lines) if is_added]
            starts = [0]
            for line, _ in new_lines:
                starts.append(starts[-1] + len(line))
            for match in _MESSAGE.finditer(text):
                first = next(i for i in range(len(new_lines)) if starts[i + 1] > match.start())
                last = next(i for i in range(len(new_lines)) if starts[i + 1] >= match.end())
                if any(first <= i <= last for i in added):
                    message = read_messages(match.group(0), f'{name} ({path})')[0]
                    found[(path, message.name)].append(message)
    return found


def _hunks(patch_path):
    """Yields (path, [(line, is_added)]) with the new text of each hunk of a unified diff"""
    path = None
    current = None
    for line in patch_path.read_text(encoding='utf-8').splitlines(keepends=True):
        if line.startswith('+++ '):
            name = line[4:].split('\t', 1)[0].strip()
            path = name[2:] if name.startswith('b/') else None
            continue
        if line.startswith('diff ') or line.startswith('--- '):
            if current:
                yield current
            current = None
            continue
        if _HUNK.match(line):
            if current:
                yield current
            current = (path, [])
            continue
        if current is None or not line or line[0] not in ' +-\\':
            continue
        if line[0] == '+':
            current[1].append((line[1:], True))
        elif line[0] == ' ':
            current[1].append((line[1:], False))
    if current:
        yield current


# ---------------------------------------------------------------------------------------------
# Translations as written in i18n/zelium


def tokens(text):
    """Splits a translation into text and placeholder names: ['text', ('PH',), 'text', ...]"""
    result = []
    last = 0
    for match in _PH_TOKEN.finditer(text):
        result.append(text[last:match.start()])
        result.append((match.group(1), ))
        last = match.end()
    result.append(text[last:])
    return result


def to_xtb(text):
    """A translation in i18n/zelium form as the content of an XTB <translation>"""
    return ''.join(
        f'<ph name="{part[0]}" />' if isinstance(part, tuple) else escape(part)
        for part in tokens(text))


def icu_shape(text):
    """For an ICU message ('{NAME, plural, ...}'), its argument and kind, else None. Raises
    ValueError when braces don't balance."""
    depth = 0
    for char in text:
        depth += {'{': 1, '}': -1}.get(char, 0)
        if depth < 0:
            raise ValueError('a } without its {')
    if depth:
        raise ValueError('a { without its }')
    match = re.match(r'\{\s*([A-Za-z0-9_]+)\s*,\s*(plural|select|selectordinal)\s*,', text)
    return match.groups() if match else None


def check_translation(english, translation):
    """The problems of a translation of english (both in i18n/zelium form)"""
    problems = []
    if not isinstance(translation, str) or not translation.strip():
        return ['is empty']
    if translation != translation.strip():
        problems.append('has whitespace at an end')
    if sorted(part[0] for part in tokens(translation) if isinstance(part, tuple)) != sorted(
            part[0] for part in tokens(english) if isinstance(part, tuple)):
        problems.append('has other placeholders than the English')
    stray = ''.join(part for part in tokens(translation) if isinstance(part, str))
    if '<' in stray or re.search(r'\$\d', stray):
        problems.append('has markup or a $n outside a <ph name="..."/>')
    try:
        ET.fromstring(f'<translation>{to_xtb(translation)}</translation>')
    except ET.ParseError as error:
        problems.append(f'is not well-formed XML ({error})')
    try:
        if icu_shape(translation) != icu_shape(english):
            problems.append('does not keep the ICU form of the English')
        elif icu_shape(english) and 'other' not in translation:
            problems.append('has no "other" case')
    except ValueError as error:
        problems.append(str(error))
    if 'Zelium' in english and 'Zelium' not in translation:
        problems.append('drops the name Zelium')
    return problems


def load_json(path):
    try:
        return json.loads(path.read_text(encoding='utf-8'))
    except (OSError, ValueError) as error:
        fail(f'{path}: {error}')


def zelium_languages():
    """{lang: path} of i18n/zelium/<lang>.json"""
    return {
        path.stem: path
        for path in sorted(I18N.glob('*.json')) if path != SOURCE
    }


def grd_translations(grd_path):
    """{lang: .xtb path relative to the .grd's directory} of a .grd's <translations>"""
    root = ET.parse(grd_path).getroot()
    return {node.get('lang'): node.get('path') for node in root.iter('file')}


class Zelium:
    """zelium's translations: its own messages and the ones its patches change in place"""

    def __init__(self):
        self.report = Report()
        self.source = load_json(SOURCE)
        self.own = by_name(read_messages(ZELIUM_GRDP.read_text(encoding='utf-8'), ZELIUM_GRDP))
        self.patched = patched_messages()
        self.languages = {lang: load_json(path) for lang, path in zelium_languages().items()}
        self.xtb_paths = grd_translations(ZELIUM_GRD)
        self._check_source()
        self._check_languages()

    def english_variants(self, name):
        value = self.source.get(name)
        return [value] if isinstance(value, str) else list(value or [])

    def messages(self):
        """Yields (where, Message): where is None for zelium's own, else the patched file"""
        for messages in self.own.values():
            for message in messages:
                yield None, message
        for (path, _), messages in self.patched.items():
            for message in messages:
                yield path, message

    def _check_source(self):
        known = set(self.own) | {name for _, name in self.patched}
        for name in sorted(set(self.source) - known):
            self.report.error(f'source.json: {name} is no message of zelium_strings.grdp or of '
                              'a patched .grd')
        for _, message in self.messages():
            if message.name not in self.source:
                self.report.warn(f'{message.name}: not in source.json, so not translated')
            elif message.plain not in self.english_variants(message.name):
                self.report.warn(f'{message.name}: its English changed since it was translated, '
                                 f'so it is not: "{message.plain}". Check the translations, then '
                                 f'run --write-source {message.name}')

    def _check_languages(self):
        expected = set(self.languages) | set(ALIASES)
        for lang in sorted(expected - set(self.xtb_paths)):
            self.report.error(f'zelium_strings.grd has no <translations> file for {lang}')
        for lang in sorted(set(self.xtb_paths) - expected):
            self.report.error(f'zelium_strings.grd names a file for {lang}, which has no '
                              f'i18n/zelium/{lang}.json')
        for lang, path in self.xtb_paths.items():
            if path != f'resources/zelium_strings_{lang}.xtb':
                self.report.error(f'zelium_strings.grd: the file for {lang} is not '
                                  f'resources/zelium_strings_{lang}.xtb')
        for alias, lang in ALIASES.items():
            if lang not in self.languages:
                self.report.error(f'{alias} takes the translations of {lang}, which has none')
        for lang, table in self.languages.items():
            if not isinstance(table, dict):
                self.report.error(f'{lang}.json: not an object of message names')
                continue
            for name in sorted(set(table) - set(self.source)):
                self.report.error(f'{lang}.json: {name} is not in source.json')
            missing = sorted(set(self.source) - set(table))
            if missing:
                self.report.warn(f'{lang}.json: {len(missing)} not translated: '
                                 f'{", ".join(missing)}')
            for name in sorted(set(table) & set(self.source)):
                for english in self.english_variants(name):
                    for problem in check_translation(english, table[name]):
                        self.report.error(f'{lang}.json: {name} {problem}')

    def translation(self, lang, message):
        """The translation of a message into lang in XTB form, or None"""
        table = self.languages.get(ALIASES.get(lang, lang), {})
        text = table.get(message.name)
        if not isinstance(text, str) or message.plain not in self.english_variants(message.name):
            return None
        if check_translation(message.plain, text):
            return None
        return to_xtb(text)

    def own_xtbs(self):
        """{relative path in the tree: content} of zelium_strings_<lang>.xtb"""
        files = {}
        for lang, path in sorted(self.xtb_paths.items()):
            entries = {}
            for messages in self.own.values():
                for message in messages:
                    text = self.translation(lang, message)
                    if text is not None:
                        entries.setdefault(message.id, text)
            body = ''.join(f'<translation id="{id}">{text}</translation>\n'
                           for id, text in sorted(entries.items()))
            files[str(Path('chrome/app') / path)] = ('<?xml version="1.0" ?>\n'
                                                     '<!DOCTYPE translationbundle>\n'
                                                     f'<translationbundle lang="{lang}">\n'
                                                     f'{body}{BUNDLE_END}\n')
            self.report.count(lang, 'zelium', len(entries))
        return files

    def count_offline(self):
        """Counts what a run would translate, for --check without a tree"""
        self.own_xtbs()
        for lang in self.xtb_paths:
            for where, message in self.messages():
                if where is not None and self.translation(lang, message) is not None:
                    self.report.count(lang, 'zelium patched')

    def write_source(self, names):
        current = collections.defaultdict(list)
        for _, message in self.messages():
            if message.plain not in current[message.name]:
                current[message.name].append(message.plain)
        for name in names:
            if name not in current:
                fail(f'{name} is no message of zelium_strings.grdp or of a patched .grd')
            variants = current[name]
            self.source[name] = variants[0] if len(variants) == 1 else variants
        SOURCE.write_text(json.dumps(self.source, indent=2, ensure_ascii=False) + '\n',
                          encoding='utf-8')


# ---------------------------------------------------------------------------------------------
# The tree


class Report:
    """Problems and counts. Errors fail the run; warnings only show."""

    def __init__(self):
        self.errors = []
        self.warnings = []
        self.counts = collections.defaultdict(collections.Counter)

    def error(self, text):
        self.errors.append(text)

    def warn(self, text):
        self.warnings.append(text)

    def count(self, lang, kind, number=1):
        self.counts[lang][kind] += number

    def merge(self, other):
        self.errors += other.errors
        self.warnings += other.warnings
        for lang, counter in other.counts.items():
            self.counts[lang].update(counter)


class Tree:
    """A Chromium tree with Helium's and zelium's patches applied, and the Helium checkout
    whose translations and tools go with it"""

    def __init__(self, path, helium=HELIUM):
        self.path = path
        self.helium = helium
        self._messages = {}
        self.langs = {}  # .xtb path: the language of Helium's or zelium's translations in it
        helium_utils = str(helium / 'utils')
        if helium_utils not in sys.path:
            sys.path.insert(0, helium_utils)
        sys.path.insert(0, str(path / 'tools' / 'grit'))
        # pylint: disable=import-outside-toplevel,import-error
        import i18n_apply
        import name_substitution_utils
        from grit.extern import tclib
        self.i18n_apply = i18n_apply
        self.namesub = name_substitution_utils
        self.tclib = tclib

    def messages(self, relative):
        if relative not in self._messages:
            path = self.path / relative
            if not path.is_file():
                self._messages[relative] = {}
            else:
                self._messages[relative] = by_name(
                    read_messages(path.read_text(encoding='utf-8'), relative, strict=False))
        return self._messages[relative]

    def check_id(self, message):
        """The fingerprint, checked against grit's own"""
        grit_id = self.tclib.GenerateMessageId(message.id_text, message.meaning)
        if grit_id != message.id:
            fail(f'{message.name}: the fingerprint is {message.id}, grit says {grit_id}')
        return grit_id

    def xtb_index(self, sources):
        """{source path: {lang: .xtb path}} of the .grd that each .grd/.grdp belongs to"""
        index = self.i18n_apply.build_xtb_index([{'source': source} for source in sources],
                                                self.path)
        return {
            source: {lang: Path(path)
                     for lang, path in langs.items()}
            for source, langs in index.items()
        }


def helium_translations(tree, zelium, report):
    """{xtb path: {id: translation}} of Helium's translations, matched to the tree's messages"""
    helium_i18n = tree.helium / 'i18n'
    source = load_json(helium_i18n / 'source.gen.json')
    languages = load_json(helium_i18n / 'languages.json')
    index = tree.xtb_index(sorted({entry['source'] for entry in source}))
    patched_names = {name for _, name in zelium.patched}

    # Each entry of Helium's source, matched to the messages of the tree it stands for.
    matched = []
    unmatched = collections.Counter()
    for entry in source:
        variants = tree.messages(entry['source']).get(entry['name'], [])
        want = re.sub(r'\s+', ' ', entry['message'].strip())
        hits = []
        for message in variants:
            substituted = tree.namesub.replace_text(message.raw.strip())[0]
            if re.sub(r'\s+', ' ', substituted) == want:
                hits.append(message)
        if hits:
            matched.append((entry, hits))
            report.count('', 'helium matched')
            helium_id = Message(entry['name'], entry.get('meaning', ''), entry['message'],
                                'source.gen.json').id
            if helium_id not in {message.id for message in hits}:
                report.count('', 'helium matched only after the name substitution')
        elif entry['name'] in patched_names:
            unmatched['changed by zelium, translated in i18n/zelium'] += 1
        elif not variants:
            unmatched['no message of that name in the tree'] += 1
            report.warn(f'Helium: {entry["name"]} is not in {entry["source"]}')
        else:
            unmatched['other English in the tree'] += 1
            report.warn(f'Helium: {entry["name"]} in {entry["source"]} has other English than '
                        "Helium's source")
    report.count('', 'helium source', len(source))
    for reason, number in unmatched.items():
        report.count('', f'helium unmatched: {reason}', number)

    desired = collections.defaultdict(dict)
    for lang in languages:
        table = {}
        for item in load_json(helium_i18n / 'translations' / f'{lang}.json'):
            if item:
                table[(item['name'], item['source'])] = item['message']
        xtb_lang = 'no' if lang == 'nb' else lang
        for entry, hits in matched:
            text = table.get((entry['name'], entry['message']))
            if text is None:
                continue
            xtb = index[entry['source']].get(xtb_lang)
            if xtb is None:
                report.error(f'Helium: no .xtb for {lang} in the .grd of {entry["source"]}')
                continue
            text = _PH_GRD.sub(lambda match: f'<ph name="{match.group(1)}" />', text)
            # grit's pattern renames the name only standing alone, so the name with an ending or
            # particle glued on, as Korean, Finnish, Hungarian or Czech write it ("Helium에서",
            # "Heliumin"), is renamed here. Where the English keeps Helium (its services and
            # the like) only those are; else every Helium of the English is the browser.
            renamed = _HELIUM_GLUED.sub('Zelium', text)
            if renamed != text:
                report.count(lang, 'helium glued names renamed')
            text = renamed if _HELIUM_KEPT.search(entry['message']) else _HELIUM.sub('Zelium', text)
            for message in hits:
                problem = _check_xtb_translation(message, text)
                if problem:
                    report.warn(f'Helium: {lang} {entry["name"]} {problem}, left out')
                    report.count(lang, 'helium left out')
                    continue
                desired[xtb].setdefault(tree.check_id(message), text)
                tree.langs[xtb] = lang
    return desired


def _check_xtb_translation(message, text):
    try:
        element = ET.fromstring(f'<translation>{text}</translation>')
    except ET.ParseError as error:
        return f'is not well-formed XML ({error})'
    if sorted(child.get('name', '') for child in element) != message.placeholders:
        return 'has other placeholders than the English'
    return None


def patched_translations(tree, zelium, report):
    """{xtb path: {id: translation}} of the messages zelium's patches change in place"""
    index = tree.xtb_index(sorted({path for path, _ in zelium.patched}))
    desired = collections.defaultdict(dict)
    for (path, name), messages in sorted(zelium.patched.items()):
        in_tree = tree.messages(path).get(name, [])
        for message in messages:
            if not any(other.raw.strip() == message.raw.strip() for other in in_tree):
                report.error(f'{path}: {name} is not in the tree as zelium\'s patch has it')
                continue
            for lang in sorted(set(zelium.languages) | set(ALIASES)):
                text = zelium.translation(lang, message)
                xtb = index[path].get(lang)
                if text is None or xtb is None:
                    continue
                desired[xtb][tree.check_id(message)] = text
                tree.langs[xtb] = lang
                report.count(lang, 'zelium patched')
    return desired


def merge_block(content, entries):
    """content of an .xtb with zelium's block replaced by entries; a translation the file has of
    its own above the block stays and wins. Returns (content, ids already translated)."""
    begin = content.find(BLOCK_BEGIN)
    if begin >= 0:
        end = content.find(BLOCK_END, begin)
        if end < 0:
            raise ValueError('the block of zelium has no end')
        content = content[:begin] + content[end + len(BLOCK_END):]
    own = set(_XTB_ID.findall(content))
    kept = {id: text for id, text in entries.items() if id not in own}
    if not kept:
        return content, own & set(entries)
    end = content.rfind(BUNDLE_END)
    if end < 0:
        raise ValueError(f'no {BUNDLE_END}')
    head = content[:end]
    if not head.endswith('\n'):
        head += '\n'
    block = ''.join(f'<translation id="{id}">{text}</translation>\n'
                    for id, text in sorted(kept.items()))
    return head + BLOCK_BEGIN + block + BLOCK_END + content[end:], own & set(entries)


def write_if_changed(path, content):
    """Writes content to path unless it has it already. Returns whether it wrote."""
    data = content.encode('utf-8')
    try:
        if path.read_bytes() == data:
            return False
    except FileNotFoundError:
        pass
    temporary = path.with_name(f'.{path.name}.zelium-tmp')
    temporary.write_bytes(data)
    os.replace(temporary, path)
    return True


def apply_to_tree(tree_path, zelium, check, helium=HELIUM):
    tree = Tree(tree_path, helium)
    report = zelium.report
    desired = collections.defaultdict(dict)
    for part in (patched_translations(tree, zelium, report),
                 helium_translations(tree, zelium, report)):
        for xtb, entries in part.items():
            for id, text in entries.items():
                desired[xtb].setdefault(id, text)
    for _, message in zelium.messages():
        if message.name in zelium.own:
            tree.check_id(message)

    state_path = tree_path / STATE
    try:
        previous = set(state_path.read_text(encoding='utf-8').split())
    except FileNotFoundError:
        previous = set()
    files = {path.relative_to(tree_path).as_posix() for path in desired} | previous
    written = []
    with_block = []
    chromium_kept = 0
    for relative in sorted(files):
        path = tree_path / relative
        entries = desired.get(path, {})
        try:
            content, already = merge_block(path.read_text(encoding='utf-8'), entries)
        except (OSError, ValueError) as error:
            report.error(f'{relative}: {error}')
            continue
        chromium_kept += len(already)
        lang = tree.langs.get(path)
        if lang:
            report.count(lang, 'in Chromium\'s files', len(entries) - len(already))
            report.count(lang, 'Chromium\'s kept', len(already))
        if BLOCK_BEGIN in content:
            with_block.append(relative)
        if check:
            if path.read_text(encoding='utf-8') != content:
                written.append(relative)
        elif write_if_changed(path, content):
            written.append(relative)
    report.count('', 'translations Chromium has already (kept)', chromium_kept)

    for relative, content in zelium.own_xtbs().items():
        path = tree_path / relative
        if check:
            if not path.is_file() or path.read_text(encoding='utf-8') != content:
                written.append(relative)
        elif write_if_changed(path, content):
            written.append(relative)
    if not check:
        write_if_changed(state_path, ''.join(f'{name}\n' for name in sorted(with_block)))
    return written


def print_report(report, written, check, tree, quiet):
    for text in report.warnings:
        print(f'warning: {text}')
    for text in report.errors:
        print(f'error: {text}')
    if quiet:
        if written:
            print(f'apply_i18n: wrote {len(written)} .xtb files')
        return
    totals = report.counts.pop('', collections.Counter())
    if tree:
        print(f'Helium: {totals["helium matched"]} of {totals["helium source"]} messages of its '
              'source matched in the tree; the fingerprint of its source text, which Helium\'s '
              f'i18n_apply.py looks for, misses {totals["helium matched only after the name substitution"]}'
              ' of them')
        for key in sorted(totals):
            if key.startswith('helium unmatched: '):
                print(f'  not matched, {key[len("helium unmatched: "):]}: {totals[key]}')
        print(f'  translations Chromium has for the same English and keeps: '
              f'{totals["translations Chromium has already (kept)"]}')
    columns = {
        'in Chromium\'s files': 'translations written into the .xtb files of Chromium\'s .grd files',
        'Chromium\'s kept': 'ones left to the translation Chromium has for the same English',
        'helium glued names renamed': 'Helium names with an ending glued on, renamed',
        'helium left out': 'Helium\'s left out as malformed',
        'zelium patched': 'zelium\'s of messages its patches change',
        'zelium': 'zelium\'s own',
    }
    rows = sorted(report.counts.items())
    shown = [column for column in columns if any(counts[column] for _, counts in rows)]
    if rows and shown:
        print('per language: ' + ', '.join(columns[column] for column in shown))
        for lang, counts in rows:
            print(f'  {lang:7} ' + ' '.join(f'{counts[column]:6}' for column in shown))
    verb = 'would write' if check else 'wrote'
    print(f'{verb} {len(written)} files' + (':' if written and len(written) <= 40 else ''))
    if len(written) <= 40:
        for name in written:
            print(f'  {name}')


def is_helium_checkout(path):
    """Whether path has what apply_to_tree() takes from Helium: its translations and tools"""
    return all((path / name).is_file()
               for name in ('i18n/source.gen.json', 'i18n/languages.json', 'utils/i18n_apply.py',
                            'utils/name_substitution_utils.py'))


def parse_args(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split('\n\n', 1)[0])
    parser.add_argument('--tree', type=Path, help='the Chromium tree to write into')
    parser.add_argument('--helium',
                        type=Path,
                        default=HELIUM,
                        metavar='PATH',
                        help="Helium's helium-chromium checkout (default: "
                        'helium-linux/helium-chromium)')
    parser.add_argument('--check', action='store_true', help='check and count, writing nothing')
    parser.add_argument('--quiet',
                        action='store_true',
                        help='print only problems and how many files were written')
    parser.add_argument('--write-source',
                        nargs='+',
                        metavar='NAME',
                        help="take the messages' current English into i18n/zelium/source.json")
    args = parser.parse_args(argv)
    if args.tree and not args.write_source:
        args.helium = args.helium.resolve()
        if not is_helium_checkout(args.helium):
            parser.error(f'{args.helium}: no Helium checkout with its translations '
                         '(give its helium-chromium with --helium)')
    if not args.tree and not args.check and not args.write_source:
        parser.error('give --tree, or --check to check without one')
    return args


def main(argv=None):
    args = parse_args(argv)
    zelium = Zelium()
    if args.write_source:
        zelium.write_source(args.write_source)
        return
    written = []
    if args.tree:
        written = apply_to_tree(args.tree.resolve(), zelium, args.check, args.helium)
    else:
        zelium.count_offline()
    print_report(zelium.report, written, args.check, args.tree, args.quiet)
    if zelium.report.errors:
        sys.exit(1)


if __name__ == '__main__':
    main()
