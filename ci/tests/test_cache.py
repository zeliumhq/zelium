import dataclasses
import hashlib
import io
import ipaddress
import itertools
import json
import os
import shutil
import sys
import unittest
from pathlib import Path

import support
from test_gha import parse_file_command
from test_proxy import FakeProxy, quiet
from zelium_ci import attest, cache, proxy

SECRETS = {
    'ZELIUM_CACHE_ENDPOINT': 'grpcs://cache.example.net:4443',
    'ZELIUM_CACHE_CA_CERT': 'CA',
    'ZELIUM_CACHE_CLIENT_CERT': 'CERT',
    'ZELIUM_CACHE_CLIENT_KEY': 'KEY',
}
WARM_KEY = '0.23.3.1-83f1451d2e01'
SLOT = 'win-x64-official'
# Docker's default bridges: their gateways are the hosts' private addresses.
BRIDGE = ipaddress.IPv4Network((172 << 24 | 17 << 16, 16))
SECOND_BRIDGE = ipaddress.IPv4Network((172 << 24 | 18 << 16, 16))


def _is_count(value):
    return isinstance(value, int) and not isinstance(value, bool) and value >= 0


def expected_decision(state):
    """decide_publish's rules, written out once more from the policy, for the truth table"""
    count_ok = _is_count(state.cas_mismatch)
    security = bool(state.pull_security or state.serve_security
                    or (count_ok and state.cas_mismatch > 0))
    fails = (security or state.mode not in ('off', 'read', 'write')
             or (state.mode != 'off' and not count_ok))
    writes = _is_count(state.ac_writes) and state.ac_writes > 0
    manifest = (not fails and state.mode == 'write'
                and state.base in ('missing', 'loaded', 'unverified')
                and state.build_ok and state.stopped and state.manifest_saved and writes)
    thinlto = (not fails and state.thinlto_archive and state.mode == 'write' and state.build_ok
               and (state.thinlto_base == 'cold'
                    or (state.thinlto_base == 'restored' and state.thinlto_check == 'match')))
    reset = (state.mode == 'write' and state.thinlto_base == 'restored'
             and state.thinlto_check == 'differ' and not security)
    return manifest, thinlto, reset, security, fails


class DecideTest(unittest.TestCase):
    def test_truth_table(self):
        dimensions = {
            'mode': ('off', 'read', 'write', 'other'),
            'base': (*cache.BASES, 'other'),
            'pull_security': (0, 1),
            'serve_security': (0, 2),
            # A count, none, a mismatch, and values that are no count.
            'cas_mismatch': (0, None, 3, -1, True),
            'stopped': (True, False),
            'manifest_saved': (True, False),
            'ac_writes': (4, 0, None, -2),
            'build_ok': (True, False),
            'thinlto_base': cache.THINLTO_BASES,
            'thinlto_check': cache.THINLTO_CHECKS,
            'thinlto_archive': (True, False),
        }
        self.assertEqual(set(dimensions), {field.name for field in
                                           dataclasses.fields(cache.CacheState)})
        names = list(dimensions)
        seen = set()
        count = 0
        for values in itertools.product(*dimensions.values()):
            state = cache.CacheState(**dict(zip(names, values)))
            decision = cache.decide_publish(state)
            manifest, thinlto, reset, security, fails = expected_decision(state)
            got = (decision.manifest, decision.thinlto, decision.thinlto_reset,
                   decision.security, decision.failure is not None)
            if got != (manifest, thinlto, reset, security, fails):
                self.fail(f'{state}: got {got}, expected '
                          f'{(manifest, thinlto, reset, security, fails)}')
            # Nothing is published from a job that fails.
            if fails:
                self.assertFalse(decision.manifest or decision.thinlto)
            self.assertTrue(decision.reason and decision.thinlto_reason)
            seen.add(got)
            count += 1
        self.assertEqual(count, 4 * 8 * 2 * 2 * 5 * 2 * 2 * 4 * 2 * 3 * 4 * 2)
        # Each outcome happens somewhere in the table.
        self.assertIn((True, True, False, False, False), seen)
        self.assertIn((False, False, True, False, False), seen)
        self.assertIn((False, False, False, True, True), seen)

    def test_other_values_that_are_no_count(self):
        base = dict(mode='write', base='missing', stopped=True, manifest_saved=True,
                    ac_writes=2, build_ok=True)
        for value in (1.0, '0', '', [], {}, None, False):
            decision = cache.decide_publish(cache.CacheState(cas_mismatch=value, **base))
            self.assertEqual(decision.failure,
                             'The cache proxy did not report a valid CAS mismatch count', value)
            self.assertFalse(decision.manifest)
        for value in (1.0, '3', True):
            decision = cache.decide_publish(cache.CacheState(cas_mismatch=0, **{
                **base, 'ac_writes': value}))
            self.assertFalse(decision.manifest, value)
        decision = cache.decide_publish(cache.CacheState(cas_mismatch=0, pull_security='1',
                                                         **base))
        self.assertTrue(decision.security)

    def test_reasons(self):
        good = dict(mode='write', base='loaded', cas_mismatch=0, stopped=True,
                    manifest_saved=True, ac_writes=1, build_ok=True)
        cases = {
            'read-only build': {'mode': 'read'},
            'the build ran without the cache': {'mode': 'off'},
            "the slot's manifest (unchecked) could not be fetched, checked or loaded at the "
            "start, so it isn't replaced": {'base': 'unchecked'},
            'the build failed': {'build_ok': False},
            'reapi-trust-proxy did not save its manifest': {'stopped': False},
            'this build added no action results': {'ac_writes': 0},
            '1 new action result': {},
        }
        for reason, change in cases.items():
            decision = cache.decide_publish(cache.CacheState(**{**good, **change}))
            self.assertEqual(decision.reason, reason)
        decision = cache.decide_publish(cache.CacheState(**{**good, 'serve_security': 1}))
        self.assertIn('SECURITY: CAS SHA-256 mismatch detected', decision.failure)
        self.assertIn('1 logged', decision.failure)


class SettingsTest(unittest.TestCase):
    def test_check_settings(self):
        self.assertEqual(cache.check_settings('off', SLOT, SECRETS), ('off', ''))
        self.assertEqual(cache.check_settings('write', SLOT, SECRETS), ('write', ''))
        mode, reason = cache.check_settings('read', SLOT, {**SECRETS,
                                                           'ZELIUM_CACHE_CLIENT_KEY': ''})
        self.assertEqual(mode, 'off')
        self.assertIn('ZELIUM_CACHE_CLIENT_KEY not set', reason)
        for endpoint in ('https://h:1', 'grpcs://h', 'grpcs://h:1/x', 'grpcs://u@h:1',
                         'grpcs://:1'):
            mode, reason = cache.check_settings('read', SLOT, {
                **SECRETS, 'ZELIUM_CACHE_ENDPOINT': endpoint})
            self.assertEqual(mode, 'off', endpoint)
        self.assertEqual(cache.check_settings('read', SLOT, {
            **SECRETS, 'ZELIUM_CACHE_ENDPOINT': 'grpcs://[2001:db8::1]:443'})[0], 'read')
        with self.assertRaises(cache.CacheError):
            cache.check_settings('read', 'bad slot', SECRETS)
        self.assertEqual(cache.check_settings('off', 'bad slot', SECRETS), ('off', ''))

    def test_endpoint_masks(self):
        self.assertEqual(cache.endpoint_masks('grpcs://cache.example.net:4443'),
                         ['cache.example.net:4443', 'cache.example.net'])
        self.assertEqual(cache.endpoint_masks(' grpcs://u@[2001:db8::1]:443/x '),
                         ['[2001:db8::1]:443', '2001:db8::1'])
        self.assertEqual(cache.endpoint_masks(''), [])
        out = io.StringIO()
        cache.mask_endpoint(SECRETS, out=out)
        self.assertEqual(out.getvalue(), '::add-mask::cache.example.net:4443\n'
                                         '::add-mask::cache.example.net\n')

    def test_write_allowed(self):
        self.assertTrue(cache.write_allowed({}))
        actions = {'GITHUB_ACTIONS': 'true', 'GITHUB_REF': 'refs/heads/main',
                   'RUNNER_ENVIRONMENT': 'github-hosted'}
        self.assertTrue(cache.write_allowed(actions))
        self.assertFalse(cache.write_allowed({**actions, 'GITHUB_REF': 'refs/pull/1/merge'}))
        self.assertFalse(cache.write_allowed({**actions, 'RUNNER_ENVIRONMENT': 'self-hosted'}))

    def test_child_output(self):
        with support.temporary_dir() as path:
            output = path / 'output'
            output.write_text('finished=true\nevil=1\nnote<<EOF\na\nEOF\npath=C:\\a b\\c\n'
                              'bad=a"b\nfinished2\n', encoding='utf-8')
            self.assertEqual(cache.read_child_output(output, {'finished', 'note', 'path', 'bad'}),
                             {'finished': 'true', 'path': 'C:\\a b\\c'})
            self.assertEqual(cache.read_child_output(path / 'none', {'x'}), {})

    def test_trusted_thinlto_base(self):
        digest, other = 'a' * 64, 'b' * 64
        verified = cache.Loads('write', thinlto='verified', thinlto_sha256=digest)
        base = cache.trusted_thinlto_base
        # This job handed the build a verified archive: restored, whatever happens next.
        self.assertEqual(base('', pulled=True, loads=verified), digest)
        # It fetched nothing usable: cold.
        for status in ('', 'missing', 'reset', 'unverified', 'unchecked', 'unreachable'):
            loads = cache.Loads('write', thinlto=status)
            self.assertEqual(base('', pulled=True, loads=loads), 'cold', status)
        self.assertEqual(base('', pulled=True, loads=cache.Loads('write', thinlto='verified')),
                         'cold')
        # An earlier job's restored base wins over anything this job found.
        self.assertEqual(base(other.upper(), pulled=True, loads=verified), other)
        self.assertEqual(base(other, pulled=True, loads=cache.Loads('write')), other)
        self.assertEqual(base('cold', pulled=True, loads=verified), digest)
        # Without a pull, the earlier job's word; without either, nothing known.
        self.assertEqual(base('cold'), 'cold')
        self.assertEqual(base(digest), digest)
        self.assertEqual(base(''), '')
        for bad in ('restored', 'a' * 63, 'cold ', 'x'):
            if bad.strip() == 'cold':
                continue
            with self.assertRaises(ValueError):
                base(bad)

    def test_thinlto_check_from_child(self):
        check = cache.thinlto_check_from_child
        self.assertEqual(check({'thinlto-check': 'identical'}), 'match')
        self.assertEqual(check({'thinlto-check': 'differ'}), 'differ')
        self.assertEqual(check({'thinlto-check': 'maybe'}), 'none')
        self.assertEqual(check({}), 'none')

    def test_check_epoch(self):
        cache.check_epoch('linux-x64-official', None)
        cache.check_epoch('linux-x64-official', 0)
        cache.check_epoch('linux-x64-official_e2', 2)
        cache.check_epoch('linux-x64-official_e3.thinlto', 2)
        for slot in ('linux-x64-official', 'linux-x64-official_e1', 'linux-x64-official_e1.thinlto'):
            with self.assertRaisesRegex(cache.CacheError, 'below the oldest accepted, 2'):
                cache.check_epoch(slot, 2)

    def test_cold_slot_digests(self):
        slot = 'linux-x64-official.thinlto'
        from zelium_ci.thinlto import archive
        accepted = cache.cold_slot_digests(slot, {'c' * 64})
        self.assertEqual(accepted, {'', hashlib.sha256(archive.RESET_MARKER).hexdigest(),
                                    hashlib.sha256(archive.reset_marker(slot)).hexdigest(),
                                    'c' * 64})


class Verifier:
    """gh attestation verify by the file's contents: good, bad (rejected) or else unchecked"""

    def __init__(self):
        self.calls = []

    def __call__(self, path, policy, epoch):
        content = Path(path).read_bytes()
        self.calls.append((os.path.basename(path), policy.cert_identity, epoch))
        if b'good' in content:
            return attest.Result(attest.Verdict.VERIFIED, 'fake')
        if b'bad' in content:
            return attest.Result(attest.Verdict.REJECTED, 'fake')
        return attest.Result(attest.Verdict.UNCHECKED, 'fake')


class Build:
    """The build command: records what it saw, reports outputs, exits with status"""

    def __init__(self, state_dir, status=0, report=''):
        self.state_dir, self.status, self.report = Path(state_dir), status, report
        self.calls = []

    def __call__(self, command, env, cwd, stop_commands):
        files = sorted(os.listdir(self.state_dir)) if self.state_dir.exists() else []
        self.calls.append({'command': command, 'env': dict(env), 'files': files,
                           'stop_commands': stop_commands})
        if self.report and cache.CHILD_OUTPUT_ENV in env:
            with open(env[cache.CHILD_OUTPUT_ENV], 'a', encoding='utf-8') as file:
                file.write(self.report)
        return self.status


class RunTest(unittest.TestCase):
    def setUp(self):
        self.tmp = support.temporary_dir()
        self.path = self.tmp.__enter__()
        self.addCleanup(self.tmp.__exit__, None, None, None)
        self.fake = FakeProxy(self.path)
        self.state = self.path / 'state'
        self.environ = self.fake.env({
            'PATH': os.environ.get('PATH', ''), 'SYSTEMROOT': os.environ.get('SYSTEMROOT', ''),
            'GITHUB_OUTPUT': str(self.path / 'output'),
            'GITHUB_STEP_SUMMARY': str(self.path / 'summary.md'),
            'RUNNER_TEMP': str(self.path), 'GH_TOKEN': 'token', **SECRETS})
        self.verifier = Verifier()
        self.out = io.StringIO()

    def options(self, **kwargs):
        # Windows' proxy listens on loopback, which a test can bind (Linux's: Docker's bridge).
        values = dict(platform='windows', mode='write', slot=SLOT, state_dir=str(self.state),
                      ready_timeout=10)
        values.update(kwargs)
        return cache.RunOptions(**values)

    def run_cache(self, options=None, build=None, environ=None, **kwargs):
        self.build = build or Build(self.state)
        with support.captured():
            status = cache.run_cache(options or self.options(), ['build', '--all'],
                                     environ=environ or self.environ,
                                     proxy_command=self.fake.command, verifier=self.verifier,
                                     sleep=quiet, run=self.build, echo=quiet, out=self.out,
                                     **kwargs)
        return status

    def outputs(self):
        path = self.path / 'output'
        return parse_file_command(path.read_text(encoding='utf-8')) if path.exists() else {}

    def summary(self):
        path = self.path / 'summary.md'
        return path.read_text(encoding='utf-8') if path.exists() else ''

    def serve_args(self):
        return [call['args'] for call in self.fake.calls('serve')]

    def pulls(self):
        return [call['args'][call['args'].index('-slot') + 1]
                for call in self.fake.calls() if call['command'].startswith('pull-')]

    def test_off_without_secrets(self):
        environ = {key: value for key, value in self.environ.items() if key not in SECRETS}
        status = self.run_cache(environ=environ)
        self.assertEqual(status, 0)
        self.assertEqual(self.fake.calls(), [])
        env = self.build.calls[0]['env']
        self.assertEqual((env['ZELIUM_REAPI_MODE'], env['ZELIUM_REAPI_ADDRESS']), ('off', ''))
        outputs = self.outputs()
        self.assertEqual((outputs['cache-mode'], outputs['should-publish'], outputs['base'],
                          outputs['cas-mismatches']), ('off', 'false', '', ''))
        self.assertIn('ZELIUM_CACHE_ENDPOINT', self.out.getvalue())

    def test_write_cold_start_publishes(self):
        self.fake.configure({'serve': {'stats': {'ac_writes': 3}}})
        options = self.options(address_env=('_reapi_address',), mode_env=('_reapi',),
                               manifest_out=str(self.path / 'publish' / 'ac.new.zst'),
                               stats_out=str(self.path / 'stats.json'))
        status = self.run_cache(options)
        self.assertEqual(status, 0, self.out.getvalue())
        call = self.build.calls[0]
        self.assertEqual(call['command'], ['build', '--all'])
        self.assertTrue(call['stop_commands'])
        # The client key is gone before the build starts.
        self.assertNotIn('pki', call['files'])
        env = call['env']
        self.assertTrue(env['ZELIUM_REAPI_ADDRESS'].startswith('127.0.0.1:'))
        self.assertEqual(env['_reapi_address'], env['ZELIUM_REAPI_ADDRESS'])
        self.assertEqual((env['ZELIUM_REAPI_MODE'], env['_reapi']), ('write', 'write'))
        serve = self.serve_args()
        self.assertEqual(len(serve), 1)
        for flag in ('-allow-write', '-save-ac'):
            self.assertIn(flag, serve[0])
        self.assertNotIn('-allow-private-listen', serve[0])
        self.assertNotIn('-load-ac', serve[0])
        self.assertNotIn('-mem-budget-mib', serve[0])
        self.assertEqual(serve[0][serve[0].index('-expected-slot') + 1], SLOT)
        outputs = self.outputs()
        manifest = Path(outputs['manifest'])
        self.assertEqual(manifest, self.path / 'publish' / 'ac.new.zst')
        self.assertEqual(manifest.read_text(), 'saved manifest')
        self.assertEqual(outputs['manifest-sha256'],
                         hashlib.sha256(b'saved manifest').hexdigest())
        self.assertEqual((outputs['should-publish'], outputs['cache-mode'], outputs['base'],
                          outputs['cas-mismatches'], outputs['ac-writes'], outputs['security'],
                          outputs['build-ok'], outputs['build-status']),
                         ('true', 'write', 'missing', '0', '3', 'false', 'true', '0'))
        self.assertEqual(json.loads((self.path / 'stats.json').read_text())['ac_writes'], 3)
        summary = self.summary()
        for text in ('### Remote compile cache · slot `win-x64-official`', 'none in the slot',
                     'proxy summary of attempt 1', 'handed to a publish job'):
            self.assertIn(text, summary)
        # Nothing of the cache is left.
        self.assertFalse(self.state.exists())

    def test_verified_manifests_load(self):
        warm = [f'{SLOT}.helium-{WARM_KEY}.shard-{n}' for n in (1, 2, 3)]
        self.fake.configure({'pulls': {
            SLOT: {'result': 'pulled', 'content': 'good base'},
            warm[0]: {'result': 'pulled', 'content': 'good warm'},
            warm[1]: {'result': 'pulled', 'content': 'bad warm'},
            warm[2]: {'result': 'pulled', 'content': 'good but unloadable'},
        }, 'serve': {'stats': {'ac_writes': 1}}})
        status = self.run_cache(self.options(warm_key=WARM_KEY, mode='read'))
        self.assertEqual(status, 0, self.out.getvalue())
        self.assertEqual(self.pulls()[:4], [SLOT, *warm])
        self.assertEqual(len(self.pulls()), 1 + 16)
        identities = {identity for _, identity, _ in self.verifier.calls}
        self.assertEqual(identities, {
            'https://github.com/zeliumhq/zelium-windows/.github/workflows/build-steps.yml'
            '@refs/heads/main',
            'https://github.com/zeliumhq/zelium-windows/.github/workflows/warm-helium-shard.yml'
            '@refs/heads/main'})
        serve = self.serve_args()[0]
        self.assertEqual(serve[serve.index('-load-ac') + 1], str(self.state / 'ac.zst'))
        self.assertEqual(serve[serve.index('-load-ac-slot') + 1],
                         f'{warm[0]}={self.state / "warm-1.zst"}')
        self.assertEqual(serve.count('-load-ac-slot'), 1)
        self.assertNotIn('-allow-write', serve)
        # The loaded manifests are gone before the build starts.
        files = self.build.calls[0]['files']
        self.assertFalse(any(name.endswith('.zst') for name in files), files)
        outputs = self.outputs()
        self.assertEqual((outputs['base'], outputs['warm-manifests'], outputs['should-publish']),
                         ('loaded', '1', 'false'))
        self.assertIn('Warm-up manifests | 1 verified', self.summary())

    def test_isolated_warm_transfer_failure_keeps_later_shards(self):
        first, second = [f'{SLOT}.helium-{WARM_KEY}.shard-{n}' for n in (1, 2)]
        self.fake.configure({'pulls': {first: {'result': 'fail'},
                                       second: {'result': 'pulled', 'content': 'good warm'}}})
        self.assertEqual(self.run_cache(self.options(warm_key=WARM_KEY, mode='read')), 0)
        self.assertEqual(self.pulls()[-2:], [first, first])
        self.assertEqual(self.outputs()['warm-manifests'], '1')
        self.assertIn(f'{second}={self.state / "warm-2.zst"}', self.serve_args()[0])

    def test_warm_outage_bounds_scan(self):
        first, second = [f'{SLOT}.helium-{WARM_KEY}.shard-{n}' for n in (1, 2)]
        self.fake.configure({'pulls': {first: {'result': 'fail'}, second: {'result': 'fail'}}})
        self.assertEqual(self.run_cache(self.options(warm_key=WARM_KEY, mode='read')), 0)
        self.assertEqual(self.pulls(), [SLOT, first, first, second, second])
        self.assertEqual(self.outputs()['warm-manifests'], '0')

    def test_refused_manifests_start_without_them(self):
        self.fake.configure({'pulls': {
            SLOT: {'result': 'pulled', 'content': 'good base'},
            f'{SLOT}.helium-{WARM_KEY}.shard-1': {'result': 'pulled', 'content': 'good warm'},
        }, 'serve': {'refuse_warm': True, 'refuse_load': True, 'stats': {'ac_writes': 5}}})
        status = self.run_cache(self.options(warm_key=WARM_KEY))
        self.assertEqual(status, 0, self.out.getvalue())
        serve = self.serve_args()
        self.assertEqual(len(serve), 3)
        self.assertIn('-load-ac-slot', serve[0])
        self.assertIn('-load-ac', serve[1])
        self.assertNotIn('-load-ac-slot', serve[1])
        self.assertNotIn('-load-ac', serve[2])
        outputs = self.outputs()
        self.assertEqual((outputs['base'], outputs['warm-manifests'], outputs['should-publish']),
                         ('unloadable', '0', 'false'))
        self.assertIn('refused them', self.summary())

    def test_unverified_base_is_replaced_and_unchecked_kept(self):
        for content, base, publish in (('bad base', 'unverified', 'true'),
                                       ('base nobody could check', 'unchecked', 'false')):
            with self.subTest(base=base):
                (self.path / 'output').unlink(missing_ok=True)
                self.fake.configure({'pulls': {SLOT: {'result': 'pulled', 'content': content}},
                                     'serve': {'stats': {'ac_writes': 2}}})
                self.assertEqual(self.run_cache(), 0)
                outputs = self.outputs()
                self.assertEqual((outputs['base'], outputs['should-publish']), (base, publish))
                self.assertNotIn('-load-ac', self.serve_args()[-1])

    def test_unreachable_server_reads_only(self):
        self.fake.configure({'pulls': {SLOT: {'result': 'fail'}},
                             'serve': {'stats': {'ac_writes': 2}}})
        status = self.run_cache(self.options(warm_key=WARM_KEY,
                                             thinlto_out=str(self.path / 'thinlto.tar.zst')))
        self.assertEqual(status, 0)
        # Tried twice, and nothing more is asked of it.
        self.assertEqual(self.pulls(), [SLOT, SLOT])
        self.assertNotIn('-allow-write', self.serve_args()[0])
        self.assertNotIn('-save-ac', self.serve_args()[0])
        outputs = self.outputs()
        self.assertEqual((outputs['cache-mode'], outputs['base'], outputs['should-publish']),
                         ('read', 'unreachable', 'false'))
        self.assertEqual(self.build.calls[0]['env']['ZELIUM_REAPI_MODE'], 'read')

    def test_tampered_pulls_stop_the_job_before_the_build(self):
        thinlto = f'{SLOT}.thinlto'
        for slot in (SLOT, f'{SLOT}.helium-{WARM_KEY}.shard-2', thinlto):
            with self.subTest(slot=slot):
                (self.path / 'output').unlink(missing_ok=True)
                self.fake.configure({'pulls': {
                    f'{SLOT}.helium-{WARM_KEY}.shard-1': {'result': 'pulled',
                                                          'content': 'good'},
                    slot: {'result': 'security'}}})
                status = self.run_cache(self.options(
                    warm_key=WARM_KEY, thinlto_out=str(self.path / 'thinlto.tar.zst')))
                self.assertEqual(status, 1)
                self.assertEqual(self.build.calls, [])
                self.assertEqual(self.fake.calls('serve'), [])
                outputs = self.outputs()
                self.assertEqual((outputs['security'], outputs['should-publish'],
                                  outputs['base']), ('true', 'false', 'corrupt'))
                self.assertIn('SECURITY: CAS SHA-256 mismatch detected', self.out.getvalue())
                self.assertIn('[!CAUTION]', self.summary())
                self.assertFalse(self.state.exists())
                # Not retried: the first such line is enough.
                self.assertEqual(self.pulls().count(slot), 1)
                self.fake.record.unlink()

    def test_security_lines_of_the_proxy_fail_the_job(self):
        self.fake.configure({'serve': {'log': ['SECURITY: rejected corrupt blob from upstream'],
                                       'stats': {'ac_writes': 2}}})
        status = self.run_cache()
        self.assertEqual(status, 1)
        self.assertEqual(len(self.build.calls), 1)
        outputs = self.outputs()
        self.assertEqual((outputs['security'], outputs['should-publish'], outputs['manifest']),
                         ('true', 'false', ''))
        self.assertIn('[!CAUTION]', self.summary())

    def test_counts_that_are_not_zero_fail_the_job(self):
        for value in (None, -1, 'x', 1.5, True, 2, 'missing'):
            with self.subTest(value=value):
                (self.path / 'output').unlink(missing_ok=True)
                if value == 'missing':
                    self.fake.configure({'serve': {'stats': {'ac_writes': 2},
                                                   'drop_stats': ['cas_mismatch_count']}})
                else:
                    self.fake.configure({'serve': {'stats': {'ac_writes': 2,
                                                             'cas_mismatch_count': value}}})
                status = self.run_cache()
                self.assertEqual(status, 1)
                outputs = self.outputs()
                self.assertEqual(outputs['should-publish'], 'false')
                self.assertEqual(outputs['cas-mismatches'], '2' if value == 2 else '-1')
                self.assertEqual(outputs['security'], 'true' if value == 2 else 'false')

    def test_build_status(self):
        self.fake.configure({'serve': {'stats': {'ac_writes': 2}}})
        self.assertEqual(self.run_cache(build=Build(self.state, status=7)), 7)
        outputs = self.outputs()
        self.assertEqual((outputs['build-ok'], outputs['build-status'], outputs['should-publish'],
                          outputs['publish-reason']), ('false', '7', 'false', 'the build failed'))
        (self.path / 'output').unlink()
        # A stage that stops cleanly at its deadline counts as done.
        status = self.run_cache(self.options(ok_status=frozenset({0, 42})),
                                build=Build(self.state, status=42))
        self.assertEqual(status, 0)
        outputs = self.outputs()
        self.assertEqual((outputs['build-ok'], outputs['build-status'],
                          outputs['should-publish']), ('true', '42', 'true'))

    def test_thinlto_cache(self):
        archive = b'good archive'
        digest = hashlib.sha256(archive).hexdigest()
        out = self.path / 'restore' / 'thinlto.tar.zst'
        packed = self.path / 'packed.tar.zst'
        # thinlto-base is what this process handed the build, never what the build reports.
        cases = (
            (f'thinlto-base={digest}\nthinlto-check=identical\n', 'true', 'false', digest),
            ('thinlto-check=identical\n', 'true', 'false', digest),
            (f'thinlto-base={digest}\nthinlto-check=differ\n', 'false', 'true', digest),
            (f'thinlto-base={digest}\nthinlto-check=incomplete\n', 'false', 'false', digest),
            (f'thinlto-base={"0" * 64}\nthinlto-check=identical\n', 'true', 'false', digest),
            # A build that claims a cold link after it was handed a verified archive does not
            # get its cache published unchecked.
            ('thinlto-base=cold\n', 'false', 'false', digest),
            ('thinlto-base=cold\nthinlto-check=none\n', 'false', 'false', digest),
            ('', 'false', 'false', digest),
        )
        for report, publish, reset, base in cases:
            with self.subTest(report=report):
                (self.path / 'output').unlink(missing_ok=True)
                packed.write_bytes(b'new archive')
                self.fake.configure({'pulls': {f'{SLOT}.thinlto': {
                    'result': 'pulled', 'content': archive.decode()}}})
                status = self.run_cache(self.options(thinlto_out=str(out),
                                                     thinlto_archive=str(packed)),
                                        build=Build(self.state, report=report))
                self.assertEqual(status, 0, self.out.getvalue())
                self.assertEqual(out.read_bytes(), archive)
                outputs = self.outputs()
                self.assertEqual((outputs['thinlto'], outputs['thinlto-sha256']),
                                 ('verified', digest))
                self.assertEqual((outputs['thinlto-publish'], outputs['thinlto-reset'],
                                  outputs['thinlto-base']), (publish, reset, base))
                self.assertEqual(outputs['thinlto-archive-sha256'],
                                 hashlib.sha256(b'new archive').hexdigest()
                                 if publish == 'true' else '')

    def test_thinlto_cold_when_nothing_was_handed_on(self):
        # The slot has nothing: the build links cold, whatever it says it restored.
        out = self.path / 'restore' / 'thinlto.tar.zst'
        packed = self.path / 'packed.tar.zst'
        for report in ('thinlto-base=cold\n', f'thinlto-base={"a" * 64}\n'
                       'thinlto-check=identical\n'):
            with self.subTest(report=report):
                (self.path / 'output').unlink(missing_ok=True)
                packed.write_bytes(b'new archive')
                status = self.run_cache(self.options(thinlto_out=str(out),
                                                     thinlto_archive=str(packed)),
                                        build=Build(self.state, report=report))
                self.assertEqual(status, 0, self.out.getvalue())
                outputs = self.outputs()
                self.assertEqual((outputs['thinlto'], outputs['thinlto-base'],
                                  outputs['thinlto-publish']), ('missing', 'cold', 'true'))

    def test_thinlto_base_from_the_job_before(self):
        digest = 'd' * 64
        packed = self.path / 'packed.tar.zst'
        cases = (
            # (base in, the build's report, thinlto-base, thinlto-publish)
            (digest, 'thinlto-base=cold\n', digest, 'false'),
            (digest, 'thinlto-check=identical\n', digest, 'true'),
            ('cold', f'thinlto-base={digest}\n', 'cold', 'true'),
            ('', 'thinlto-base=cold\n', '', 'false'),
        )
        for base_in, report, base, publish in cases:
            with self.subTest(base_in=base_in, report=report):
                (self.path / 'output').unlink(missing_ok=True)
                packed.write_bytes(b'new archive')
                status = self.run_cache(self.options(thinlto_base_in=base_in,
                                                     thinlto_archive=str(packed)),
                                        build=Build(self.state, report=report))
                self.assertEqual(status, 0, self.out.getvalue())
                outputs = self.outputs()
                self.assertEqual((outputs['thinlto-base'], outputs['thinlto-publish']),
                                 (base, publish))
                self.assertNotIn('ZELIUM_THINLTO', ' '.join(self.build.calls[0]['env']))
        # A part that packs nothing still hands its base on, for the parts after it.
        (self.path / 'output').unlink(missing_ok=True)
        self.assertEqual(self.run_cache(self.options(thinlto_base_in=digest)), 0)
        self.assertEqual(self.outputs()['thinlto-base'], digest)
        self.assertNotIn('thinlto-publish', self.outputs())
        with self.assertRaisesRegex(cache.CacheError, 'cold.*SHA-256'):
            self.run_cache(self.options(thinlto_base_in='restored'))

    def test_thinlto_out_holds_only_what_was_verified(self):
        out = self.path / 'restore' / 'thinlto.tar.zst'
        out.parent.mkdir(parents=True)
        out.write_bytes(b'left over')
        environ = {key: value for key, value in self.environ.items() if key not in SECRETS}
        self.assertEqual(self.run_cache(self.options(thinlto_out=str(out)), environ=environ), 0)
        self.assertFalse(out.exists())
        self.assertEqual(self.outputs()['thinlto-base'], 'cold')

    def test_thinlto_cache_not_loaded(self):
        out = self.path / 'thinlto.tar.zst'
        # The unsigned reset marker of old no longer counts as a reset: it is unverified, and the
        # build links cold either way.
        for content, status in (('zelium-thinlto-reset-1', 'unverified'), ('bad', 'unverified'),
                                ('nobody knows', 'unchecked'), (None, 'missing')):
            with self.subTest(status=status):
                (self.path / 'output').unlink(missing_ok=True)
                pull = ({'result': 'missing'} if content is None
                        else {'result': 'pulled', 'content': content})
                self.fake.configure({'pulls': {f'{SLOT}.thinlto': pull}})
                self.assertEqual(self.run_cache(self.options(thinlto_out=str(out))), 0)
                self.assertFalse(out.exists())
                self.assertEqual(self.outputs()['thinlto'], status)
                self.assertEqual(self.outputs()['thinlto-base'], 'cold')

    def test_signed_reset_markers(self):
        from zelium_ci.thinlto import archive
        out = self.path / 'thinlto.tar.zst'
        slot = f'{SLOT}.thinlto'
        own = archive.reset_marker(slot).decode()
        other = archive.reset_marker('win-arm64-official.thinlto').decode()
        verdicts = {}

        def verifier(path, policy, epoch):
            verdict = verdicts[Path(path).read_text()]
            self.assertEqual(policy.cert_identity, 'https://github.com/zeliumhq/zelium-windows/'
                             '.github/workflows/build-steps.yml@refs/heads/main')
            return attest.Result(verdict, 'fake')

        self.verifier = verifier
        for content, verdict, status in (
                (own, attest.Verdict.VERIFIED, 'reset'),
                (own, attest.Verdict.REJECTED, 'unverified'),
                (own, attest.Verdict.UNCHECKED, 'unchecked'),
                # Another slot's marker, signed or not, resets nothing here.
                (other, attest.Verdict.VERIFIED, 'unverified')):
            with self.subTest(content=content, verdict=verdict):
                verdicts[content] = verdict
                (self.path / 'output').unlink(missing_ok=True)
                self.fake.configure({'pulls': {slot: {'result': 'pulled', 'content': content}}})
                self.assertEqual(self.run_cache(self.options(thinlto_out=str(out))), 0)
                self.assertFalse(out.exists())
                outputs = self.outputs()
                self.assertEqual((outputs['thinlto'], outputs['thinlto-sha256'],
                                  outputs['thinlto-base']), (status, '', 'cold'))

    def test_forwarded_outputs(self):
        report = 'finished=true\nevil=1\npackage-here=false\nnote=a"b\n'
        status = self.run_cache(self.options(forward_outputs=('finished', 'package-here',
                                                               'note')),
                                build=Build(self.state, report=report))
        self.assertEqual(status, 0)
        outputs = self.outputs()
        self.assertEqual((outputs['finished'], outputs['package-here']), ('true', 'false'))
        self.assertNotIn('evil', outputs)
        self.assertNotIn('note', outputs)
        with self.assertRaisesRegex(cache.CacheError, 'should-publish'):
            self.run_cache(self.options(forward_outputs=('should-publish',)))
        # Nor what the link started from, by any name.
        for name in ('thinlto-base', 'thinlto-link-base', 'thinlto-base-out'):
            with self.assertRaisesRegex(cache.CacheError, name):
                self.run_cache(self.options(forward_outputs=(name,)))

    def test_only_main_writes_in_actions(self):
        environ = {**self.environ, 'GITHUB_ACTIONS': 'true', 'GITHUB_REF': 'refs/pull/9/merge',
                   'RUNNER_ENVIRONMENT': 'github-hosted'}
        self.assertEqual(self.run_cache(environ=environ), 0)
        self.assertNotIn('-allow-write', self.serve_args()[0])
        self.assertEqual(self.outputs()['cache-mode'], 'read')
        self.assertIn('::warning title=Remote cache::the cache is read-only here',
                      self.out.getvalue())

    def test_a_proxy_that_does_not_start(self):
        self.fake.configure({'serve': {'exit': True}})
        self.assertEqual(self.run_cache(), 0)
        self.assertEqual(self.build.calls[0]['env']['ZELIUM_REAPI_MODE'], 'off')
        outputs = self.outputs()
        self.assertEqual((outputs['cache-mode'], outputs['should-publish'],
                          outputs['cas-mismatches']), ('off', 'false', ''))

    def test_a_given_proxy_must_match_its_digest(self):
        binary = self.path / 'given-proxy'
        binary.write_bytes(b'not the proxy')
        environ = {**self.environ, 'GITHUB_ACTIONS': 'true', 'GITHUB_REF': 'refs/heads/main',
                   'RUNNER_ENVIRONMENT': 'github-hosted'}
        options = self.options(proxy_path=str(binary), proxy_sha256='0' * 64)
        self.build = Build(self.state)
        with support.captured():
            status = cache.run_cache(options, ['build'], environ=environ, run=self.build,
                                     verifier=self.verifier, sleep=quiet, echo=quiet,
                                     out=self.out)
        self.assertEqual(status, 0)
        self.assertIn('binary mismatch', self.out.getvalue())
        self.assertEqual(self.build.calls[0]['env']['ZELIUM_REAPI_MODE'], 'off')
        # Without a digest it is refused in GitHub Actions.
        with self.assertRaisesRegex(proxy.ProxyError, 'needs its SHA-256'):
            cache.obtain_proxy(str(self.state), proxy_path=str(binary), environ=environ)

    def test_wrong_settings_fail_the_job(self):
        with self.assertRaisesRegex(cache.CacheError, 'signer workflow'):
            self.run_cache(self.options(signer='release.yml'))
        with self.assertRaisesRegex(cache.CacheError, 'invalid remote cache slot'):
            self.run_cache(self.options(slot='no slot'))
        with self.assertRaisesRegex(cache.CacheError, 'no build command'):
            cache.run_cache(self.options(), [], environ=self.environ)

    def test_epoch_and_revoked_digests_reach_the_policy(self):
        policies = []

        def verifier(path, policy, epoch):
            policies.append((policy, epoch))
            return attest.Result(attest.Verdict.VERIFIED, 'fake')

        self.verifier = verifier
        self.fake.configure({'pulls': {f'{SLOT}_e3': {'result': 'pulled', 'content': 'good'}}})
        self.run_cache(self.options(slot=f'{SLOT}_e3', min_epoch=2, revoked=('a' * 64,)))
        policy, epoch = policies[0]
        self.assertEqual((policy.min_epoch, epoch, policy.revoked_digests),
                         (2, 3, frozenset({'a' * 64})))
        self.assertTrue(policy.deny_self_hosted_runners)
        self.assertEqual(policy.source_ref, 'refs/heads/main')
        # A slot below the oldest epoch accepted fails the job before anything is pulled.
        with self.assertRaisesRegex(cache.CacheError, 'below the oldest accepted, 4'):
            self.run_cache(self.options(slot=f'{SLOT}_e3', min_epoch=4))
        with self.assertRaisesRegex(cache.CacheError, 'below the oldest accepted, 1'):
            self.run_cache(self.options(min_epoch=1))
        # 0: nothing turned down, and the slot keeps its name.
        policies.clear()
        self.fake.configure({'pulls': {SLOT: {'result': 'pulled', 'content': 'good'}}})
        self.run_cache(self.options(min_epoch=0))
        self.assertEqual((policies[0][0].min_epoch, policies[0][1]), (0, None))


class JobTest(unittest.TestCase):
    def test_attempts(self):
        with support.temporary_dir() as path:
            job = cache.CacheJob('windows', 'win-x64-official', ['proxy'], path, environ=SECRETS)
            loads = cache.Loads('write', load_args=['-load-ac', 'a'],
                                warm_args=['-load-ac-slot', 's=w'])
            kinds = [kind for kind, _ in job.attempts(loads)]
            self.assertEqual(kinds, ['warm', 'base', 'bare'])
            self.assertEqual(job.signer, 'build-steps.yml')
            self.assertEqual(job.repo, 'zeliumhq/zelium-windows')
            for _, args in job.attempts(loads):
                self.assertIn('-allow-write', args)
            loads = cache.Loads('read')
            self.assertEqual([kind for kind, _ in job.attempts(loads)], ['bare'])

    @unittest.skipIf(os.name == 'nt', 'file modes are POSIX')
    def test_pki_is_private_and_deleted(self):
        with support.temporary_dir() as path:
            pki = path / 'pki'
            args = cache.write_pki(pki, SECRETS)
            self.assertEqual(args[:2], ['-upstream', SECRETS['ZELIUM_CACHE_ENDPOINT']])
            self.assertEqual(oct(pki.stat().st_mode & 0o777), '0o700')
            self.assertEqual(oct((pki / 'client.key').stat().st_mode & 0o777), '0o600')
            self.assertEqual((pki / 'client.key').read_text(), 'KEY\n')
            cache.delete_pki(pki)
            self.assertFalse(pki.exists())

    def test_bridge_gateway(self):
        def runner(command, **_):
            if '{{range .IPAM.Config}}{{.Gateway}} {{end}}' in command:
                return support.Completed(0, f'fd00::1 {BRIDGE[1]} \n')
            return support.Completed(1)
        self.assertEqual(cache.bridge_gateway(runner), str(BRIDGE[1]))

        def fallback(command, **_):
            if command[0] == 'ip':
                return support.Completed(
                    0, f'4: docker0    inet {SECOND_BRIDGE[1]}/16 brd {SECOND_BRIDGE[-1]}\n')
            return support.Completed(0, '' if 'Gateway' in command[-1] else 'docker0\n')
        self.assertEqual(cache.bridge_gateway(fallback), str(SECOND_BRIDGE[1]))
        self.assertIsNone(cache.bridge_gateway(lambda *a, **k: support.Completed(1)))


class PublishTest(unittest.TestCase):
    def setUp(self):
        self.tmp = support.temporary_dir()
        self.path = self.tmp.__enter__()
        self.addCleanup(self.tmp.__exit__, None, None, None)
        self.fake = FakeProxy(self.path)
        self.environ = self.fake.env({**os.environ, **SECRETS})
        self.state = self.path / 'state'
        self.state.mkdir()

    def test_inspect_manifest(self):
        manifest = self.path / 'ac.new.zst'
        manifest.write_bytes(b'manifest')
        digest = hashlib.sha256(b'manifest').hexdigest()
        with support.captured():
            copy = cache.inspect_manifest(manifest, digest, SLOT, self.fake.command, self.state,
                                          environ=self.environ)
            self.assertEqual(Path(copy).read_bytes(), b'manifest')
            with self.assertRaisesRegex(cache.CacheError, 'SECURITY: manifest mismatch'):
                cache.inspect_manifest(manifest, '0' * 64, SLOT, self.fake.command, self.state,
                                       environ=self.environ)
            manifest.write_bytes(b'unloadable')
            with self.assertRaisesRegex(cache.CacheError, 'inspect rejected'):
                cache.inspect_manifest(manifest, hashlib.sha256(b'unloadable').hexdigest(), SLOT,
                                       self.fake.command, self.state, environ=self.environ)

    def test_push_and_stat(self):
        path = self.path / 'file'
        path.write_bytes(b'x')
        upstream = cache.write_pki(self.state / 'pki', self.environ)
        with support.captured():
            pushed = cache._push(self.fake.command, 'file', 's.thinlto', path, '1m', upstream,
                                 self.environ, sleep=quiet)
        self.assertTrue(pushed.startswith('pushed slot=s.thinlto'))
        self.fake.configure({'push_fail': True})
        with support.captured():
            self.assertIsNone(cache._push(self.fake.command, 'file', 's', path, '1m', upstream,
                                          self.environ, sleep=quiet))
        self.assertEqual(len(self.fake.calls('push-file')), 1 + cache.PUSH_BACKOFF.attempts)
        self.fake.configure({'stat': {'s.thinlto': 'b' * 64}})
        self.assertEqual(cache.stat_file(self.fake.command, 's.thinlto', upstream, self.environ),
                         'b' * 64)
        self.assertEqual(cache.stat_file(self.fake.command, 'other', upstream, self.environ), '')


@unittest.skipIf(os.name == 'nt' or not shutil.which('python3'),
                 'the fake proxy runs as a program through its #! line')
class CommandTest(unittest.TestCase):
    def setUp(self):
        self.tmp = support.temporary_dir()
        self.path = self.tmp.__enter__()
        self.addCleanup(self.tmp.__exit__, None, None, None)
        self.fake = FakeProxy(self.path)
        self.binary = self.path / 'reapi-trust-proxy'
        self.binary.write_text('#!/usr/bin/env python3\n' + self.fake.script.read_text())
        self.binary.chmod(0o755)
        self.digest = hashlib.sha256(self.binary.read_bytes()).hexdigest()
        self.output = self.path / 'output'

    def main(self, *argv, **env):
        values = {**SECRETS, 'GITHUB_OUTPUT': str(self.output), 'RUNNER_TEMP': str(self.path),
                  'GITHUB_STEP_SUMMARY': str(self.path / 'summary.md'), 'GITHUB_ACTIONS': None,
                  'FAKE_PROXY_CONFIG': str(self.fake.config),
                  'FAKE_PROXY_RECORD': str(self.fake.record)}
        values.update(env)
        with support.captured() as (out, err), support.environment(**values):
            status = cache.main(list(argv), sleep=quiet)
        return status, out.getvalue(), err.getvalue()

    def outputs(self):
        return parse_file_command(self.output.read_text()) if self.output.exists() else {}

    def proxy_args(self):
        return ['--proxy', str(self.binary), '--proxy-sha256', self.digest,
                '--state-dir', str(self.path / 'state')]

    def test_check(self):
        status, out, _ = self.main('check', '--mode', 'write', '--slot', SLOT)
        self.assertEqual((status, out.splitlines()[-1]), (0, f'remote cache: write, slot {SLOT}'))
        self.assertEqual(self.outputs(), {'enabled': 'true', 'mode': 'write'})
        self.output.unlink()
        status, _, _ = self.main('check', '--mode', 'read', '--slot', SLOT,
                                 ZELIUM_CACHE_CA_CERT=None)
        self.assertEqual((status, self.outputs()['enabled']), (0, 'false'))
        status, _, _ = self.main('check', '--mode', 'read', '--slot', 'a b')
        self.assertEqual(status, 1)

    def test_decide(self):
        status, out, _ = self.main('decide', '--mode', 'write', '--base', 'loaded',
                                   '--cas-mismatches', '0', '--stopped', 'true',
                                   '--manifest-saved', 'true', '--ac-writes', '3',
                                   '--build-ok', 'true', '--thinlto-base', 'a' * 64,
                                   '--thinlto-check', 'identical', '--thinlto-archive', 'true')
        self.assertEqual(status, 0)
        self.assertEqual(json.loads(out)['manifest'], True)
        outputs = self.outputs()
        self.assertEqual((outputs['should-publish'], outputs['thinlto-publish'],
                          outputs['thinlto-reset']), ('true', 'true', 'false'))
        status, _, _ = self.main('decide', '--mode', 'write', '--cas-mismatches', '-1')
        self.assertEqual(status, 1)
        state = self.path / 'state.json'
        state.write_text(json.dumps({'mode': 'read', 'cas_mismatch': 0, 'unknown': 1}))
        status, out, _ = self.main('decide', '--state', str(state))
        self.assertEqual((status, json.loads(out)['reason']), (0, 'read-only build'))

    def test_run_off(self):
        status, _, _ = self.main('run', '--platform', 'windows', '--mode', 'read', '--slot',
                                 'win-x64-official', '--', sys.executable, '-c',
                                 'import os, sys; sys.exit(0 if os.environ["ZELIUM_REAPI_MODE"]'
                                 ' == "off" else 3)', ZELIUM_CACHE_ENDPOINT=None)
        self.assertEqual(status, 0)
        self.assertEqual(self.outputs()['cache-mode'], 'off')

    def test_publish_manifest(self):
        manifest = self.path / 'ac.new.zst'
        manifest.write_bytes(b'manifest')
        digest = hashlib.sha256(b'manifest').hexdigest()
        args = ['--manifest', str(manifest), '--expected-sha256', digest, '--slot', SLOT,
                '--mode', 'write', *self.proxy_args()]
        status, out, err = self.main('inspect-manifest', *args)
        self.assertEqual(status, 0, err)
        checked = Path(self.outputs()['manifest'])
        self.assertEqual(checked.read_bytes(), b'manifest')
        status, _, err = self.main('publish-manifest', '--manifest', str(checked),
                                   '--expected-sha256', digest, '--slot', SLOT, '--mode', 'write',
                                   *self.proxy_args())
        self.assertEqual(status, 0, err)
        self.assertIn(f'Published: `pushed slot={SLOT}', (self.path / 'summary.md').read_text())
        self.assertFalse((self.path / 'state' / 'pki').exists())
        status, _, err = self.main('publish-manifest', '--manifest', str(checked),
                                   '--expected-sha256', digest, '--slot', SLOT, '--mode', 'read',
                                   *self.proxy_args())
        self.assertEqual(status, 1)
        self.assertIn('not write', err)
        # A binary that is not the one its job built never runs.
        status, _, err = self.main('inspect-manifest', '--manifest', str(checked),
                                   '--expected-sha256', digest, '--slot', SLOT, '--mode', 'write',
                                   '--proxy', str(self.binary), '--proxy-sha256', '0' * 64)
        self.assertEqual(status, 1)
        self.assertIn('binary mismatch', err)

    def test_publish_file_compares_the_base(self):
        from zelium_ci.thinlto import archive as archives
        archive = self.path / 'archive'
        digest = hashlib.sha256(b'archive').hexdigest()
        base = 'c' * 64
        legacy = hashlib.sha256(archives.RESET_MARKER).hexdigest()
        own_marker = hashlib.sha256(archives.reset_marker('s.thinlto')).hexdigest()
        other_marker = hashlib.sha256(archives.reset_marker('t.thinlto')).hexdigest()
        revoked = self.path / 'revoked.txt'
        revoked.write_text(f'# revoked\n{"e" * 64}\n')
        cases = (
            # (base, the slot's file, extra options, published)
            (base, {'s.thinlto': base}, [], True),
            (base, {'s.thinlto': 'd' * 64}, [], False),
            (base, {}, [], False),
            (base, {'stat_fail': True}, [], False),
            # A cold link stats too: it replaces only nothing usable.
            ('cold', {}, [], True),
            ('cold', {'s.thinlto': legacy}, [], True),
            ('cold', {'s.thinlto': own_marker}, [], True),
            ('cold', {'s.thinlto': other_marker}, [], False),
            ('cold', {'s.thinlto': 'd' * 64}, [], False),
            ('cold', {'s.thinlto': 'e' * 64}, [], False),
            ('cold', {'s.thinlto': 'e' * 64}, ['--revoked-file', str(revoked)], True),
            ('cold', {'s.thinlto': 'e' * 64}, ['--revoked-digest', 'E' * 64], True),
            ('cold', {'stat_fail': True}, [], False),
        )
        for base_, stat, extra, published in cases:
            with self.subTest(base=base_, stat=stat, extra=extra):
                archive.write_bytes(b'archive')
                config = {'stat_fail': True} if stat.get('stat_fail') else {'stat': stat}
                self.fake.configure(config)
                status, _, err = self.main('publish-file', '--file', str(archive),
                                           '--expected-sha256', digest, '--slot', 's.thinlto',
                                           '--base', base_, '--mode', 'write', *extra,
                                           *self.proxy_args())
                self.assertEqual(status, 0, err)
                self.assertTrue(self.fake.calls('stat-file'))
                self.assertEqual(bool(self.fake.calls('push-file')), published)
                self.fake.record.unlink(missing_ok=True)
        # A revocation list that does not read fails the job.
        revoked.write_text('not a digest\n')
        archive.write_bytes(b'archive')
        status, _, err = self.main('publish-file', '--file', str(archive), '--expected-sha256',
                                   digest, '--slot', 's.thinlto', '--base', 'cold', '--mode',
                                   'write', '--revoked-file', str(revoked), *self.proxy_args())
        self.assertEqual(status, 1)
        self.assertIn('revoked', err)
        self.assertEqual(self.fake.calls('push-file'), [])

    def test_reset_file(self):
        from zelium_ci.thinlto import archive
        status, _, err = self.main('reset-file', '--slot', 's.thinlto', '--mode', 'write',
                                   *self.proxy_args())
        self.assertEqual(status, 0, err)
        push = self.fake.calls('push-file')[0]['args']
        self.assertEqual(push[push.index('-slot') + 1], 's.thinlto')
        # The marker is the one `thinlto reset-marker` wrote for the attestation, or none.
        marker = hashlib.sha256(archive.reset_marker('s.thinlto')).hexdigest()
        self.fake.record.unlink()
        status, _, err = self.main('reset-file', '--slot', 's.thinlto', '--mode', 'write',
                                   '--expected-sha256', marker, *self.proxy_args())
        self.assertEqual((status, len(self.fake.calls('push-file'))), (0, 1), err)
        self.fake.record.unlink()
        other = hashlib.sha256(archive.reset_marker('t.thinlto')).hexdigest()
        status, _, err = self.main('reset-file', '--slot', 's.thinlto', '--mode', 'write',
                                   '--expected-sha256', other, *self.proxy_args())
        self.assertEqual(status, 1)
        self.assertIn('not the one attested', err)
        self.assertEqual(self.fake.calls('push-file'), [])
        status, _, err = self.main('reset-file', '--slot', 's.thinlto', '--mode', 'read',
                                   *self.proxy_args())
        self.assertEqual(status, 1)
        self.assertIn('not write', err)
        self.fake.configure({'push_fail': True})
        status, _, err = self.main('reset-file', '--slot', 's.thinlto', '--mode', 'write',
                                   *self.proxy_args())
        self.assertEqual(status, 1)
        self.assertIn('could not reset', err)

    def test_one_reset_marker(self):
        """What reset-file writes is what builds take for a reset slot"""
        from zelium_ci.thinlto import archive
        self.assertIs(cache.THINLTO_RESET_MARKER, archive.RESET_MARKER)
        self.assertIs(cache.thinlto_reset_marker, archive.reset_marker)
        self.assertEqual(cache.THINLTO_MAX_SIZE, archive.MAX_ARCHIVE)

    def test_publish_options_are_the_commands_own(self):
        manifest = self.path / 'ac.new.zst'
        manifest.write_bytes(b'manifest')
        digest = hashlib.sha256(b'manifest').hexdigest()
        common = ['--manifest', str(manifest), '--expected-sha256', digest, '--slot', SLOT]
        for argv in (['publish-manifest', *common, '--mode', 'write', '--output', 'x'],
                     ['inspect-manifest', *common, '--mode', 'write', '--output', 'bad name'],
                     ['inspect-manifest', *common, '--mode', 'rw'],
                     ['reset-file', '--slot', SLOT],
                     ['reset-file', '--slot', SLOT, '--mode', 'write', '--marker', 'x']):
            with self.subTest(argv=argv), support.captured(), \
                    self.assertRaises(SystemExit) as raised:
                cache.main(argv)
            self.assertEqual(raised.exception.code, 2)

    def test_pull_manifests(self):
        self.fake.configure({'pulls': {SLOT: {'result': 'pulled', 'content': 'base'}}})
        status, out, err = self.main('pull-manifests', '--platform', 'linux', '--mode', 'read',
                                     '--slot', SLOT, '--gh', str(self.path / 'no-gh'),
                                     *self.proxy_args())
        self.assertEqual(status, 0, err)
        result = json.loads(out[out.index('{'):])
        # gh cannot run here: nothing can be verified, and nothing is loaded.
        self.assertEqual((result['base'], result['manifest']), ('unchecked', None))
        self.assertFalse((self.path / 'state' / 'pki').exists())
        self.fake.configure({'pulls': {SLOT: {'result': 'security'}}})
        status, _, err = self.main('pull-manifests', '--platform', 'linux', '--mode', 'read',
                                   '--slot', SLOT, *self.proxy_args())
        self.assertEqual(status, 1)
        self.assertIn('SECURITY', err)

    def test_epoch_and_revocation_options(self):
        self.fake.configure({'pulls': {SLOT: {'result': 'missing'}}})
        common = ['pull-manifests', '--platform', 'linux', '--mode', 'read', '--slot', SLOT,
                  '--gh', str(self.path / 'no-gh'), *self.proxy_args()]
        revoked = self.path / 'revoked.txt'
        revoked.write_text('# none yet\n')
        # An unset repository variable is no epoch; 0 accepts the slot as it is named.
        for extra in (['--min-epoch', ''], ['--min-epoch', '0'], ['--revoked-file', str(revoked)],
                      ['--revoked-file', str(self.path / 'none'), '--revoked-file-optional']):
            with self.subTest(extra=extra):
                status, _, err = self.main(*common, *extra)
                self.assertEqual(status, 0, err)
        for extra, message in ((['--min-epoch', '1'], 'below the oldest accepted'),
                               (['--revoked-file', str(self.path / 'none')], 'no revocation file')):
            with self.subTest(extra=extra):
                status, _, err = self.main(*common, *extra)
                self.assertEqual(status, 1)
                self.assertIn(message, err)
        for value in ('-1', 'x', '1.5'):
            with self.subTest(value=value), support.captured(), \
                    self.assertRaises(SystemExit) as raised:
                cache.main([*common, '--min-epoch', value])
            self.assertEqual(raised.exception.code, 2)


if __name__ == '__main__':
    unittest.main()
