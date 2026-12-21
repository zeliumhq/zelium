"""scripts/apply_i18n.py's --helium: which Helium checkout a tree's translations come from."""

import importlib.util
import json
import sys
import unittest
from pathlib import Path

import support

SCRIPT = support.ROOT / 'scripts' / 'apply_i18n.py'
# What Tree() imports from Helium's utils and the tree's grit.
IMPORTED = ('i18n_apply', 'name_substitution_utils', 'grit', 'grit.extern', 'grit.extern.tclib')


def load():
    spec = importlib.util.spec_from_file_location('apply_i18n', SCRIPT)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


class ApplyI18nHeliumTest(unittest.TestCase):
    def setUp(self):
        self.module = load()
        self.dir = support.temporary_dir()
        root = self.dir.__enter__()
        self.addCleanup(self.dir.__exit__, None, None, None)
        saved_path = list(sys.path)
        saved_modules = {name: sys.modules.pop(name) for name in IMPORTED if name in sys.modules}

        def restore():
            sys.path[:] = saved_path
            for name in IMPORTED:
                sys.modules.pop(name, None)
            sys.modules.update(saved_modules)

        self.addCleanup(restore)

        # A Helium checkout of its own, with one message that the tree lacks.
        self.helium = (root / 'helium-chromium').resolve()
        (self.helium / 'i18n').mkdir(parents=True)
        source = [{
            'name': 'IDS_HELIUM_ONLY',
            'source': 'chrome/app/helium_strings.grdp',
            'message': 'Only in this Helium',
        }]
        (self.helium / 'i18n' / 'source.gen.json').write_text(json.dumps(source), encoding='utf-8')
        (self.helium / 'i18n' / 'languages.json').write_text('[]', encoding='utf-8')
        (self.helium / 'utils').mkdir()
        (self.helium / 'utils' / 'i18n_apply.py').write_text(
            'def build_xtb_index(sources, tree):\n    return {}\n', encoding='utf-8')
        (self.helium / 'utils' / 'name_substitution_utils.py').write_text(
            'def replace_text(text):\n    return text, 0\n', encoding='utf-8')

        # A tree with grit's fingerprints and no messages.
        self.tree = (root / 'src').resolve()
        extern = self.tree / 'tools' / 'grit' / 'grit' / 'extern'
        extern.mkdir(parents=True)
        (extern.parent / '__init__.py').write_text('', encoding='utf-8')
        (extern / '__init__.py').write_text('', encoding='utf-8')
        (extern / 'tclib.py').write_text('', encoding='utf-8')

    def test_default_is_helium_linux(self):
        args = self.module.parse_args(['--check'])
        self.assertEqual(args.helium, support.ROOT / 'helium-linux' / 'helium-chromium')

    def test_given_checkout(self):
        args = self.module.parse_args(['--tree', str(self.tree), '--helium', str(self.helium)])
        self.assertEqual(args.helium, self.helium)

    def test_not_a_checkout(self):
        with support.captured() as (_, err), self.assertRaises(SystemExit) as raised:
            self.module.parse_args(['--tree', str(self.tree), '--helium', str(self.tree)])
        self.assertEqual(raised.exception.code, 2)
        self.assertIn('no Helium checkout', err.getvalue())

    def test_translations_and_tools_of_the_given_checkout(self):
        tree = self.module.Tree(self.tree, self.helium)
        self.assertEqual(Path(tree.i18n_apply.__file__).parent, self.helium / 'utils')
        report = self.module.Report()
        zelium = type('Zelium', (), {'patched': []})()
        self.assertEqual(self.module.helium_translations(tree, zelium, report), {})
        self.assertEqual(report.counts['']['helium source'], 1)
        self.assertEqual(report.warnings,
                         ['Helium: IDS_HELIUM_ONLY is not in chrome/app/helium_strings.grdp'])


if __name__ == '__main__':
    unittest.main()
