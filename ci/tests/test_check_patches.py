"""scripts/check_patches.py against a tiny Helium of its own: --helium, and what it finds."""

import importlib.util
import unittest

import support

SCRIPT = support.ROOT / 'scripts' / 'check_patches.py'


def load():
    spec = importlib.util.spec_from_file_location('check_patches', SCRIPT)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


HELIUM_PATCH = """\
--- a/chrome/browser/prefs.cc
+++ b/chrome/browser/prefs.cc
@@ -1,3 +1,4 @@
 void Register() {
   chromium_default();
+  helium_privacy_default();
 }
"""

ZELIUM_PATCH = """\
--- a/chrome/browser/prefs.cc
+++ b/chrome/browser/prefs.cc
@@ -1,4 +1,3 @@
 void Register() {
-  chromium_default();
-  helium_privacy_default();
+  zelium_default();
 }
--- a/chrome/browser/helium_pins.cc
+++ b/chrome/browser/helium_pins.cc
@@ -1,2 +1,1 @@
-int helium_pins = 1;
 int other = 2;
"""


class CheckPatchesTest(unittest.TestCase):
    def setUp(self):
        self.module = load()
        self.dir = support.temporary_dir()
        root = self.dir.__enter__()
        self.addCleanup(self.dir.__exit__, None, None, None)
        self.helium = root / 'helium-chromium'
        (self.helium / 'patches' / 'helium').mkdir(parents=True)
        (self.helium / 'patches' / 'series').write_text('helium/prefs.patch\n', encoding='utf-8')
        helium_patch = self.helium / 'patches' / 'helium' / 'prefs.patch'
        helium_patch.write_text(HELIUM_PATCH, encoding='utf-8')
        own = self.helium / 'chromium' / 'chrome' / 'browser'
        own.mkdir(parents=True)
        (own / 'helium_pins.cc').write_text('int helium_pins = 1;\nint other = 2;\n',
                                            encoding='utf-8')
        patches = root / 'patches'
        patches.mkdir()
        (patches / 'series').write_text('# zelium\nzelium/prefs.patch\n', encoding='utf-8')
        (patches / 'zelium').mkdir()
        (patches / 'zelium' / 'prefs.patch').write_text(ZELIUM_PATCH, encoding='utf-8')
        self.module.PATCHES = patches
        self.module.LIST = patches / 'helium-removals'
        self.module.ROOT = root

    def test_helium_lines_from_a_given_tree(self):
        lines = self.module.helium_lines(self.helium)
        # Helium's added line counts, Chromium's context line does not.
        self.assertEqual(lines['chrome/browser/prefs.cc'], {'helium_privacy_default();'})
        self.assertIn('int helium_pins = 1;', lines['chrome/browser/helium_pins.cc'])

    def test_removals_of_helium_lines_only(self):
        found = self.module.removals(self.helium)
        self.assertEqual(sorted(found), [
            ('zelium/prefs.patch', 'chrome/browser/helium_pins.cc', 'int helium_pins = 1;'),
            ('zelium/prefs.patch', 'chrome/browser/prefs.cc', 'helium_privacy_default();'),
        ])

    def test_parse_args(self):
        default = self.module.HELIUM
        self.module.HELIUM = self.helium
        try:
            self.assertEqual(self.module.parse_args([]), (False, self.helium))
            self.assertEqual(self.module.parse_args(['--write']), (True, self.helium))
        finally:
            self.module.HELIUM = default
        self.assertEqual(self.module.parse_args(['--helium', str(self.helium)]),
                         (False, self.helium))
        self.assertEqual(self.module.parse_args([f'--helium={self.helium}', '--write']),
                         (True, self.helium))
        for bad in (['--bogus'], ['--write', '--write'], ['--helium'], ['--helium='], ['x']):
            with self.assertRaises(SystemExit) as raised:
                self.module.parse_args(bad)
            self.assertEqual(raised.exception.code, self.module.__doc__, bad)
        with self.assertRaises(SystemExit) as raised:
            self.module.parse_args(['--helium', str(self.helium / 'missing')])
        self.assertIn('no Helium checkout', raised.exception.code)

    def test_write_then_check(self):
        with support.captured() as (out, _):
            self.module.main(['--write', '--helium', str(self.helium)])
        self.assertIn('2 lines', out.getvalue())
        listed = self.module.LIST.read_text(encoding='utf-8')
        self.assertIn('zelium/prefs.patch chrome/browser/prefs.cc\n'
                      '    helium_privacy_default();\n', listed)
        with support.captured() as (out, _):
            self.module.main(['--helium', str(self.helium)])
        self.assertEqual(out.getvalue(), 'zelium patches remove only the 2 listed Helium lines\n')

    def test_unlisted_removal_fails(self):
        self.module.LIST.write_text('# nothing listed\n', encoding='utf-8')
        with support.captured() as (out, _), self.assertRaises(SystemExit) as raised:
            self.module.main(['--helium', str(self.helium)])
        self.assertEqual(raised.exception.code, 1)
        self.assertIn('that patches/helium-removals does not list', out.getvalue())


if __name__ == '__main__':
    unittest.main()
