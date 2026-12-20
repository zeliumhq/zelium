import hashlib
import json
import os
import sys
import unittest

import support
from test_gha import parse_file_command
from zelium_ci import artifact
from zelium_ci.artifact import ArtifactError

EMPTY = hashlib.sha256(b'').hexdigest()


def sha(data):
    return hashlib.sha256(data).hexdigest()


def write(path, data=b''):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)
    return path


def can_symlink(directory):
    try:
        os.symlink(directory / 'missing', directory / '.probe')
    except (OSError, NotImplementedError):
        return False
    os.unlink(directory / '.probe')
    return True


class Case(unittest.TestCase):
    def setUp(self):
        context = support.temporary_dir()
        self.dir = context.__enter__()
        self.addCleanup(context.__exit__, None, None, None)

    def tree(self, name='tree', files=None):
        root = self.dir / name
        root.mkdir()
        for relative, data in (files or {'a.txt': b'a', 'sub/b.bin': b'b' * 3,
                                          'sub/deeper/c': b''}).items():
            write(root / relative, data)
        return root

    def symlink(self, target, link):
        if not can_symlink(self.dir):
            self.skipTest('symbolic links are not available')
        os.symlink(target, link)


class NameTest(unittest.TestCase):
    def test_plain_names(self):
        for name in ('a', 'a.txt', 'sub/b.bin', 'a/b/c', '.hidden', 'a..b', 'x-y_z', 'ünï'):
            self.assertEqual(artifact.check_name(name), name)

    def test_unsafe_names(self):
        for name in ('', '/abs', '/', '.', '..', '../x', 'a/../b', 'a/./b', './a', 'a/', 'a//b',
                     'a\\b', 'C:x', 'C:/x', 'a:stream', 'a.', 'a ', 'dir./b', 'a*', 'a?', 'a|b',
                     'a"b', 'a<b', 'a>b', 'a\nb', 'a\rb', 'a\x00b', 'a\tb', 'a\x7fb', None, 5):
            with self.subTest(name=name), self.assertRaises(ArtifactError):
                artifact.check_name(name)

    def test_digests(self):
        self.assertEqual(artifact.check_digest(EMPTY.upper()), EMPTY)
        self.assertEqual(artifact.check_digest(f' {EMPTY}\n'), EMPTY)
        for value in ('', None, EMPTY[:-1], EMPTY + '0', 'g' * 64, EMPTY[:-1] + ' '):
            with self.subTest(value=value), self.assertRaises(ArtifactError):
                artifact.check_digest(value)


class HashTest(Case):
    def test_file(self):
        path = write(self.dir / 'f.bin', b'hello')
        self.assertEqual(artifact.file_sha256(path), sha(b'hello'))
        self.assertEqual(artifact.file_sha256(write(self.dir / 'empty')), EMPTY)

    def test_large_file_in_chunks(self):
        data = os.urandom(artifact.CHUNK * 2 + 17)
        self.assertEqual(artifact.file_sha256(write(self.dir / 'big', data)), sha(data))

    def test_set_of_a_directory(self):
        files = artifact.hash_set([self.tree()])
        self.assertEqual(files.digests, {'a.txt': sha(b'a'), 'sub/b.bin': sha(b'bbb'),
                                         'sub/deeper/c': EMPTY})
        manifest = (f'{sha(b"a")}  a.txt\n{sha(b"bbb")}  sub/b.bin\n{EMPTY}  sub/deeper/c\n')
        self.assertEqual(files.manifest(), manifest)
        self.assertEqual(files.digest, sha(manifest.encode()))
        self.assertEqual(len(files), 3)

    def test_set_digest_is_independent_of_order_and_location(self):
        one = self.tree('one', {'z': b'1', 'a/b': b'2', 'm': b'3'})
        two = self.tree('two', {'m': b'3', 'z': b'1', 'a/b': b'2'})
        self.assertEqual(artifact.hash_set([one]).digest, artifact.hash_set([two]).digest)
        self.assertEqual(artifact.FileSet({'b': EMPTY, 'a': EMPTY}).manifest(),
                         artifact.FileSet({'a': EMPTY, 'b': EMPTY}).manifest())

    def test_set_digest_changes_with_names_and_content(self):
        base = artifact.hash_set([self.tree('one', {'a': b'1', 'b': b'2'})]).digest
        for name, files in (('renamed', {'a': b'1', 'c': b'2'}),
                            ('changed', {'a': b'1', 'b': b'3'}),
                            ('added', {'a': b'1', 'b': b'2', 'c': b''}),
                            ('removed', {'a': b'1'}),
                            ('moved', {'a': b'1', 'x/b': b'2'})):
            with self.subTest(name):
                self.assertNotEqual(artifact.hash_set([self.tree(name, files)]).digest, base)

    def test_empty_directory_is_the_empty_set(self):
        root = self.dir / 'empty'
        (root / 'only' / 'dirs').mkdir(parents=True)
        files = artifact.hash_set([root])
        self.assertEqual(len(files), 0)
        self.assertEqual(files.digest, EMPTY)

    def test_files_by_name_and_under_base(self):
        root = self.tree()
        files = artifact.list_files([root / 'a.txt', root / 'sub' / 'b.bin'])
        self.assertEqual(sorted(files), ['a.txt', 'b.bin'])
        files = artifact.list_files([root / 'a.txt', root / 'sub'], base=root)
        self.assertEqual(sorted(files), ['a.txt', 'sub/b.bin', 'sub/deeper/c'])
        self.assertEqual(sorted(artifact.list_files([root], base=root)),
                         ['a.txt', 'sub/b.bin', 'sub/deeper/c'])
        self.assertEqual(sorted(artifact.list_files([root / 'sub'])), ['b.bin', 'deeper/c'])

    def test_base_refuses_paths_outside(self):
        root = self.tree()
        outside = write(self.dir / 'outside', b'x')
        with self.assertRaisesRegex(ArtifactError, 'not under'):
            artifact.list_files([outside], base=root)
        with self.assertRaisesRegex(ArtifactError, 'not under'):
            artifact.list_files([self.dir], base=root)
        with self.assertRaisesRegex(ArtifactError, 'not a directory'):
            artifact.list_files([outside], base=outside)

    def test_two_files_of_one_name(self):
        write(self.dir / 'x' / 'same', b'1')
        write(self.dir / 'y' / 'same', b'2')
        with self.assertRaisesRegex(ArtifactError, 'two files'):
            artifact.list_files([self.dir / 'x' / 'same', self.dir / 'y' / 'same'])
        with self.assertRaisesRegex(ArtifactError, 'two files'):
            artifact.list_files([self.dir / 'x', self.dir / 'y'])

    def test_missing_path(self):
        with self.assertRaisesRegex(ArtifactError, 'no such file'):
            artifact.hash_set([self.dir / 'nothing'])

    def test_links_are_refused(self):
        root = self.tree()
        self.symlink(root / 'a.txt', root / 'link')
        with self.assertRaisesRegex(ArtifactError, 'symbolic link'):
            artifact.hash_set([root])
        with self.assertRaisesRegex(ArtifactError, 'symbolic link'):
            artifact.hash_set([root / 'link'])
        os.unlink(root / 'link')
        self.symlink(root / 'sub', root / 'dirlink')
        with self.assertRaisesRegex(ArtifactError, 'symbolic link'):
            artifact.hash_set([root])
        with self.assertRaisesRegex(ArtifactError, 'symbolic link'):
            artifact.hash_set([root / 'dirlink'])

    @unittest.skipUnless(hasattr(os, 'mkfifo'), 'no FIFOs here')
    def test_special_files_are_refused(self):
        root = self.tree()
        os.mkfifo(root / 'fifo')
        with self.assertRaisesRegex(ArtifactError, 'neither a regular file'):
            artifact.hash_set([root])
        with self.assertRaisesRegex(ArtifactError, 'neither a regular file'):
            artifact.hash_set([root / 'fifo'])

    @unittest.skipIf(sys.platform == 'win32', 'Windows keeps no such names')
    def test_unsafe_file_names_are_refused(self):
        for number, name in enumerate(('a\\b', 'a:b', 'trailing.', 'line\nbreak')):
            with self.subTest(name=name):
                root = self.tree(f'tree{number}', {'ok': b''})
                write(root / name, b'')
                with self.assertRaises(ArtifactError):
                    artifact.hash_set([root])


class ManifestTest(Case):
    def files(self):
        return artifact.hash_set([self.tree()])

    def test_text_round_trip(self):
        files = self.files()
        self.assertEqual(artifact.parse_manifest(files.manifest()), files)
        self.assertEqual(artifact.parse_manifest(files.manifest().replace('\n', '\r\n')), files)
        self.assertEqual(artifact.parse_manifest(''), artifact.FileSet({}))

    def test_json_round_trip(self):
        files = self.files()
        data = json.loads(files.to_json())
        self.assertEqual(data['format'], artifact.FORMAT)
        self.assertEqual(data['sha256'], files.digest)
        self.assertEqual(artifact.parse_manifest(files.to_json()), files)
        del data['sha256']
        self.assertEqual(artifact.parse_manifest(json.dumps(data)), files)

    def test_files_round_trip(self):
        files = self.files()
        for name in ('set.sha256', 'set.json', 'SET.JSON'):
            with self.subTest(name):
                artifact.write_manifest(files, self.dir / name)
                self.assertEqual(artifact.read_manifest(self.dir / name), files)
        self.assertEqual((self.dir / 'set.sha256').read_bytes(), files.manifest().encode())
        self.assertTrue((self.dir / 'set.json').read_text().startswith('{'))

    def test_malformed_text(self):
        line = f'{EMPTY}  a'
        for text in (f'{EMPTY} a\n', f'{EMPTY}\ta\n', f'{EMPTY[:-1]}  a\n', f'{EMPTY.upper()}  a\n',
                     f'{EMPTY} *a\n', f'{line}\n{line}\n', f'{EMPTY}  ../x\n', f'{EMPTY}  /abs\n',
                     f'{EMPTY}  a\\b\n', f'{EMPTY}  C:x\n', f'{EMPTY}  a/./b\n', f'{EMPTY}  a/\n',
                     f'{EMPTY}  a.\n', f'{EMPTY}  \n', 'garbage\n', f'{line}\n\x00\n'):
            with self.subTest(text=text), self.assertRaises(ArtifactError):
                artifact.parse_manifest(text)

    def test_malformed_json(self):
        good = {'format': artifact.FORMAT, 'files': {'a': EMPTY}}
        for change in ({'format': 'other'}, {'files': []}, {'files': {'../a': EMPTY}},
                       {'files': {'a': 'nope'}}, {'files': {'a': None}},
                       {'sha256': EMPTY}, {'sha256': None}):
            with self.subTest(change=change), self.assertRaises(ArtifactError):
                artifact.parse_manifest(json.dumps({**good, **change}))
        for text in ('{', '[1]', '{"files": {}}'):
            with self.subTest(text=text), self.assertRaises(ArtifactError):
                artifact.parse_manifest(text)

    def test_unreadable_manifest(self):
        with self.assertRaisesRegex(ArtifactError, 'cannot read'):
            artifact.read_manifest(self.dir / 'missing')
        write(self.dir / 'binary', b'\xff\xfe\x00')
        with self.assertRaisesRegex(ArtifactError, 'cannot read'):
            artifact.read_manifest(self.dir / 'binary')


class VerifyFileTest(Case):
    def test_match(self):
        path = write(self.dir / 'f', b'content')
        self.assertEqual(artifact.verify_file(path, sha(b'content')), sha(b'content'))
        self.assertEqual(artifact.verify_file(path, sha(b'content').upper()), sha(b'content'))

    def test_mismatch(self):
        path = write(self.dir / 'f', b'content')
        with self.assertRaisesRegex(ArtifactError, 'has SHA-256'):
            artifact.verify_file(path, sha(b'other'))

    def test_not_a_regular_file(self):
        path = write(self.dir / 'f', b'content')
        with self.assertRaisesRegex(ArtifactError, 'no such file'):
            artifact.verify_file(self.dir / 'missing', EMPTY)
        with self.assertRaisesRegex(ArtifactError, 'not a regular file'):
            artifact.verify_file(self.dir, EMPTY)
        self.symlink(path, self.dir / 'link')
        with self.assertRaisesRegex(ArtifactError, 'symbolic link'):
            artifact.verify_file(self.dir / 'link', sha(b'content'))

    def test_bad_expected_digest(self):
        path = write(self.dir / 'f', b'')
        for expected in ('', None, 'abc', EMPTY + 'f'):
            with self.subTest(expected=expected), self.assertRaises(ArtifactError):
                artifact.verify_file(path, expected)


class VerifySetTest(Case):
    def setUp(self):
        super().setUp()
        self.root = self.tree()
        self.files = artifact.hash_set([self.root])

    def check(self, *, expected=True, manifest=True):
        return artifact.verify_set(self.root, self.files.digest if expected else None,
                                   self.files if manifest else None)

    def test_exact_set(self):
        for expected, manifest in ((True, True), (True, False), (False, True)):
            with self.subTest(expected=expected, manifest=manifest):
                self.assertEqual(self.check(expected=expected, manifest=manifest), self.files)

    def test_nothing_to_check_against(self):
        with self.assertRaisesRegex(ArtifactError, 'nothing to check'):
            self.check(expected=False, manifest=False)

    def assertFails(self, pattern, both=True):
        cases = ((True, True), (True, False), (False, True)) if both else ((True, True),)
        for expected, manifest in cases:
            with self.subTest(expected=expected, manifest=manifest):
                with self.assertRaisesRegex(ArtifactError, pattern):
                    self.check(expected=expected, manifest=manifest)

    def test_missing_file(self):
        os.unlink(self.root / 'sub' / 'b.bin')
        self.assertFails(r'missing: sub/b.bin|holds the set')

    def test_extra_file(self):
        write(self.root / 'sub' / 'extra', b'')
        self.assertFails(r'not in the set: sub/extra|holds the set')

    def test_changed_content(self):
        write(self.root / 'a.txt', b'A')
        self.assertFails(r'other contents than the set\'s: a.txt|holds the set')

    def test_renamed_file(self):
        os.rename(self.root / 'a.txt', self.root / 'b.txt')
        self.assertFails(r'missing: a.txt; not in the set: b.txt|holds the set')

    def test_link_inside(self):
        self.symlink(self.root / 'a.txt', self.root / 'sub' / 'link')
        self.assertFails('symbolic link')

    def test_link_in_place_of_a_file(self):
        os.unlink(self.root / 'a.txt')
        write(self.dir / 'elsewhere', b'a')
        self.symlink(self.dir / 'elsewhere', self.root / 'a.txt')
        self.assertFails('symbolic link')

    def test_directory_itself_a_link(self):
        self.symlink(self.root, self.dir / 'link')
        with self.assertRaisesRegex(ArtifactError, 'not a directory'):
            artifact.verify_set(self.dir / 'link', self.files.digest)

    def test_not_a_directory(self):
        with self.assertRaisesRegex(ArtifactError, 'no such file'):
            artifact.verify_set(self.dir / 'missing', self.files.digest)
        with self.assertRaisesRegex(ArtifactError, 'not a directory'):
            artifact.verify_set(self.root / 'a.txt', self.files.digest)

    def test_manifest_of_another_set(self):
        other = artifact.FileSet({**self.files.digests, 'a.txt': EMPTY})
        with self.assertRaisesRegex(ArtifactError, 'the manifest is of the set'):
            artifact.verify_set(self.root, self.files.digest, other)
        # The files match neither, and the manifest alone says which file differs.
        with self.assertRaisesRegex(ArtifactError, 'a.txt'):
            artifact.verify_set(self.root, None, other)

    def test_bad_expected_digest(self):
        with self.assertRaisesRegex(ArtifactError, 'not a SHA-256'):
            artifact.verify_set(self.root, 'abc')

    def test_many_problems_are_limited(self):
        for number in range(30):
            write(self.root / f'extra{number:02}', b'')
        with self.assertRaisesRegex(ArtifactError, 'and 10 more'):
            self.check(expected=False)


class CommandTest(Case):
    def run_main(self, *argv, **environ):
        output = self.dir / 'output'
        environ.setdefault('GITHUB_OUTPUT', str(output))
        environ.setdefault('GITHUB_ACTIONS', None)
        with support.environment(**environ), support.captured() as (out, err):
            status = artifact.main([str(arg) for arg in argv])
        outputs = parse_file_command(output.read_text()) if output.exists() else {}
        if output.exists():
            output.unlink()
        return status, out.getvalue(), err.getvalue(), outputs

    def test_hash_file(self):
        path = write(self.dir / 'f.bin', b'data')
        status, out, err, outputs = self.run_main('hash', path, '--output', 'digest')
        self.assertEqual(status, 0)
        self.assertEqual(out, sha(b'data') + '\n')
        self.assertIn(f'{sha(b"data")}  f.bin', err)
        self.assertEqual(outputs, {'digest': sha(b'data')})

    def test_hash_set(self):
        root = self.tree()
        files = artifact.hash_set([root])
        manifest = self.dir / 'm.json'
        status, out, err, outputs = self.run_main('hash', root, '--output', 'set-digest',
                                                  '--manifest-file', manifest)
        self.assertEqual(status, 0)
        self.assertEqual(out.splitlines()[-1], files.digest)
        self.assertIn('set of 3 files', err)
        self.assertEqual(outputs, {'set-digest': files.digest})
        self.assertEqual(artifact.read_manifest(manifest), files)

    def test_hash_one_file_as_a_set(self):
        path = write(self.dir / 'f.bin', b'data')
        files = artifact.FileSet({'f.bin': sha(b'data')})
        status, out, _, _ = self.run_main('hash', '--set', path)
        self.assertEqual((status, out), (0, files.digest + '\n'))
        manifest = self.dir / 'm.sha256'
        status, out, _, _ = self.run_main('hash', path, '--manifest-file', manifest)
        self.assertEqual((status, out), (0, sha(b'data') + '\n'))
        self.assertEqual(manifest.read_text(), files.manifest())

    def test_hash_under_base(self):
        root = self.tree()
        status, out, _, _ = self.run_main('hash', root / 'a.txt', root / 'sub', '--base', root)
        self.assertEqual((status, out), (0, artifact.hash_set([root]).digest + '\n'))

    def test_hash_refuses_links_and_missing_files(self):
        status, out, err, outputs = self.run_main('hash', self.dir / 'missing', '--output', 'x')
        self.assertEqual((status, out, outputs), (1, '', {}))
        self.assertIn('no such file', out + err)
        root = self.tree()
        self.symlink(root / 'a.txt', root / 'link')
        status, out, _, outputs = self.run_main('hash', root, '--output', 'x')
        self.assertEqual((status, out, outputs), (1, '', {}))

    def test_bad_output_name(self):
        path = write(self.dir / 'f', b'')
        with support.captured(), self.assertRaises(SystemExit) as raised:
            artifact.main(['hash', str(path), '--output', 'bad name'])
        self.assertEqual(raised.exception.code, 2)

    def test_verify(self):
        path = write(self.dir / 'f', b'data')
        status, _, err, _ = self.run_main('verify', '--expected-sha256', sha(b'data'), path)
        self.assertEqual(status, 0)
        self.assertIn('verified', err)
        status, out, err, _ = self.run_main('verify', '--expected-sha256', EMPTY, path)
        self.assertEqual(status, 1)
        self.assertIn('SECURITY: artifact check failed', out + err)
        status, _, _, _ = self.run_main('verify', '--expected-sha256', 'abc', path)
        self.assertEqual(status, 1)

    def test_verify_set(self):
        root = self.tree()
        files = artifact.hash_set([root])
        manifest = self.dir / 'set.sha256'
        artifact.write_manifest(files, manifest)
        for args in (('--expected-sha256', files.digest), ('--manifest', manifest),
                     ('--expected-sha256', files.digest, '--manifest', manifest)):
            with self.subTest(args=args):
                status, _, err, _ = self.run_main('verify-set', '--dir', root, *args)
                self.assertEqual(status, 0)
                self.assertIn('verified, 3 files', err)
        write(root / 'extra', b'')
        for args in (('--expected-sha256', files.digest), ('--manifest', manifest)):
            with self.subTest(args=args):
                status, out, err, _ = self.run_main('verify-set', '--dir', root, *args)
                self.assertEqual(status, 1)
                self.assertIn('SECURITY: artifact check failed', out + err)
        status, _, _, _ = self.run_main('verify-set', '--dir', root)
        self.assertEqual(status, 1)
        status, _, _, _ = self.run_main('verify-set', '--dir', root, '--manifest',
                                        self.dir / 'missing')
        self.assertEqual(status, 1)

    def test_cli_entry(self):
        from zelium_ci import cli
        self.assertIn('artifact', cli.COMMANDS)


class GhApi:
    """gh api as a dict of the run's artifacts {id: name}; fail: how many calls fail first"""

    def __init__(self, artifacts, fail=0, missing=()):
        self.artifacts, self.fail, self.missing, self.calls = dict(artifacts), fail, missing, []

    def __call__(self, command, **kwargs):
        self.calls.append(command)
        if self.fail:
            self.fail -= 1
            return support.Completed(1, '', 'HTTP 502: Bad Gateway')
        if '-X' in command:
            artifact_id = int(command[-1].rsplit('/', 1)[1])
            if artifact_id in self.missing or artifact_id not in self.artifacts:
                return support.Completed(1, '', 'gh: Not Found (HTTP 404)')
            del self.artifacts[artifact_id]
            return support.Completed(0)
        # The API's name filter matches exactly; the list also has an odd line to skip.
        return support.Completed(0, ''.join(f'{i} {n}\n' for i, n in self.artifacts.items())
                                 + 'not-an-id x\n')


class DeleteTest(unittest.TestCase):
    REPO, RUN = 'zeliumhq/zelium-windows', 42

    def delete(self, api, names, attempts=4):
        warnings, sleeps, echoed = [], support.Sleeps(), []
        backoff = artifact.retry.Backoff(attempts=attempts, delay=1)
        failed = artifact.delete_artifacts(
            self.REPO, self.RUN, names, runner=api, backoff=backoff, sleep=sleeps,
            warn=lambda message, **kwargs: warnings.append(message), echo=echoed.append)
        return failed, warnings, sleeps, echoed

    def test_deletes_only_the_run_artifacts_of_those_names(self):
        api = GhApi({1: 'zelium-tree-x64', 2: 'zelium-tree-x64', 3: 'zelium-tree-x64-old',
                     4: 'docker-image-x64'})
        failed, warnings, sleeps, echoed = self.delete(api, ['zelium-tree-x64'])
        self.assertEqual((failed, warnings, sleeps), ([], [], []))
        self.assertEqual(api.artifacts, {3: 'zelium-tree-x64-old', 4: 'docker-image-x64'})
        self.assertIn('Deleted the artifact zelium-tree-x64 (2)', echoed)
        listing = api.calls[0]
        self.assertEqual(listing[:3], ['gh', 'api', '--paginate'])
        self.assertEqual(listing[3], f'repos/{self.REPO}/actions/runs/{self.RUN}/artifacts'
                                     '?name=zelium-tree-x64&per_page=100')
        self.assertEqual(api.calls[1], ['gh', 'api', '-X', 'DELETE', '--silent',
                                        f'repos/{self.REPO}/actions/artifacts/1'])

    def test_none_of_that_name_and_one_gone_already(self):
        api = GhApi({5: 'build-cache-arm64'}, missing=(5,))
        failed, warnings, _, echoed = self.delete(api, ['build-cache-arm64', 'docker-image-x'])
        self.assertEqual((failed, warnings), ([], []))
        self.assertIn('No artifact docker-image-x in run 42', echoed)

    def test_tries_again_and_never_fails_the_job(self):
        api = GhApi({1: 'a'}, fail=2)
        failed, warnings, sleeps, _ = self.delete(api, ['a'])
        self.assertEqual((failed, api.artifacts, sleeps), ([], {}, [1, 2]))
        self.assertEqual(len(warnings), 2)
        api = GhApi({1: 'a', 2: 'b'}, fail=3)
        failed, warnings, _, _ = self.delete(api, ['a', 'b'], attempts=3)
        self.assertEqual((failed, api.artifacts), (['a'], {1: 'a'}))
        self.assertIn('could not delete the artifact a', warnings[-1])

    def test_command(self):
        api = GhApi({7: 'zelium-tree-x64'})
        with support.environment(GITHUB_REPOSITORY=self.REPO, GITHUB_RUN_ID=str(self.RUN)), \
                support.captured() as (out, _):
            self.assertEqual(artifact.main(['delete', 'zelium-tree-x64'], runner=api), 0)
        self.assertEqual(api.artifacts, {})
        self.assertIn('Deleted the artifact zelium-tree-x64 (7)', out.getvalue())
        api = GhApi({1: 'a'}, fail=10)
        with support.environment(GITHUB_ACTIONS='true'), support.captured() as (out, _):
            self.assertEqual(artifact.main(['delete', 'a', '--repo', self.REPO, '--run-id', '1',
                                            '--attempts', '2'], runner=api, sleep=lambda _: 0),
                             0)
        self.assertIn('::warning title=Artifacts::could not delete the artifact a', out.getvalue())
        self.assertEqual(len(api.calls), 2)
        for argv in (['delete'], ['delete', 'a/b'], ['delete', 'a', '--repo', 'nope'],
                     ['delete', 'a', '--repo', self.REPO, '--run-id', 'x'],
                     ['delete', 'a', '--repo', self.REPO, '--run-id', '1', '--attempts', '0']):
            with self.subTest(argv=argv), support.captured(), \
                    self.assertRaises(SystemExit) as raised:
                artifact.main(argv, runner=api)
            self.assertEqual(raised.exception.code, 2)
        with support.environment(GITHUB_REPOSITORY=None, GITHUB_RUN_ID=None), \
                support.captured(), self.assertRaises(SystemExit):
            artifact.main(['delete', 'a'], runner=api)


if __name__ == '__main__':
    unittest.main()
