import os
import unittest

import support
from zelium_ci import gn_args, platforms
from zelium_ci.gn_args import GnArgsError

HELIUM = 'symbol_level=1\nis_official_build=true\nuse_siso=true\n'
PLATFORM = '# Linux\nis_debug=false\nsymbol_level = 0  # override\n'
ZELIUM = 'is_official_build=false\ntarget_cpu="x64"\n'


def old_linux(*texts):
    """zelium-linux's scripts/merge_gn_args.py, for well-formed input"""
    args = {}
    for text in texts:
        for line in text.splitlines():
            line = line.split('#', 1)[0].strip()
            if not line:
                continue
            key, _, value = line.partition('=')
            args.pop(key.strip(), None)
            args[key.strip()] = value.strip()
    return ''.join(f'{key} = {value}\n' for key, value in args.items())


def old_windows(*texts):
    """zelium-windows' gn_args.merge and zelium's scripts/build, for well-formed input"""
    args = {}
    for text in texts:
        for line in text.splitlines():
            line = line.split('#', 1)[0].strip()
            if line:
                key, _, value = line.partition('=')
                args[key.strip()] = value.strip()
    return ''.join(f'{key}={value}\n' for key, value in args.items())


class ParseTest(unittest.TestCase):
    def test_comments_and_spacing(self):
        text = '# header\n\n  a = 1 # one\nb=2\n\tc =  "x"  \n'
        self.assertEqual(gn_args.parse_lines(text), [('a', '1'), ('b', '2'), ('c', '"x"')])

    def test_hash_inside_a_string_is_not_a_comment(self):
        text = 'a = "x#y" # c\nb = "q\\"#" #\n'
        self.assertEqual(gn_args.parse(text), {'a': '"x#y"', 'b': '"q\\"#"'})

    def test_lists_on_one_line(self):
        self.assertEqual(gn_args.parse('a = [ "x", "y" ]'), {'a': '[ "x", "y" ]'})

    def test_later_assignment_wins(self):
        self.assertEqual(gn_args.parse('a=1\na=2\n'), {'a': '2'})

    def test_crlf(self):
        self.assertEqual(gn_args.parse('a=1\r\nb=2\r\n'), {'a': '1', 'b': '2'})

    def test_malformed_lines(self):
        for text in ('a', 'a =', '= 1', 'a b = 1', 'a += [1]', '1a = 2', 'a.b = 1'):
            with self.assertRaises(GnArgsError, msg=text):
                gn_args.parse(text, 'flags.gn')
        with self.assertRaisesRegex(GnArgsError, r'^flags\.gn:2: '):
            gn_args.parse('a=1\nbroken\n', 'flags.gn')


class MergeTest(unittest.TestCase):
    def test_first_order_matches_windows_and_scripts_build(self):
        text = gn_args.format_args(gn_args.merge(HELIUM, PLATFORM, ZELIUM), 'compact')
        self.assertEqual(text, old_windows(HELIUM, PLATFORM, ZELIUM))
        self.assertEqual(text, 'symbol_level=0\nis_official_build=false\nuse_siso=true\n'
                               'is_debug=false\ntarget_cpu="x64"\n')

    def test_last_order_matches_linux(self):
        merged = gn_args.merge(HELIUM, PLATFORM, ZELIUM, order='last')
        text = gn_args.format_args(merged, 'spaced')
        self.assertEqual(text, old_linux(HELIUM, PLATFORM, ZELIUM))
        self.assertEqual(list(merged), ['use_siso', 'is_debug', 'symbol_level',
                                        'is_official_build', 'target_cpu'])

    def test_platform_adapters(self):
        self.assertEqual(platforms.get('linux').merge_gn_args(HELIUM, PLATFORM, ZELIUM),
                         old_linux(HELIUM, PLATFORM, ZELIUM))
        self.assertEqual(platforms.get('windows').merge_gn_args(HELIUM, PLATFORM, ZELIUM),
                         old_windows(HELIUM, PLATFORM, ZELIUM))
        # macOS writes args.gn as helium-macos' build does: first order, compact.
        self.assertEqual(platforms.get('macos').merge_gn_args(HELIUM, PLATFORM, ZELIUM),
                         old_windows(HELIUM, PLATFORM, ZELIUM))

    def test_layers_of_every_kind(self):
        merged = gn_args.merge('a=1\nb=2', {'b': '3', 'c': 4}, [('a', '5')])
        self.assertEqual(merged, {'a': '5', 'b': '3', 'c': '4'})

    def test_empty(self):
        self.assertEqual(gn_args.format_args(gn_args.merge()), '')
        self.assertEqual(gn_args.format_args(gn_args.merge('# nothing\n')), '')

    def test_unknown_order_or_style(self):
        with self.assertRaises(ValueError):
            gn_args.merge(order='middle')
        with self.assertRaises(ValueError):
            gn_args.format_args({}, 'tabs')


class FilesTest(unittest.TestCase):
    def setUp(self):
        self.dir = support.temporary_dir()
        self.path = self.dir.__enter__()
        self.addCleanup(self.dir.__exit__, None, None, None)
        self.files = []
        for name, text in (('flags.gn', HELIUM), ('flags.linux.gn', PLATFORM),
                           ('flags.dev.gn', ZELIUM)):
            path = self.path / name
            path.write_text(text, encoding='utf-8')
            self.files.append(str(path))

    def test_merge_files_with_overrides(self):
        text = gn_args.merge_files(self.files, overrides=[('target_cpu', '"arm64"')])
        self.assertIn('target_cpu="arm64"\n', text)

    def test_real_flag_files(self):
        dev = support.ROOT / 'flags.dev.gn'
        text = gn_args.merge_files([dev])
        self.assertEqual(text, old_windows(dev.read_text(encoding='utf-8')))
        self.assertIn('is_component_build=true\n', text)

    def test_write_if_changed(self):
        out = self.path / 'args.gn'
        self.assertTrue(gn_args.write_if_changed(out, 'a=1\n'))
        before = os.stat(out).st_mtime_ns
        self.assertFalse(gn_args.write_if_changed(out, 'a=1\n'))
        self.assertEqual(os.stat(out).st_mtime_ns, before)
        self.assertTrue(gn_args.write_if_changed(out, 'a=2\n'))
        self.assertEqual(out.read_bytes(), b'a=2\n')
        self.assertFalse((self.path / 'args.gn.new').exists())

    def run_main(self, *args):
        with support.captured() as (out, err):
            status = gn_args.main(list(args))
        return status, out.getvalue(), err.getvalue()

    def test_main_to_file(self):
        out = self.path / 'out.gn'
        status, _, _ = self.run_main('--platform', 'linux', '-o', str(out), *self.files)
        self.assertEqual(status, 0)
        self.assertEqual(out.read_bytes(), old_linux(HELIUM, PLATFORM, ZELIUM).encode())
        status, _, _ = self.run_main('--order', 'first', '--style', 'compact', '--set',
                                     'is_debug=true', '-o', str(out), '--if-changed', *self.files)
        self.assertEqual(status, 0)
        self.assertIn(b'is_debug=true\n', out.read_bytes())

    def test_main_errors(self):
        bad = self.path / 'bad.gn'
        bad.write_text('nonsense\n', encoding='utf-8')
        status, _, err = self.run_main(str(bad))
        self.assertEqual(status, 1)
        self.assertIn('bad.gn:1', err)
        status, _, err = self.run_main(str(self.path / 'missing.gn'))
        self.assertEqual(status, 1)
        with support.captured(), self.assertRaises(SystemExit):
            gn_args.main(['--if-changed', *self.files])
        with support.captured(), self.assertRaises(SystemExit):
            gn_args.main(['--set', 'nonsense', *self.files])


if __name__ == '__main__':
    unittest.main()
