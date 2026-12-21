import datetime
import hashlib
import json
import unittest
from pathlib import Path

import support
from zelium_ci import attest, release
from zelium_ci.attest import Result, Verdict
from zelium_ci.retry import Backoff

REPO = 'zeliumhq/zelium-linux'
SHA = '1' * 40
OTHER = '2' * 40
TAG = '0.23.0.1-z2'


def ok(stdout=''):
    return support.Completed(0, stdout if isinstance(stdout, str) else json.dumps(stdout), '')


def failed(stderr, stdout=''):
    return support.Completed(1, stdout, stderr)


NOT_FOUND = failed('gh: Not Found (HTTP 404)')


class Quiet(unittest.TestCase):
    """What the release functions print goes nowhere"""

    def setUp(self):
        context = support.captured()
        context.__enter__()
        self.addCleanup(context.__exit__, None, None, None)


class Gh(release.Gh):
    """gh answered by a script of results, in order"""

    def __init__(self, *results):
        super().__init__(program=('gh',), runner=support.FakeRunner(*results),
                         sleep=support.Sleeps(), backoff=Backoff(attempts=3, delay=1))

    @property
    def calls(self):
        return [call[0][1:] for call in self.runner.calls]


def sha256(data):
    return hashlib.sha256(data).hexdigest()


class TagTest(Quiet):

    def test_release_tag(self):
        self.assertEqual(release.release_tag('linux', TAG), TAG)
        self.assertEqual(release.release_tag('windows', '0.23.0.1', 'abcdef12' + '0' * 32),
                         '0.23.0.1-abcdef12')
        self.assertEqual(release.release_tag('macos', '0.23.0.1', 'abcdef12' + '0' * 32),
                         '0.23.0.1-abcdef12')
        with self.assertRaises(release.ReleaseError):
            release.release_tag('macos', TAG, SHA)
        for args in (('linux', '0.23.0.1'), ('linux', '0.23.0.1-z2\n'),
                     ('windows', '0.23.0.1', 'abc'), ('windows', 'v1', SHA), ('solaris', TAG)):
            with self.assertRaises(release.ReleaseError):
                release.release_tag(*args)

    def test_tag_commit_peels_annotated_tags(self):
        gh = Gh(ok({'object': {'type': 'tag', 'sha': 'a' * 40}}),
                ok({'object': {'type': 'commit', 'sha': SHA}}))
        self.assertEqual(release.tag_commit(gh, REPO, TAG), SHA)
        self.assertIsNone(release.tag_commit(Gh(NOT_FOUND), REPO, TAG))
        with self.assertRaises(release.ReleaseError):
            release.tag_commit(Gh(failed('HTTP 502')), REPO, TAG)

    def test_make_tag(self):
        self.assertEqual(release.make_tag(Gh(NOT_FOUND, ok()), REPO, TAG, SHA), 'created')
        self.assertEqual(release.make_tag(
            Gh(ok({'object': {'type': 'commit', 'sha': SHA}})), REPO, TAG, SHA), 'existing')
        with self.assertRaisesRegex(release.Refusal, 'is on'):
            release.make_tag(Gh(ok({'object': {'type': 'commit', 'sha': OTHER}})), REPO, TAG, SHA)
        # A race: another attempt made it meanwhile.
        gh = Gh(NOT_FOUND, failed('Reference already exists (HTTP 422)'),
                ok({'object': {'type': 'commit', 'sha': SHA}}))
        self.assertEqual(release.make_tag(gh, REPO, TAG, SHA), 'existing')

    def test_403_says_how_and_is_not_retried(self):
        refused = failed('gh: Resource not accessible by integration (HTTP 403)',
                         '{"message": "Resource not accessible by integration"}')
        gh = Gh(NOT_FOUND, refused)
        with self.assertRaises(release.Refusal) as caught:
            gh.retrying(lambda: release.make_tag(gh, REPO, TAG, SHA, run_id=77), 'tagging')
        self.assertIn('refs/zelium-builds/77', str(caught.exception))
        self.assertIn(f'-f ref=refs/tags/{TAG} -f sha={SHA}', str(caught.exception))
        self.assertEqual(len(gh.calls), 2)
        self.assertEqual(gh.sleep, [])


class AnchorTest(Quiet):
    NOW = datetime.datetime(2026, 12, 20, tzinfo=datetime.timezone.utc)

    def test_create_and_clean_up(self):
        refs = 'refs/zelium-builds/50\nrefs/zelium-builds/60\nrefs/zelium-builds/70\n' \
               'refs/zelium-builds/100\nrefs/zelium-builds/x\n'
        gh = Gh(ok(),  # the ref
                ok(refs),
                ok('2026-11-01T00:00:00Z'), ok(),  # 50: old, deleted
                ok('2026-12-19T00:00:00Z'),  # 60: recent, kept
                NOT_FOUND, ok())  # 70: gone, deleted
        made, deleted = release.anchor_create(gh, REPO, 100, SHA, now=self.NOW,
                                              warn=lambda *a, **k: None)
        self.assertTrue(made)
        self.assertEqual(deleted, ['refs/zelium-builds/50', 'refs/zelium-builds/70'])
        self.assertEqual(gh.calls[0], ['api', '-X', 'POST', f'repos/{REPO}/git/refs', '-f',
                                       'ref=refs/zelium-builds/100', '-f', f'sha={SHA}',
                                       '--silent'])

    def test_create_never_fails(self):
        warnings = []
        gh = Gh(failed('HTTP 500'), failed('HTTP 500'), failed('HTTP 500'), failed('HTTP 500'),
                failed('HTTP 500'), failed('HTTP 500'), failed('HTTP 500'))
        made, deleted = release.anchor_create(gh, REPO, 100, SHA, now=self.NOW,
                                              warn=lambda message, **_: warnings.append(message))
        self.assertFalse(made)
        self.assertEqual(deleted, [])
        self.assertTrue(any('by hand' in w for w in warnings))

    def test_create_takes_a_ref_already_there(self):
        gh = Gh(failed('Reference already exists (HTTP 422)'), ok(SHA), ok(''))
        made, _ = release.anchor_create(gh, REPO, 100, SHA, now=self.NOW)
        self.assertTrue(made)

    def test_delete(self):
        gh = Gh(ok(), ok())
        self.assertTrue(release.anchor_delete(gh, REPO, 100))
        self.assertEqual(gh.calls[1], ['api', '-X', 'DELETE',
                                       f'repos/{REPO}/git/refs/zelium-builds/100', '--silent'])
        self.assertFalse(release.anchor_delete(Gh(NOT_FOUND), REPO, 100))


def passed(path, policy):
    return Result(Verdict.VERIFIED, 'ok')


class VerifyPackagesTest(Quiet):

    def linux_dir(self, d, signed=False, arches=('x86_64',)):
        for arch in arches:
            stem = f'zelium-{TAG}-{arch}'
            deb = release.DEB_ARCH[arch]
            names = [f'{stem}.AppImage', f'{stem}.AppImage.zsync', f'{stem}_linux.tar.xz',
                     f'zelium-bin_0.23.0.1-2_{deb}.deb']
            if signed:
                names.append(f'{stem}_linux.tar.xz.asc')
            for name in names:
                (d / name).write_bytes(name.encode())
        return d

    def windows_dir(self, d, tag='0.23.0.1-abcdef12', arch='x64'):
        stem = f'zelium_{tag}_{arch}'
        digests = {}
        for name in (f'{stem}-installer.exe', f'{stem}-mini-installer.exe', f'{stem}-windows.zip'):
            (d / name).write_bytes(name.encode())
            digests[name] = sha256(name.encode())
        (d / f'SHA256SUMS-{arch}.txt').write_text(release.format_sums(digests))
        return digests

    def producer(self, d):
        return {p.name: sha256(p.read_bytes()) for p in d.iterdir()
                if not p.name.endswith(('.asc', '.txt'))}

    def test_linux_exact_set(self):
        with support.temporary_dir() as d:
            self.linux_dir(d, signed=True, arches=('x86_64', 'arm64'))
            expected = release.expected_files('linux', TAG, ['x86_64', 'arm64'], signed=True)
            result = release.verify_packages(d, expected, producer_sums=self.producer(d),
                                             policy=attest.Policy(REPO, signer_workflow='build-parts.yml'), verify=passed,
                                             echo=lambda *_: None)
            self.assertEqual(len(result.packages), 8)
            self.assertEqual(result.digest, sha256(result.sums_text.encode()))
            self.assertEqual(release.parse_sums(result.sums_text), result.packages)
            # Unsigned: the .asc files are unexpected.
            with self.assertRaisesRegex(release.ReleaseError, 'unexpected'):
                release.verify_packages(d, release.expected_files(
                    'linux', TAG, ['x86_64', 'arm64']), echo=lambda *_: None)
            (d / f'zelium-{TAG}-arm64.AppImage').unlink()
            with self.assertRaisesRegex(release.ReleaseError, 'missing'):
                release.verify_packages(d, expected, echo=lambda *_: None)

    def test_linux_one_deb_per_arch(self):
        with support.temporary_dir() as d:
            self.linux_dir(d)
            (d / 'zelium-bin_0.23.0.1-3_amd64.deb').write_bytes(b'x')
            with self.assertRaisesRegex(release.ReleaseError, 'exactly one'):
                release.verify_packages(d, release.expected_files('linux', TAG, ['x86_64']),
                                        echo=lambda *_: None)

    def test_windows_sums_must_list_exactly_the_packages(self):
        with support.temporary_dir() as d:
            digests = self.windows_dir(d)
            expected = release.expected_files('windows', '0.23.0.1-abcdef12', ['x64'])
            self.assertEqual(release.verify_packages(d, expected, echo=lambda *_: None).packages,
                             digests)
            sums = d / 'SHA256SUMS-x64.txt'
            sums.write_text(sums.read_text().splitlines(True)[0])
            with self.assertRaisesRegex(release.ReleaseError, 'does not list exactly'):
                release.verify_packages(d, expected, echo=lambda *_: None)

    def test_a_swapped_package_fails_even_with_its_checksums_rewritten(self):
        with support.temporary_dir() as d:
            digests = self.windows_dir(d)
            name = next(iter(digests))
            (d / name).write_bytes(b'swapped')
            new = dict(digests, **{name: sha256(b'swapped')})
            (d / 'SHA256SUMS-x64.txt').write_text(release.format_sums(new))
            expected = release.expected_files('windows', '0.23.0.1-abcdef12', ['x64'])
            with self.assertRaisesRegex(release.ReleaseError, 'not the file its producer'):
                release.verify_packages(d, expected, producer_sums=digests, echo=lambda *_: None)

    def test_attestation_and_file_checks(self):
        with support.temporary_dir() as d:
            self.windows_dir(d)
            expected = release.expected_files('windows', '0.23.0.1-abcdef12', ['x64'])
            seen = []

            def rejected(path, policy):
                seen.append((Path(path).name, policy))
                return Result(Verdict.REJECTED, 'no attestations found')

            policy = attest.Policy(REPO, signer_workflow='build-parts.yml')
            with self.assertRaisesRegex(release.ReleaseError, 'rejected'):
                release.verify_packages(d, expected, policy=policy, verify=rejected,
                                        echo=lambda *_: None)
            self.assertIs(seen[0][1], policy)
            name = next(p for p in d.iterdir() if p.suffix == '.zip')
            name.write_bytes(b'')
            with self.assertRaisesRegex(release.ReleaseError, 'empty'):
                release.verify_packages(d, expected, echo=lambda *_: None)
            name.unlink()
            name.symlink_to(d / 'SHA256SUMS-x64.txt')
            with self.assertRaisesRegex(release.ReleaseError, 'regular file'):
                release.verify_packages(d, expected, echo=lambda *_: None)

    def macos_dir(self, d, tag='0.23.0.1-abcdef12', arches=('arm64', 'x64'), signed=False):
        digests = {}
        for arch in arches:
            name = f'zelium_{tag}_{arch}-macos.dmg'
            (d / name).write_bytes(name.encode())
            digests[name] = sha256(name.encode())
            (d / f'SHA256SUMS-{arch}.txt').write_text(release.format_sums({name: digests[name]}))
            if signed:
                (d / f'{name}.asc').write_text('-----BEGIN PGP SIGNATURE-----\n')
        return digests

    def test_macos_one_disk_image_per_arch(self):
        tag = '0.23.0.1-abcdef12'
        self.assertEqual(release.ARCHES['macos'], ('arm64', 'x64'))
        expected = release.expected_files('macos', tag, ['arm64', 'x64'], signed=True)
        self.assertEqual([(e.arch, e.packages, e.signatures, e.sums) for e in expected], [
            ('arm64', (f'zelium_{tag}_arm64-macos.dmg',),
             (f'zelium_{tag}_arm64-macos.dmg.asc',), 'SHA256SUMS-arm64.txt'),
            ('x64', (f'zelium_{tag}_x64-macos.dmg',), (f'zelium_{tag}_x64-macos.dmg.asc',),
             'SHA256SUMS-x64.txt')])
        with self.assertRaises(release.ReleaseError):
            release.expected_files('macos', tag, ['x86_64'])
        with support.temporary_dir() as d:
            digests = self.macos_dir(d, signed=True)
            result = release.verify_packages(d, expected, producer_sums=digests,
                                             echo=lambda *_: None)
            self.assertEqual(result.packages, digests)
            # Unsigned: the .asc files are unexpected; a second image of an arch, too.
            with self.assertRaisesRegex(release.ReleaseError, 'unexpected'):
                release.verify_packages(d, release.expected_files('macos', tag, ['arm64', 'x64']),
                                        echo=lambda *_: None)
            # A swapped image fails even with its checksums rewritten.
            (d / f'zelium_{tag}_arm64-macos.dmg').write_bytes(b'swapped')
            (d / 'SHA256SUMS-arm64.txt').write_text(release.format_sums(
                {f'zelium_{tag}_arm64-macos.dmg': sha256(b'swapped')}))
            with self.assertRaisesRegex(release.ReleaseError, 'not the file its producer'):
                release.verify_packages(d, expected, producer_sums=digests, echo=lambda *_: None)
        with support.temporary_dir() as d:
            self.macos_dir(d, arches=('arm64',))
            (d / f'zelium_{tag}_arm64-macos.zip').write_bytes(b'x')
            with self.assertRaisesRegex(release.ReleaseError, 'unexpected'):
                release.verify_packages(d, release.expected_files('macos', tag, ['arm64']),
                                        echo=lambda *_: None)

    def test_macos_cli(self):
        with support.temporary_dir() as d:
            digests = self.macos_dir(d, arches=('x64',))
            sums = d.parent / f'{d.name}-producer.txt'
            sums.write_text(release.format_sums(digests))
            seen = []

            def verify(path, policy, **kwargs):
                seen.append(policy)
                return Result(Verdict.VERIFIED, 'ok')

            argv = ['verify-packages', '--platform', 'macos', '--dir', str(d), '--tag',
                    '0.23.0.1-abcdef12', '--arch', 'x64', '--producer-sums', str(sums),
                    '--repo', 'zeliumhq/zelium-macos', '--signer-workflow', 'build-parts.yml',
                    '--ref', 'refs/heads/main', '--source-digest', SHA, '--run-id', '123',
                    '--run-attempt', '1']
            with support.captured() as (out, _), support.environment(GITHUB_OUTPUT=None):
                self.assertEqual(release.main(argv, verify=verify), 0)
            self.assertEqual(seen[0].cert_identity, 'https://github.com/zeliumhq/zelium-macos/'
                             '.github/workflows/build-parts.yml@refs/heads/main')
            self.assertEqual(release.parse_sums(out.getvalue()), digests)

    def test_parse_sums(self):
        digest = 'a' * 64
        self.assertEqual(release.parse_sums(f'{digest}  x.zip\r\n{digest} *y.zip\n\n'),
                         {'x.zip': digest, 'y.zip': digest})
        for bad in (f'{digest} x', f'{digest}  a/b', 'nope  x', f'{digest}  x\n{"b" * 64}  x'):
            with self.assertRaises(release.ReleaseError):
                release.parse_sums(bad)

    def test_cli_binds_the_exact_signer_and_run(self):
        with support.temporary_dir() as d:
            digests = self.windows_dir(d)
            sums = d.parent / f'{d.name}-producer.txt'
            sums.write_text(release.format_sums(digests))
            seen = []

            def verify(path, policy, **kwargs):
                seen.append((policy, kwargs))
                return Result(Verdict.VERIFIED, 'ok')

            argv = ['verify-packages', '--platform', 'windows', '--dir', str(d), '--tag',
                    '0.23.0.1-abcdef12', '--arch', 'x64', '--producer-sums', str(sums),
                    '--repo', 'zeliumhq/zelium-windows', '--signer-workflow', 'build-steps.yml',
                    '--ref', 'refs/heads/main', '--source-digest', SHA, '--run-id', '123',
                    '--run-attempt', '2']
            with support.captured() as (out, _), support.environment(GITHUB_OUTPUT=None):
                self.assertEqual(release.main(argv, verify=verify), 0)
            policy = seen[0][0]
            self.assertEqual(policy.cert_identity, 'https://github.com/zeliumhq/zelium-windows/'
                             '.github/workflows/build-steps.yml@refs/heads/main')
            self.assertTrue(policy.deny_self_hosted_runners)
            self.assertEqual(policy.source_digest, SHA)
            self.assertEqual(policy.run_invocation_uri, 'https://github.com/zeliumhq/'
                             'zelium-windows/actions/runs/123/attempts/2')
            self.assertEqual(release.parse_sums(out.getvalue()), digests)
            # A dry run checks the files alone; without it every part of the signer is needed.
            with support.captured(), support.environment(GITHUB_OUTPUT=None):
                self.assertEqual(release.main(argv[:9] + ['--no-attestations'],
                                              verify=verify), 0)
                with self.assertRaises(SystemExit):
                    release.main(argv[:9] + ['--repo', 'o/r', '--ref', 'refs/heads/main'],
                                 verify=verify)
            (d / 'extra.txt').write_text('x')
            with support.captured(), support.environment(GITHUB_OUTPUT=None):
                self.assertEqual(release.main(argv[:9] + ['--no-attestations'],
                                              verify=verify), 1)


class PublishTest(Quiet):

    def files(self, d, *names):
        paths = []
        for name in names:
            (d / name).write_bytes(name.encode())
            paths.append(d / name)
        return paths

    def test_new_release(self):
        with support.temporary_dir() as d:
            files = self.files(d, 'a.zip', 'b.exe')
            gh = Gh(failed('release not found'),  # no release yet
                    NOT_FOUND, ok(),  # tag
                    failed('release not found'), ok())  # create
            with support.environment(GITHUB_OUTPUT=None):
                names = release.publish(gh, REPO, TAG, files, target=SHA, notes_file='n.md')
            self.assertEqual(names, ['a.zip', 'b.exe'])
            create = gh.calls[-1]
            self.assertEqual(create[:5], ['release', 'create', TAG, '-R', REPO])
            self.assertIn('--verify-tag', create)
            self.assertIn('--prerelease', create)
            self.assertEqual(create[-2:], [str(files[0]), str(files[1])])

    def test_existing_release_policies(self):
        info = ok({'isPrerelease': True, 'assets': []})
        with support.temporary_dir() as d:
            files = self.files(d, 'a.zip')
            with self.assertRaisesRegex(release.ReleaseError, 'exists already'):
                release.publish(Gh(info), REPO, TAG, files, target=SHA)
            final = ok({'isPrerelease': False, 'assets': []})
            with self.assertRaisesRegex(release.ReleaseError, 'not a pre-release'):
                release.publish(Gh(final), REPO, TAG, files, target=SHA,
                                existing='reuse-prerelease')

    def test_reuse_uploads_with_clobber_and_prunes_by_prefix(self):
        assets = [{'name': n} for n in ('zelium-dev-windows-x64.zip', 'zelium-dev-windows-old.zip',
                                        'zelium-dev-linux-x86_64.AppImage', 'a.zip')]
        info = ok({'isPrerelease': True, 'assets': assets})
        with support.temporary_dir() as d:
            files = self.files(d, 'zelium-dev-windows-x64.zip')
            gh = Gh(info, info, ok(), info, ok())
            with support.captured(), support.environment(GITHUB_OUTPUT=None):
                release.publish(gh, REPO, 'dev', files, create_tag=False, existing='reuse',
                                prune_prefix='zelium-dev-windows-')
            self.assertEqual(gh.calls[2][:6], ['release', 'upload', 'dev', '-R', REPO,
                                               '--clobber'])
            self.assertEqual(gh.calls[4], ['release', 'delete-asset', 'dev',
                                           'zelium-dev-windows-old.zip', '-R', REPO, '--yes'])
            self.assertEqual(len(gh.calls), 5)

    def test_refuses_bad_input(self):
        with support.temporary_dir() as d:
            with self.assertRaises(release.ReleaseError):
                release.publish(Gh(ok()), REPO, TAG, [d / 'missing'], target=SHA)
            files = self.files(d, 'a.zip')
            with self.assertRaises(release.ReleaseError):
                release.publish(Gh(ok()), REPO, TAG, files + files, target=SHA)
            with self.assertRaisesRegex(release.Refusal, 'commit'):
                release.publish(Gh(failed('release not found')), REPO, TAG, files, target=None)
            with self.assertRaises(release.ReleaseError):
                release.publish(Gh(ok()), REPO, TAG, files, target=SHA, existing='replace')


class DevAssetsAndNotesTest(Quiet):

    def test_dev_assets(self):
        with support.temporary_dir() as d:
            src, out = d / 'in', d / 'out'
            src.mkdir()
            for name in ('zelium_0.23.0.1-abcdef12_x64-installer.exe',
                         'zelium_0.23.0.1-abcdef12_x64-mini-installer.exe',
                         'zelium_0.23.0.1-abcdef12_x64-windows.zip', 'SHA256SUMS-x64.txt'):
                (src / name).write_bytes(name.encode())
            names = release.dev_assets('windows', src, out)
            self.assertEqual(names, ['zelium-dev-windows-x64-installer.exe',
                                     'zelium-dev-windows-x64.zip',
                                     'zelium-dev-windows-SHA256SUMS.txt'])
            sums = release.parse_sums((out / names[-1]).read_text())
            self.assertEqual(sorted(sums), names[:2])
            with self.assertRaises(release.ReleaseError):
                release.dev_assets('windows', d / 'out', d / 'again')

    def test_macos_dev_assets(self):
        with support.temporary_dir() as d:
            src, out = d / 'in', d / 'out'
            src.mkdir()
            for name in ('zelium_0.23.0.1-abcdef12_arm64-macos.dmg',
                         'zelium_0.23.0.1-abcdef12_x64-macos.dmg', 'SHA256SUMS-x64.txt',
                         'zelium_0.23.0.1-abcdef12_x64-macos.dmg.asc'):
                (src / name).write_bytes(name.encode())
            names = release.dev_assets('macos', src, out)
            self.assertEqual(names, ['zelium-dev-macos-arm64.dmg', 'zelium-dev-macos-x64.dmg',
                                     'zelium-dev-macos-SHA256SUMS.txt'])
            self.assertEqual((out / names[0]).read_bytes(),
                             b'zelium_0.23.0.1-abcdef12_arm64-macos.dmg')
            self.assertEqual(sorted(release.parse_sums((out / names[-1]).read_text())),
                             names[:2])

    def test_notes_name_the_exact_signer(self):
        text = release.notes(repo=REPO, ref='refs/tags/' + TAG, sha=SHA, signer='build-parts.yml',
                             example='zelium-x.AppImage', run_url='https://example.invalid/run')
        self.assertIn(f'--cert-identity https://github.com/{REPO}/.github/workflows/'
                      f'build-parts.yml@refs/tags/{TAG}', text)
        self.assertIn(f'--source-digest {SHA}', text)
        self.assertIn('--deny-self-hosted-runners', text)


if __name__ == '__main__':
    unittest.main()
