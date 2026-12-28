import hashlib
import io
import json
import shutil
import unittest
from pathlib import Path

import support
from zelium_ci import platforms, warm

LINUX_CLANG = '../../third_party/llvm-build/Release+Asserts/bin/clang'
WINDOWS_CLANG = ('ninja -t msvc -e environment.x64 -- '
                 '..\\..\\third_party\\llvm-build\\Release+Asserts\\bin\\clang-cl.exe /c ')
HAS_PATCH = shutil.which('patch') is not None


def enter(test, context):
    """test.enterContext() of Python 3.11, for 3.10"""
    value = context.__enter__()
    test.addCleanup(context.__exit__, None, None, None)
    return value


def diff(path, old, new, create=False):
    """A git-style diff of one file, old and new being lists of lines"""
    head = f'diff --git a/{path} b/{path}\n'
    if create:
        head += f'new file mode 100644\n--- /dev/null\n+++ b/{path}\n'
        return head + f'@@ -0,0 +1,{len(new)} @@\n' + ''.join(f'+{x}\n' for x in new)
    head += f'--- a/{path}\n+++ b/{path}\n'
    body = ''.join(f'-{x}\n' for x in old) + ''.join(f'+{x}\n' for x in new)
    return head + f'@@ -1,{len(old)} +1,{len(new)} @@\n' + body


def quiet(function, *args, **kwargs):
    with support.captured():
        return function(*args, **kwargs)


class SeriesTest(unittest.TestCase):

    def test_series_and_sections(self):
        with support.temporary_dir() as d:
            self.assertEqual(warm.read_series(d), [])
            (d / 'series').write_text('# zelium\na.patch\n\nz/b.patch  # second\n')
            self.assertEqual(warm.read_series(d), ['a.patch', 'z/b.patch'])
            (d / 'series').write_text('../outside.patch\n')
            with self.assertRaises(warm.WarmError):
                warm.read_series(d)
        patch = ('A commit message\n---\n' + diff('a.cc', ['1'], ['2'])
                 + diff('gone.cc', ['x'], []).replace('+++ b/gone.cc', '+++ /dev/null')
                 + 'diff --git a/x b/y\nrename from x\nrename to y\n').encode()
        found = [(path, plain) for path, _, plain in warm.sections(patch)]
        self.assertEqual(found, [('a.cc', True), ('gone.cc', True),
                                 ('(unsupported) a/x b/y', False)])

    def test_shared_series_exposes_every_file_to_warm_up(self):
        patches = support.ROOT / 'patches'
        for name in warm.read_series(patches):
            with self.subTest(patch=name):
                data = (patches / name).read_bytes()
                self.assertNotIn(b'\r\n', data, 'patches must retain LF on Windows')
                # A plain unified diff applies in a build, but without diff --git
                # the warm-up cannot split the patch into individual files.
                targets = [line[6:].split(b'\t')[0].decode() for line in data.splitlines()
                           if line.startswith(b'+++ b/')]
                parsed = [path for path, _, plain in warm.sections(data) if plain]
                self.assertEqual(parsed, targets)

    def test_safe_path(self):
        for path in ('a.cc', 'third_party/x/BUILD.gn', 'a..b/c'):
            self.assertTrue(warm.safe_path(path), path)
        for path in ('', '/etc/passwd', '../x', 'a/../../x', 'C:/x', 'a\\b', 'a\0b'):
            self.assertFalse(warm.safe_path(path), path)


@unittest.skipUnless(HAS_PATCH, 'no GNU patch')
class LinuxApplyTest(unittest.TestCase):
    """zelium's series and overlay, revertable, as the Linux warm-up applies them"""

    def setUp(self):
        root = Path(enter(self, support.temporary_dir()))
        self.tree, self.zelium, self.state = root / 'src', root / 'zelium', root / 'state'
        self.report = root / 'report.json'
        files = {'a.cc': ['a1', 'a2'], 'b.cc': ['b1', 'b2'], 'x/BUILD.gn': ['g1'],
                 'c.cc': ['c1']}
        for name, lines in files.items():
            path = self.tree / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(''.join(f'{line}\n' for line in lines), newline='\n')
        self.pristine = self.snapshot()
        patches = self.zelium / 'patches'
        (patches / 'z').mkdir(parents=True)
        # one.patch: a.cc, b.cc and the build file apply; two.patch: a second change to b.cc
        # that does not (it expects a line Helium no longer has), and one to c.cc that does.
        (patches / 'z' / 'one.patch').write_text(
            'From: someone\n\nA commit message.\n---\n'
            + diff('a.cc', ['a1', 'a2'], ['a1', 'A2'])
            + diff('b.cc', ['b1', 'b2'], ['b1', 'B2'])
            + diff('x/BUILD.gn', ['g1'], ['G1']), newline='\n')
        (patches / 'z' / 'two.patch').write_text(
            diff('b.cc', ['b1', 'gone'], ['b1', 'BB']) + diff('c.cc', ['c1'], ['C1']),
            newline='\n')
        (patches / 'series').write_text('# zelium\nz/one.patch\nz/two.patch  # second\n',
                                        newline='\n')
        overlay = self.zelium / 'chromium'
        (overlay / 'new').mkdir(parents=True)
        (overlay / 'new' / 'n.cc').write_text('new\n', newline='\n')
        (overlay / 'c.cc').write_text('clash\n', newline='\n')

    def snapshot(self):
        return {p.relative_to(self.tree).as_posix(): p.read_bytes()
                for p in sorted(self.tree.rglob('*')) if p.is_file()}

    def cli(self, *args):
        with support.captured() as (out, err):
            code = warm.main([*map(str, args)])
        return code, out.getvalue() + err.getvalue()

    def apply(self, *extra):
        code, text = self.cli('apply', self.tree, '--zelium', self.zelium, '--state', self.state,
                              '--report', self.report, *extra)
        self.assertEqual(code, 0, text)
        return json.loads(self.report.read_text())

    def test_all_or_nothing_per_file_and_revert_restores_helium(self):
        report = self.apply()
        tree = self.snapshot()
        self.assertEqual((self.tree / 'a.cc').read_text(), 'a1\nA2\n')
        self.assertEqual(tree['b.cc'], self.pristine['b.cc'])  # one of its sections failed
        self.assertEqual((self.tree / 'c.cc').read_text(), 'C1\n')
        self.assertEqual((self.tree / 'x/BUILD.gn').read_text(), 'G1\n')
        self.assertEqual((self.tree / 'new/n.cc').read_text(), 'new\n')
        self.assertEqual(report['files_applied'], 3)
        self.assertEqual(report['new_files'], 1)
        self.assertEqual(report['new_files_clashing'], ['c.cc'])
        self.assertEqual(report['clashing'], ['zelium: c.cc'])
        self.assertEqual([(s['file'], s['why']) for s in report['skipped']],
                         [('b.cc', 'z/two.patch does not apply')])
        self.assertEqual(self.cli('revert', self.tree, self.state)[0], 0)
        self.assertEqual(self.snapshot(), self.pristine)
        self.assertFalse(self.state.exists())

    def test_v8_consumers_wait_for_header_verification(self):
        name = 'zelium/v8-generated-headers.patch'
        patches = support.ROOT / 'patches'
        self.assertIn(name, warm.read_series(patches))
        local = self.zelium / 'patches'
        (local / 'series').write_text(name + '\n')
        (local / name).parent.mkdir()
        shutil.copyfile(patches / name, local / name)
        build = self.tree / 'v8/BUILD.gn'
        build.parent.mkdir()
        # Match V8's line numbers so this tests ordering without relying on
        # patch finding a hunk thousands of lines outside the fixture.
        headers = '\n' * 2993 + """group("generated_headers") {
  visibility = [ ":*" ]

  if (v8_use_checked_in_generated_headers) {
    public_deps = [ ":checked_in_generated_headers" ]
  } else {
    public_deps = [
      ":generate_bytecode_builtins_list",
      ":run_torque",
    ]
  }
}
"""
        build.write_text(headers, newline='\n')
        self.assertEqual(self.apply()['skipped'], [])
        checked, fallback = build.read_text().split('  } else {')
        self.assertIn('public_deps = [ ":checked_in_generated_headers" ]', checked)
        self.assertIn('    deps = [ ":verify_checked_in_generated_headers" ]', checked)
        self.assertEqual(fallback, headers.split('  } else {')[1])

    def test_no_build_files_leaves_them_as_helium_has_them(self):
        report = self.apply('--no-build-files')
        tree = self.snapshot()
        self.assertEqual(tree['x/BUILD.gn'], self.pristine['x/BUILD.gn'])
        self.assertEqual((self.tree / 'a.cc').read_text(), 'a1\nA2\n')
        self.assertIn({'series': 'zelium', 'file': 'x/BUILD.gn', 'patches': ['z/one.patch'],
                       'why': 'build file'}, report['skipped'])
        self.cli('revert', self.tree, self.state)
        self.assertEqual(self.snapshot(), self.pristine)

    def test_bytes_kept_as_they_are_and_odd_sections_reported(self):
        # A CRLF file, a form feed and a byte that is not UTF-8 go through patch untouched; a
        # rename is reported and left alone.
        (self.tree / 'w.cc').write_bytes(b'w1\r\n\x0cw2\xff\r\n')
        self.pristine = self.snapshot()
        patch = (b'diff --git a/w.cc b/w.cc\n--- a/w.cc\n+++ b/w.cc\n@@ -1,2 +1,2 @@\n'
                 b'-w1\r\n+W1\r\n \x0cw2\xff\r\n'
                 b'diff --git a/old.cc b/new.cc\nsimilarity index 100%\n'
                 b'rename from old.cc\nrename to new.cc\n')
        (self.zelium / 'patches' / 'z' / 'one.patch').write_bytes(patch)
        (self.zelium / 'patches' / 'z' / 'two.patch').write_text('')
        report = self.apply()
        self.assertEqual((self.tree / 'w.cc').read_bytes(), b'W1\r\n\x0cw2\xff\r\n')
        self.assertEqual(report['files_applied'], 1)
        self.assertEqual([s['why'] for s in report['skipped']], ['not a plain change of one file'])
        self.cli('revert', self.tree, self.state)
        self.assertEqual(self.snapshot(), self.pristine)

    def test_refuses_paths_outside_the_tree_and_a_second_apply(self):
        (self.zelium / 'patches' / 'z' / 'one.patch').write_text(diff('../evil', ['a'], ['b']))
        code, text = self.cli('apply', self.tree, '--zelium', self.zelium, '--state', self.state)
        self.assertEqual(code, 1)
        self.assertIn('refusing the path', text)
        self.assertEqual(self.snapshot(), self.pristine)
        (self.zelium / 'patches' / 'z' / 'one.patch').write_text(
            diff('a.cc', ['a1', 'a2'], ['a1', 'A2']))
        self.apply()
        code, text = self.cli('apply', self.tree, '--zelium', self.zelium, '--state', self.state)
        self.assertEqual(code, 1)
        self.assertIn('revert it first', text)

    def test_refuses_a_link_in_the_tree(self):
        (self.tree / 'a.cc').unlink()
        (self.tree / 'a.cc').symlink_to(self.tree / 'c.cc')
        report = self.apply()
        self.assertIn(('a.cc', 'not a regular file in the tree'),
                      [(s['file'], s['why']) for s in report['skipped']])
        self.assertEqual((self.tree / 'c.cc').read_text(), 'C1\n')

    def test_no_zelium_checkout(self):
        code, text = self.cli('apply', self.tree, '--zelium', self.tree)
        self.assertEqual(code, 1)
        self.assertIn('no zelium checkout', text)


@unittest.skipUnless(HAS_PATCH, 'no GNU patch')
class WindowsApplyTest(unittest.TestCase):
    """zelium's layer, then the platform's own series and files, without a state"""

    def setUp(self):
        self.tmp = Path(enter(self, support.temporary_dir()))
        self.tree = self.tmp / 'src'
        self.tree.mkdir()
        (self.tree / 'a.cc').write_text('one\n')
        (self.tree / 'b.cc').write_text('two\n')
        (self.tree / 'kept.h').write_text('Helium\n')
        self.zelium = self.tmp / 'zelium'
        self.windows = self.tmp / 'windows'
        for series in (self.zelium / 'patches', self.windows):
            series.mkdir(parents=True)

    def series(self, directory, patches):
        for name, text in patches.items():
            (directory / name).write_text(text)
        (directory / 'series').write_text(''.join(f'{name}\n' for name in patches))

    def layers(self, files=None):
        return warm.zelium_layers(self.zelium, [('zelium-windows', self.windows,
                                                 files or self.tmp / 'none')])

    def test_file_by_file(self):
        self.series(self.zelium / 'patches', {
            # a.cc goes in; b.cc does not. kept.h's own second section fails, so kept.h comes
            # out again, whole.
            '1.patch': 'Preamble that is not a file\n' + diff('a.cc', ['one'], ['uno'])
                       + diff('b.cc', ['zwei'], ['deux']) + diff('new.cc', [], ['n'], create=True),
            '2.patch': diff('kept.h', ['Helium'], ['zelium']) + diff('kept.h', ['nope'], ['x']),
        })
        overlay = self.zelium / 'chromium' / 'dir'
        overlay.mkdir(parents=True)
        (overlay / 'added.cc').write_text('added\n')
        (self.zelium / 'chromium' / 'a.cc').write_text('clash\n')
        self.series(self.windows, {'w.patch': diff('a.cc', ['uno'], ['eins'])})

        report = quiet(warm.apply, self.tree, self.layers(), report_path=self.tmp / 'r.json')
        self.assertEqual((self.tree / 'a.cc').read_text(), 'eins\n')
        self.assertEqual((self.tree / 'b.cc').read_text(), 'two\n')
        self.assertEqual((self.tree / 'new.cc').read_text(), 'n\n')
        self.assertEqual((self.tree / 'kept.h').read_text(), 'Helium\n')
        self.assertEqual((self.tree / 'dir' / 'added.cc').read_text(), 'added\n')
        applied = sorted((x['series'], x['file']) for x in report['applied'])
        self.assertEqual(applied, [('zelium', 'a.cc'), ('zelium', 'new.cc'),
                                   ('zelium-windows', 'a.cc')])
        self.assertEqual(sorted(x['file'] for x in report['skipped']), ['b.cc', 'kept.h'])
        self.assertEqual(report['new_files'], 1)
        self.assertEqual(report['clashing'], ['zelium: a.cc'])
        self.assertEqual(json.loads((self.tmp / 'r.json').read_text()), report)
        self.assertEqual(list(self.tree.rglob('*.orig')) + list(self.tree.rglob('*.rej')), [])

    def test_refuses_paths_outside_the_tree(self):
        self.series(self.zelium / 'patches', {'1.patch': diff('../x', ['a'], ['b'])})
        with self.assertRaises(warm.WarmError):
            quiet(warm.apply, self.tree, self.layers())

    def test_unsupported_sections_are_reported(self):
        rename = 'diff --git a/a.cc b/c.cc\nsimilarity index 100%\nrename from a.cc\nrename to c.cc\n'
        self.series(self.zelium / 'patches', {'1.patch': rename})
        report = quiet(warm.apply, self.tree, self.layers())
        self.assertEqual([x['why'] for x in report['skipped']], ['not a plain change of one file'])
        self.assertTrue((self.tree / 'a.cc').exists())

    def test_layer_argument(self):
        layer = warm._layer  # pylint: disable=protected-access
        self.assertEqual(layer('w:C:\\p\\patches:D:/files'),
                         ('w', Path('C:\\p\\patches'), Path('D:/files')))
        self.assertEqual(layer('w::files'), ('w', None, Path('files')))
        self.assertEqual(layer('w:patches'), ('w', Path('patches'), None))
        for bad in ('w', ':p', 'a:b:c:d'):
            with self.assertRaises(Exception):
                layer(bad)


def step(output, rule, command='', inputs=(), implicit=(), extra=(), order_only=()):
    return {'output': output, 'rule': rule, 'command': command, 'inputs': list(inputs),
            'implicit_inputs': list(implicit), 'extra_outputs': list(extra),
            'order_only_inputs': list(order_only)}


def linux_graph():
    objs = [f'obj/chrome/f{i}.o' for i in range(40)]
    steps = [step('chrome', 'link', 'ld', objs + ['obj/x/asm.o', 'obj/rust/lib.rlib']),
             step('chromedriver', 'link', 'ld', ['obj/driver/main.o', 'obj/chrome/f0.o']),
             step('obj/driver/main.o', 'clang_x64_cxx', LINUX_CLANG + '++ -c main.cc',
                  ['../../driver/main.cc'], ['gen/driver/gen.h']),
             step('gen/driver/gen.h', 'action', 'python3 gen.py'),
             step('obj/x/asm.o', 'asm', LINUX_CLANG + ' -c asm.S'),
             step('obj/rust/lib.rlib', 'rust_rlib', 'rustc'),
             # A compile that neither root needs.
             step('obj/unused/u.o', 'cxx', LINUX_CLANG + '++ -c u.cc'),
             # A "compile" with another compiler: not one siso looks up remotely.
             step('obj/chrome/other.o', 'cxx', 'gcc -c other.cc')]
    steps[0]['inputs'].append('obj/chrome/other.o')
    steps += [step(o, 'cxx' if i % 2 else 'cc', LINUX_CLANG + ('++' if i % 2 else '') + ' -c x',
                   [f'../../chrome/f{i}.cc']) for i, o in enumerate(objs)]
    return ''.join(json.dumps(s) + '\n' for s in steps)


def windows_graph():
    steps = [
        {'output': 'chrome', 'rule': 'phony', 'inputs': ['chrome.exe', 'chrome.dll']},
        {'output': 'setup', 'rule': 'phony', 'inputs': ['setup.exe']},
        {'output': 'mini_installer', 'rule': 'phony', 'inputs': ['mini_installer.exe']},
        {'output': 'chrome.dll', 'rule': 'solink', 'command': 'lld-link /dll',
         'inputs': [f'obj/c/{n}.obj' for n in range(200)] + ['obj/c/x.res', 'obj/c/y.obj'],
         'extra_outputs': ['chrome.dll.lib']},
        {'output': 'chrome.exe', 'rule': 'link', 'command': 'lld-link',
         'inputs': ['obj/e/main.obj'], 'implicit_inputs': ['chrome.dll.lib']},
        {'output': 'setup.exe', 'rule': 'link', 'command': 'lld-link',
         'inputs': ['obj/s/setup.obj'], 'order_only_inputs': ['gen/s/res.h']},
        {'output': 'mini_installer.exe', 'rule': 'link', 'command': 'lld-link',
         'inputs': ['obj/m/mini.obj']},
        {'output': 'gen/s/res.h', 'rule': '__s_res___action', 'command': 'python3 x.py'},
        {'output': 'obj/c/x.res', 'rule': 'rc', 'command': 'rc.exe x.rc'},
        {'output': 'obj/c/y.obj', 'rule': 'asm', 'command': WINDOWS_CLANG + 'y.S'},
        {'output': 'obj/e/main.obj', 'rule': 'cxx', 'command': WINDOWS_CLANG + 'main.cc'},
        {'output': 'obj/s/setup.obj', 'rule': 'toolchain_cxx', 'command': WINDOWS_CLANG + 's.cc'},
        {'output': 'obj/m/mini.obj', 'rule': 'cc', 'command': WINDOWS_CLANG + 'm.c'},
        {'output': 'obj/u/unused.obj', 'rule': 'cxx', 'command': WINDOWS_CLANG + 'u.cc'},
    ]
    steps += [{'output': f'obj/c/{n}.obj', 'rule': 'cxx', 'command': WINDOWS_CLANG + f'{n}.cc'}
              for n in range(200)]
    return ''.join(json.dumps(s) + '\n' for s in steps) + '\n'


GRAPHS = {
    'linux': (linux_graph, {f'obj/chrome/f{i}.o' for i in range(40)} | {'obj/driver/main.o'}),
    'windows': (windows_graph, {f'obj/c/{n}.obj' for n in range(200)}
                | {'obj/e/main.obj', 'obj/s/setup.obj', 'obj/m/mini.obj'}),
}


class PickTest(unittest.TestCase):

    def pick(self, platform, shard, shards, **kwargs):
        graph, _ = GRAPHS[platform]
        return warm.pick(io.StringIO(graph()), shard, shards, platforms.get(platform), **kwargs)

    def test_shards_are_disjoint_and_cover_every_compile_once(self):
        for platform, (_, want) in GRAPHS.items():
            with self.subTest(platform):
                seen, counts = [], None
                for shard in range(1, 5):
                    mine, stats = self.pick(platform, shard, 4)
                    counts = counts or stats['shard_compiles']
                    self.assertEqual(stats['shard_compiles'], counts)
                    self.assertEqual(stats['compiles'], len(want))
                    self.assertEqual(len(mine), counts[shard - 1])
                    seen += mine
                self.assertEqual(len(seen), len(set(seen)))
                self.assertEqual(set(seen), want)
                self.assertEqual(sum(counts), len(want))

    def test_shard_depends_on_the_output_only(self):
        self.assertEqual(warm.shard_of('obj/chrome/f1.o', 8),
                         int.from_bytes(hashlib.sha256(b'obj/chrome/f1.o').digest()[:8],
                                        'big') % 8 + 1)
        self.assertEqual(self.pick('windows', 3, 7), self.pick('windows', 3, 7))
        mine, _ = self.pick('linux', 1, 1)
        self.assertTrue(all(warm.shard_of(output, 1) == 1 for output in mine))

    def test_roots_and_source_bytes(self):
        mine, stats = self.pick('linux', 1, 1, roots=['chromedriver'])
        self.assertEqual(sorted(mine), ['obj/chrome/f0.o', 'obj/driver/main.o'])
        with support.temporary_dir() as d:
            (d / 'driver').mkdir()
            (d / 'driver' / 'main.cc').write_bytes(b'x' * 10)
            _, stats = self.pick('linux', 1, 1, roots=['chromedriver'], source_dir=d / 'out')
            self.assertEqual(stats['shard_source_bytes'], [0])
            out = d / 'out' / 'Default'
            out.mkdir(parents=True)
            _, stats = self.pick('linux', 1, 1, roots=['chromedriver'], source_dir=out)
            self.assertEqual(stats['shard_source_bytes'], [10])

    def test_refuses(self):
        for shard, shards in ((0, 4), (5, 4), (1, 65)):
            with self.assertRaises(warm.WarmError):
                self.pick('linux', shard, shards)
        with self.assertRaisesRegex(warm.WarmError, 'no chrome'):
            warm.pick(io.StringIO(json.dumps(step('x', 'cxx')) + '\n'), 1, 1,
                      platforms.get('linux'))
        with self.assertRaisesRegex(warm.WarmError, 'no compiles'):
            warm.pick(io.StringIO('{"output": "chrome", "rule": "phony"}\n'
                                  '{"output": "chromedriver", "rule": "phony"}\n'), 1, 2,
                      platforms.get('linux'))

    def test_cli(self):
        with support.temporary_dir() as d:
            graph = d / 'graph.jsonl'
            graph.write_text(windows_graph())
            with support.captured() as (out, _):
                code = warm.main(['pick', '--platform', 'win', '2', '3', str(d / 't.txt'),
                                  str(d / 's.json'), '--graph', str(graph), '--ninja', str(d)])
            self.assertEqual(code, 0)
            targets = (d / 't.txt').read_text().split()
            stats = json.loads((d / 's.json').read_text())
            self.assertEqual(len(targets), stats['shard_compiles'][1])
            self.assertTrue((d / 'zelium_warm.ninja').is_file())
            self.assertIn('compiles per shard', out.getvalue())
            with support.captured() as (out, _):
                self.assertEqual(warm.main(['shard', '--shards', '4', 'obj/a.o']), 0)
            self.assertEqual(out.getvalue(), f'{warm.shard_of("obj/a.o", 4)} obj/a.o\n')
            with support.captured():
                self.assertEqual(warm.main(['shard', '--shards', '65', 'obj/a.o']), 2)
                self.assertEqual(warm.main(['pick', '--platform', 'linux', '1', '1',
                                            str(d / 't'), str(d / 's'), '--graph',
                                            str(d / 'missing')]), 1)


class NinjaTest(unittest.TestCase):

    def test_phony_target(self):
        with support.temporary_dir() as out:
            path = warm.write_ninja(out, ['obj/a b/x.obj', 'obj/c$d/y:z.obj'])
            self.assertEqual(path.read_text(), 'include build.ninja\n'
                             'build zelium_warm: phony $\n    obj/a$ b/x.obj $\n'
                             '    obj/c$$d/y$:z.obj\n')


if __name__ == '__main__':
    unittest.main()
