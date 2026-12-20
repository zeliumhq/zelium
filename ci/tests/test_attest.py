import hashlib
import json
import os
import subprocess
import unittest

import support
from zelium_ci import attest
from zelium_ci.attest import Policy, Verdict
from zelium_ci.retry import Backoff

REPO = 'zeliumhq/zelium-linux'
IDENTITY = f'https://github.com/{REPO}/.github/workflows/build-parts.yml@refs/heads/main'
RUN = f'https://github.com/{REPO}/actions/runs/123456789'


def certificate(run=RUN + '/attempts/1', **fields):
    cert = {
        'subjectAlternativeName': IDENTITY,
        'issuer': 'https://token.actions.githubusercontent.com',
        'runnerEnvironment': 'github-hosted',
        'sourceRepositoryRef': 'refs/heads/main',
        'runInvocationURI': run,
    }
    cert.update(fields)
    return {'attestation': {}, 'verificationResult': {
        'mediaType': 'application/vnd.dev.sigstore.verificationresult+json;version=0.1',
        'signature': {'certificate': cert}, 'statement': {}}}


def ok(*certs):
    return support.Completed(0, json.dumps(list(certs) or [certificate()]), '')


def failed(stderr, code=1):
    return support.Completed(code, '', stderr)


class ClassifyTest(unittest.TestCase):
    # gh's words, as gh 2.x prints them (the Linux and Windows helpers' patterns, and more).
    REJECTED = [
        'Error: no attestations found',
        'Error: HTTP 404: Not Found (https://api.github.com/repos/o/r/attestations/sha256:ab)',
        'Error: verifying with issuer "sigstore.dev"',
        '✗ Verification failed',
        'sigstore verification failed: ...',
        'policy verification failed: certificate identity mismatch',
        'Error: expected SourceRepositoryRef to be refs/heads/main, got refs/heads/dev',
        'Error: expected RunnerEnvironment to be github-hosted, got self-hosted',
    ]
    UNCHECKED = [
        'Error: HTTP 502: Bad Gateway (https://api.github.com/...)',
        'Error: HTTP 503: Service Unavailable',
        'Error: HTTP 403: API rate limit exceeded for installation',
        'Error: HTTP 401: Bad credentials',
        'Get "https://api.github.com/...": dial tcp: lookup api.github.com: no such host',
        'failed to fetch trusted root: context deadline exceeded',
        'read tcp: read: connection reset by peer',
        '',
    ]

    def test_exit_zero_is_verified_whatever_it_prints(self):
        self.assertIs(attest.classify(0, ''), Verdict.VERIFIED)
        self.assertIs(attest.classify(0, 'no attestations found'), Verdict.VERIFIED)

    def test_rejections(self):
        for output in self.REJECTED:
            self.assertIs(attest.classify(1, output), Verdict.REJECTED, output)

    def test_unknowns(self):
        for output in self.UNCHECKED:
            self.assertIs(attest.classify(1, output), Verdict.UNCHECKED, output)

    def test_case_insensitive(self):
        self.assertIs(attest.classify(1, 'NO ATTESTATIONS FOUND'), Verdict.REJECTED)

    def test_verdicts(self):
        self.assertEqual([str(v) for v in Verdict], ['verified', 'rejected', 'unchecked'])
        self.assertEqual(f'{Verdict.REJECTED}', 'rejected')
        self.assertEqual([v.exit_code for v in Verdict], [0, 1, 2])
        self.assertEqual(Verdict('unchecked'), Verdict.UNCHECKED)


class PolicyTest(unittest.TestCase):
    def test_exactly_one_signer(self):
        with self.assertRaises(ValueError):
            Policy(REPO)
        with self.assertRaises(ValueError):
            Policy(REPO, cert_identity=IDENTITY, signer_workflow=f'{REPO}/.github/workflows/x')
        Policy(REPO, signer_workflow=f'{REPO}/.github/workflows/build-parts.yml')

    def test_repo_and_digests(self):
        for repo in ('', 'zelium', 'a/b/c', 'a b/c'):
            with self.assertRaises(ValueError, msg=repo):
                Policy(repo, cert_identity=IDENTITY)
        with self.assertRaises(ValueError):
            Policy(REPO, cert_identity=IDENTITY, revoked_digests={'abc'})
        policy = Policy(REPO, cert_identity=IDENTITY, revoked_digests={'A' * 64})
        self.assertEqual(policy.revoked_digests, frozenset({'a' * 64}))

    def test_identities(self):
        self.assertEqual(attest.workflow_identity(REPO, 'build-parts.yml'), IDENTITY)
        self.assertEqual(
            attest.workflow_identity('zeliumhq/zelium-windows', 'build-steps.yml', 'refs/heads/x'),
            'https://github.com/zeliumhq/zelium-windows/.github/workflows/build-steps.yml'
            '@refs/heads/x')
        with self.assertRaises(ValueError):
            attest.workflow_identity(REPO, '.github/workflows/build-parts.yml')
        self.assertEqual(attest.run_invocation_uri(REPO, 123456789), RUN)
        self.assertEqual(attest.run_invocation_uri(REPO, '123456789', 2), RUN + '/attempts/2')

    def test_gh_arguments(self):
        policy = Policy(REPO, cert_identity=IDENTITY)
        self.assertEqual(attest.gh_arguments('ac.zst', policy), [
            'attestation', 'verify', 'ac.zst', '--repo', REPO, '--cert-identity', IDENTITY,
            '--source-ref', 'refs/heads/main', '--deny-self-hosted-runners', '--format', 'json'])
        self.assertEqual(attest.gh_arguments('--help', policy)[2],
                         os.path.join('.', '--help'))
        policy = Policy(REPO, signer_workflow='w', source_ref=None, source_digest='d' * 40,
                        predicate_type='https://slsa.dev/provenance/v1',
                        deny_self_hosted_runners=False)
        self.assertEqual(attest.gh_arguments('f', policy), [
            'attestation', 'verify', 'f', '--repo', REPO, '--signer-workflow', 'w',
            '--source-digest', 'd' * 40, '--predicate-type', 'https://slsa.dev/provenance/v1',
            '--format', 'json'])


class RunMatchTest(unittest.TestCase):
    def test_truth_table(self):
        cases = [
            (RUN + '/attempts/1', RUN, True),
            (RUN + '/attempts/3', RUN, True),
            (RUN, RUN, True),
            (RUN + '/attempts/1', RUN + '/attempts/1', True),
            (RUN + '/attempts/2', RUN + '/attempts/1', False),
            (RUN + '0/attempts/1', RUN, False),       # run 1234567890, not 123456789
            (RUN.replace('zelium-linux', 'zelium-windows') + '/attempts/1', RUN, False),
            (RUN + '/', RUN, True),
            ('', RUN, False),
            (None, RUN, False),
            (RUN, '', False),
        ]
        for actual, expected, want in cases:
            self.assertEqual(attest.run_matches(actual, expected), want, (actual, expected))

    def test_certificates(self):
        self.assertEqual(attest.certificates([certificate(), {'x': 1}, 'junk'])[0]['issuer'],
                         'https://token.actions.githubusercontent.com')
        self.assertEqual(attest.certificates({'not': 'a list'}), [])


class VerifyTest(unittest.TestCase):
    def setUp(self):
        self.dir = support.temporary_dir()
        path = self.dir.__enter__()
        self.addCleanup(self.dir.__exit__, None, None, None)
        self.file = path / 'ac.zst'
        self.file.write_bytes(b'manifest bytes')
        self.digest = hashlib.sha256(b'manifest bytes').hexdigest()
        self.sleeps = support.Sleeps()
        self.echoed = []
        self.warnings = []

    def verify(self, runner, policy=None, **kwargs):
        policy = policy or Policy(REPO, cert_identity=IDENTITY)
        kwargs.setdefault('backoff', Backoff(attempts=4, delay=5))
        return attest.verify(self.file, policy, runner=runner, sleep=self.sleeps,
                             echo=self.echoed.append, warn=self.warnings.append, **kwargs)

    def test_verified(self):
        runner = support.FakeRunner(ok())
        result = self.verify(runner)
        self.assertIs(result.verdict, Verdict.VERIFIED)
        self.assertTrue(result)
        self.assertEqual(result.attempts, 1)
        self.assertEqual(result.reason, '1 attestation verified')
        command, kwargs = runner.calls[0]
        self.assertEqual(command[:4], ['gh', 'attestation', 'verify', str(self.file)])
        self.assertIn('--cert-identity', command)
        self.assertTrue(kwargs['capture_output'])
        self.assertEqual(self.sleeps, [])
        self.assertTrue(self.echoed[0].startswith('gh attestation verify ac.zst --repo '))

    def test_rejected_is_not_retried(self):
        runner = support.FakeRunner(failed('\nError: verifying with issuer "sigstore.dev"\n'))
        result = self.verify(runner)
        self.assertIs(result.verdict, Verdict.REJECTED)
        self.assertFalse(result)
        self.assertEqual(len(runner.calls), 1)
        self.assertEqual(result.reason, 'Error: verifying with issuer "sigstore.dev"')

    def test_source_ref_mismatch_is_rejected(self):
        runner = support.FakeRunner(failed(
            'Error: expected SourceRepositoryRef to be refs/heads/main, got refs/heads/x'))
        self.assertIs(self.verify(runner).verdict, Verdict.REJECTED)
        self.assertEqual(len(runner.calls), 1)

    def test_unchecked_after_every_attempt(self):
        runner = support.FakeRunner(failed('Error: HTTP 502: Bad Gateway'))
        result = self.verify(runner)
        self.assertIs(result.verdict, Verdict.UNCHECKED)
        self.assertEqual(len(runner.calls), 4)
        self.assertEqual(self.sleeps, [5, 10, 20])
        self.assertEqual(result.reason, 'Error: HTTP 502: Bad Gateway')
        self.assertEqual(len(self.warnings), 3)

    def test_transient_then_verified(self):
        runner = support.FakeRunner(failed('Error: HTTP 503'), failed('dial tcp: timeout'), ok())
        result = self.verify(runner)
        self.assertIs(result.verdict, Verdict.VERIFIED)
        self.assertEqual(result.attempts, 3)

    def test_transient_then_rejected(self):
        runner = support.FakeRunner(failed('Error: HTTP 503'), failed('no attestations found'))
        self.assertIs(self.verify(runner).verdict, Verdict.REJECTED)
        self.assertEqual(self.sleeps, [5])

    def test_timeout_is_unchecked(self):
        runner = support.FakeRunner(subprocess.TimeoutExpired('gh', 1))
        result = self.verify(runner, backoff=Backoff(attempts=2, delay=1))
        self.assertIs(result.verdict, Verdict.UNCHECKED)
        self.assertIn('took over', result.reason)

    def test_no_gh_is_unchecked_at_once(self):
        runner = support.FakeRunner(FileNotFoundError('gh'))
        result = self.verify(runner)
        self.assertIs(result.verdict, Verdict.UNCHECKED)
        self.assertEqual(len(runner.calls), 1)
        self.assertIn('gh cannot run', result.reason)

    def test_missing_file_is_an_error(self):
        with self.assertRaises(FileNotFoundError):
            attest.verify(self.file.with_name('missing'), Policy(REPO, cert_identity=IDENTITY),
                          runner=support.FakeRunner(ok()))

    def test_gh_prefix(self):
        runner = support.FakeRunner(ok())
        self.verify(runner, gh=('python', 'fake-gh.py'))
        self.assertEqual(runner.calls[0][0][:3], ['python', 'fake-gh.py', 'attestation'])

    # The workflow run binding: runInvocationURI.
    def test_run_binding_accepts_the_run(self):
        policy = Policy(REPO, cert_identity=IDENTITY, run_invocation_uri=RUN)
        self.assertIs(self.verify(support.FakeRunner(ok()), policy).verdict, Verdict.VERIFIED)

    def test_run_binding_rejects_another_run(self):
        policy = Policy(REPO, cert_identity=IDENTITY,
                        run_invocation_uri=f'https://github.com/{REPO}/actions/runs/999')
        runner = support.FakeRunner(ok())
        result = self.verify(runner, policy)
        self.assertIs(result.verdict, Verdict.REJECTED)
        self.assertIn('no attestation from the run', result.reason)
        self.assertIn(RUN, result.reason)
        self.assertEqual(len(runner.calls), 1)

    def test_run_binding_any_of_several_attestations(self):
        other = certificate(run=f'https://github.com/{REPO}/actions/runs/1/attempts/1')
        policy = Policy(REPO, cert_identity=IDENTITY, run_invocation_uri=RUN)
        self.assertIs(self.verify(support.FakeRunner(ok(other, certificate())), policy).verdict,
                      Verdict.VERIFIED)

    def test_run_binding_specific_attempt(self):
        policy = Policy(REPO, cert_identity=IDENTITY, run_invocation_uri=RUN + '/attempts/2')
        self.assertIs(self.verify(support.FakeRunner(ok()), policy).verdict, Verdict.REJECTED)

    def test_run_binding_without_json_is_never_verified(self):
        policy = Policy(REPO, cert_identity=IDENTITY, run_invocation_uri=RUN)
        for stdout in ('', 'not json', '[]'):
            runner = support.FakeRunner(support.Completed(0, stdout, ''))
            result = self.verify(runner, policy, backoff=Backoff(attempts=2, delay=0))
            self.assertIs(result.verdict, Verdict.UNCHECKED, stdout)
            self.assertEqual(len(runner.calls), 2)

    def test_run_binding_without_run_uri_in_certificate(self):
        policy = Policy(REPO, cert_identity=IDENTITY, run_invocation_uri=RUN)
        result = self.verify(support.FakeRunner(ok(certificate(run=None))), policy)
        self.assertIs(result.verdict, Verdict.REJECTED)

    # The revocation hooks.
    def test_revoked_digest_is_rejected_without_asking(self):
        policy = Policy(REPO, cert_identity=IDENTITY, revoked_digests={self.digest})
        runner = support.FakeRunner(ok())
        result = self.verify(runner, policy)
        self.assertIs(result.verdict, Verdict.REJECTED)
        self.assertEqual(runner.calls, [])
        self.assertIn('revoked', result.reason)

    def test_other_revoked_digest_is_fine(self):
        policy = Policy(REPO, cert_identity=IDENTITY, revoked_digests={'0' * 64})
        self.assertIs(self.verify(support.FakeRunner(ok()), policy).verdict, Verdict.VERIFIED)

    def test_min_epoch(self):
        policy = Policy(REPO, cert_identity=IDENTITY, min_epoch=2)
        for epoch, want in ((None, Verdict.REJECTED), (1, Verdict.REJECTED),
                            (2, Verdict.VERIFIED), (3, Verdict.VERIFIED)):
            result = self.verify(support.FakeRunner(ok()), policy, epoch=epoch)
            self.assertIs(result.verdict, want, epoch)
        result = self.verify(support.FakeRunner(ok()), Policy(REPO, cert_identity=IDENTITY))
        self.assertIs(result.verdict, Verdict.VERIFIED)

    def test_min_epoch_zero_turns_nothing_down(self):
        # A slot without an epoch counts as epoch 0: min_epoch 0 is the same as none.
        policy = Policy(REPO, cert_identity=IDENTITY, min_epoch=0)
        for epoch in (None, 0, 1):
            result = self.verify(support.FakeRunner(ok()), policy, epoch=epoch)
            self.assertIs(result.verdict, Verdict.VERIFIED, epoch)
        with self.assertRaises(ValueError):
            Policy(REPO, cert_identity=IDENTITY, min_epoch=-1)

    def test_extra_checks(self):
        def hosted_only(results):
            envs = {c.get('runnerEnvironment') for c in attest.certificates(results)}
            return None if envs == {'github-hosted'} else f'runners: {envs}'

        policy = Policy(REPO, cert_identity=IDENTITY, checks=(hosted_only,))
        self.assertIs(self.verify(support.FakeRunner(ok()), policy).verdict, Verdict.VERIFIED)
        runner = support.FakeRunner(ok(certificate(runnerEnvironment='self-hosted')))
        result = self.verify(runner, policy)
        self.assertIs(result.verdict, Verdict.REJECTED)
        self.assertIn('self-hosted', result.reason)


class MainTest(unittest.TestCase):
    def setUp(self):
        self.dir = support.temporary_dir()
        self.path = self.dir.__enter__()
        self.addCleanup(self.dir.__exit__, None, None, None)
        self.file = self.path / 'thinlto.tar.zst'
        self.file.write_bytes(b'x')

    def main(self, args, runner):
        with support.captured() as (out, err):
            status = attest.main([str(a) for a in args], runner=runner, sleep=support.Sleeps())
        return status, out.getvalue(), err.getvalue()

    def test_workflow_shorthand_and_exit_codes(self):
        runner = support.FakeRunner(ok())
        status, out, _ = self.main(['verify', self.file, '--repo', REPO,
                                    '--workflow', 'build-parts.yml'], runner)
        self.assertEqual((status, out.splitlines()[-1]), (0, 'verified'))
        command = runner.calls[0][0]
        self.assertEqual(command[command.index('--cert-identity') + 1], IDENTITY)
        self.assertIn('--deny-self-hosted-runners', command)

        status, out, _ = self.main(['verify', self.file, '--repo', REPO, '--workflow', 'w.yml'],
                                   support.FakeRunner(failed('no attestations found')))
        self.assertEqual((status, out.splitlines()[-1]), (1, 'rejected'))

        status, out, _ = self.main(['verify', self.file, '--repo', REPO, '--workflow', 'w.yml',
                                    '--attempts', '2', '--delay', '0'],
                                   support.FakeRunner(failed('HTTP 500')))
        self.assertEqual((status, out.splitlines()[-1]), (2, 'unchecked'))

    def test_run_id_and_output(self):
        output = self.path / 'out'
        with support.environment(GITHUB_OUTPUT=str(output)):
            status, _, _ = self.main(['verify', self.file, '--repo', REPO, '--workflow',
                                      'build-parts.yml', '--run-id', '123456789',
                                      '--run-attempt', '1', '--output', 'thinlto'],
                                     support.FakeRunner(ok()))
        self.assertEqual(status, 0)
        self.assertEqual(output.read_text(encoding='utf-8'), 'thinlto=verified\n')
        with support.environment(GITHUB_OUTPUT=None):
            status, _, _ = self.main(['verify', self.file, '--repo', REPO, '--workflow',
                                      'build-parts.yml', '--run-id', '42'],
                                     support.FakeRunner(ok()))
        self.assertEqual(status, 1)

    def test_ref_and_source_ref(self):
        runner = support.FakeRunner(ok())
        self.main(['verify', self.file, '--repo', REPO, '--workflow', 'x.yml', '--ref',
                   'refs/tags/v1', '--any-source-ref'], runner)
        command = runner.calls[0][0]
        self.assertNotIn('--source-ref', command)
        self.assertTrue(command[command.index('--cert-identity') + 1].endswith('@refs/tags/v1'))

    def test_usage_errors_exit_3(self):
        bad = [
            ['verify', self.file, '--repo', REPO],
            ['verify', self.file, '--repo', REPO, '--workflow', 'a', '--cert-identity', 'b'],
            ['verify', self.file, '--repo', REPO, '--cert-identity', 'b', '--ref', 'r'],
            ['verify', self.file, '--repo', REPO, '--workflow', 'a', '--any-source-ref'],
            ['verify', self.file, '--repo', REPO, '--workflow', 'a', '--run-attempt', '1'],
            ['verify', self.file, '--repo', 'nope', '--workflow', 'a'],
            ['verify', self.path / 'missing', '--repo', REPO, '--workflow', 'a'],
        ]
        for args in bad:
            try:
                status, _, _ = self.main(args, support.FakeRunner(ok()))
            except SystemExit as exit_:
                status = exit_.code
            self.assertEqual(status, attest.USAGE_ERROR, args)

    def test_revoked_and_epoch_options(self):
        digest = hashlib.sha256(b'x').hexdigest()
        runner = support.FakeRunner(ok())
        status, _, _ = self.main(['verify', self.file, '--repo', REPO, '--workflow', 'w.yml',
                                  '--revoked-digest', digest], runner)
        self.assertEqual((status, runner.calls), (1, []))
        status, _, _ = self.main(['verify', self.file, '--repo', REPO, '--workflow', 'w.yml',
                                  '--epoch', '1', '--min-epoch', '2'], runner)
        self.assertEqual(status, 1)

    def test_revoked_file_option(self):
        def status_of(*extra, runner=None):
            try:
                status, _, _ = self.main(['verify', self.file, '--repo', REPO, '--workflow',
                                          'w.yml', *extra], runner or support.FakeRunner(ok()))
            except SystemExit as exit_:
                status = exit_.code
            return status

        digest = hashlib.sha256(b'x').hexdigest()
        listed = self.path / 'revoked.txt'
        listed.write_text(f'# revoked\n\n{digest.upper()}  # the file\n')
        runner = support.FakeRunner(ok())
        self.assertEqual((status_of('--revoked-file', listed, runner=runner), runner.calls),
                         (1, []))
        # Missing: an error, unless optional, when it lists nothing.
        missing = self.path / 'none.txt'
        self.assertEqual(status_of('--revoked-file', missing), attest.USAGE_ERROR)
        self.assertEqual(status_of('--revoked-file', missing, '--revoked-file-optional'), 0)
        # Malformed: fails closed, optional or not.
        listed.write_text(f'{digest}\nnot-a-digest\n')
        for extra in ([], ['--revoked-file-optional']):
            self.assertEqual(status_of('--revoked-file', listed, *extra), attest.USAGE_ERROR,
                             extra)


class RevokedFileTest(unittest.TestCase):
    def setUp(self):
        self.dir = support.temporary_dir()
        self.path = self.dir.__enter__()
        self.addCleanup(self.dir.__exit__, None, None, None)

    def write(self, text, name='revoked.txt'):
        path = self.path / name
        path.write_bytes(text.encode('utf-8') if isinstance(text, str) else text)
        return path

    def test_reads_digests_comments_and_blank_lines(self):
        a, b = 'a' * 64, 'B' * 64
        path = self.write(f'# header\n\n  {a}\n{b} # trailing comment\r\n   \n# {"c" * 64}\n')
        self.assertEqual(attest.read_revoked(path), frozenset({a, b.lower()}))
        self.assertEqual(attest.read_revoked(self.write('')), frozenset())

    def test_malformed_lines_fail(self):
        for text in ('a' * 63, 'a' * 65, 'g' * 64, f'{"a" * 64} {"b" * 64}', 'sha256:' + 'a' * 64):
            with self.assertRaisesRegex(ValueError, r'revoked\.txt:2: '):
                attest.read_revoked(self.write(f'{"0" * 64}\n{text}\n'))
        with self.assertRaises(ValueError):
            attest.read_revoked(self.write(b'\xff\xfe'))

    def test_missing_file(self):
        missing = self.path / 'missing.txt'
        with self.assertRaisesRegex(ValueError, 'no revocation file'):
            attest.read_revoked(missing)
        self.assertEqual(attest.read_revoked(missing, optional=True), frozenset())
        with self.assertRaises(ValueError):  # a directory is never a missing file
            attest.read_revoked(self.path, optional=True)

    def test_the_repository_list_reads(self):
        # ci/revoked.txt, which the chains pass: a line that is not a digest fails every job
        # that reads it, so it fails here first.
        path = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))),
                            'revoked.txt')
        attest.read_revoked(path)

    def test_revoked_combines(self):
        path = self.write('a' * 64)
        self.assertEqual(attest.revoked(['B' * 64], [path]), frozenset({'a' * 64, 'b' * 64}))


if __name__ == '__main__':
    unittest.main()
