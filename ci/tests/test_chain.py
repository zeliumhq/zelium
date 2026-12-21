import argparse
import hashlib
import itertools
import json
import os
import re
import shlex
import shutil
import subprocess
import unittest
import unittest.mock

import support
from zelium_ci import chain, cli, platforms
from zelium_ci.thinlto import policy

PINS = {
    'actions/checkout': '11d5960a326750d5838078e36cf38b85af677262 # v4.4.0',
    'actions/setup-go': 'd8cbb8045d7f43706b9177cceb36c1f91a6644d5 # v7.1.0',
    'actions/download-artifact': 'd3f86a106a0bac45b974a628896c90dbdf5c8093 # v4.3.0',
    'actions/attest-build-provenance': '4d101475d8b20a2381f78447822ac1eab6504dd8 # v4.2.2',
    'actions/upload-artifact': 'ea165f8d65b6e75b540449e92b4886f43607fa02 # v4.6.2',
}
PIN_FILE = ''.join(f'      - uses: {action}@{ref}\n' for action, ref in PINS.items())


# --- A YAML reader for what chain.py writes: block mappings and sequences, plain, quoted and
# block scalars, flow sequences of plain scalars, comments, anchors and aliases. Anything else,
# such as a plain scalar that YAML reads as something other than text, is an error. ---

class YamlError(ValueError):
    pass


INDICATORS = tuple('!&*%@`{|>[]#,?') + ('- ',)


def indent_of(line):
    return len(line) - len(line.lstrip(' '))


def plain(text, number):
    if text.startswith(INDICATORS) or ': ' in text or text.endswith(':') or ' #' in text:
        raise YamlError(f'line {number}: not a plain scalar: {text!r}')
    return text


def scalar(text, number):
    text = text.strip()
    if text.startswith("'"):
        match = re.fullmatch(r"'((?:[^']|'')*)'(\s+#.*)?", text)
        if not match:
            raise YamlError(f'line {number}: bad single-quoted scalar {text!r}')
        return match[1].replace("''", "'")
    if text.startswith('"'):
        match = re.fullmatch(r'"((?:[^"\\]|\\.)*)"(\s+#.*)?', text)
        if not match:
            raise YamlError(f'line {number}: bad double-quoted scalar {text!r}')
        return json.loads(f'"{match[1]}"')
    if text.startswith('['):
        if not text.endswith(']'):
            raise YamlError(f'line {number}: bad flow sequence {text!r}')
        inner = text[1:-1].strip()
        return [plain(item.strip(), number) for item in inner.split(',')] if inner else []
    text = re.sub(r'\s+#.*$', '', text)
    return plain(text, number)


class Reader:

    def __init__(self, text):
        self.lines = text.split('\n')
        self.pos = 0
        self.anchors = {}

    def skip(self):
        while self.pos < len(self.lines) and (
                not self.lines[self.pos].strip() or self.lines[self.pos].lstrip().startswith('#')):
            self.pos += 1

    def peek(self):
        self.skip()
        return self.lines[self.pos] if self.pos < len(self.lines) else None

    def document(self):
        node = self.block(0)
        if self.peek() is not None:
            raise YamlError(f'line {self.pos + 1}: unexpected {self.lines[self.pos]!r}')
        return node

    def block(self, minimum):
        line = self.peek()
        if line is None or indent_of(line) < minimum:
            raise YamlError(f'line {self.pos + 1}: a block expected')
        if line.lstrip().startswith('- ') or line.strip() == '-':
            return self.sequence(indent_of(line))
        return self.mapping(indent_of(line))

    def value(self, rest, indent, number):
        """The value after 'key:' or '- ' on line number, its block at more than indent"""
        anchor = None
        if rest.startswith('&'):
            anchor, _, rest = rest[1:].partition(' ')
            rest = rest.strip()
        if rest.startswith('*'):
            if rest[1:] not in self.anchors:
                raise YamlError(f'line {number}: unknown alias {rest}')
            return self.anchors[rest[1:]]
        if rest in ('|', '|-', '>', '>-'):
            node = self.block_scalar(rest, indent)
        elif rest:
            node = scalar(rest, number)
        else:
            node = self.block(indent + 1)
        if anchor:
            self.anchors[anchor] = node
        return node

    def sequence(self, indent):
        items = []
        while (line := self.peek()) is not None and indent_of(line) == indent \
                and (line.lstrip().startswith('- ') or line.strip() == '-'):
            number = self.pos + 1
            rest = line.strip()[1:].strip()
            if re.match(r'[A-Za-z0-9_-]+:( |$)', rest):
                # '- key: value': a mapping whose first key is on the item's line.
                self.lines[self.pos] = ' ' * (indent + 2) + rest
                items.append(self.mapping(indent + 2))
                continue
            self.pos += 1
            items.append(self.value(rest, indent, number))
        return items

    def mapping(self, indent):
        result = {}
        while (line := self.peek()) is not None and indent_of(line) == indent:
            number = self.pos + 1
            if line.lstrip().startswith('- '):
                break
            match = re.fullmatch(r'([A-Za-z0-9_.-]+):(?: (.*))?', line.strip())
            if not match:
                raise YamlError(f'line {number}: not a key: {line!r}')
            key = match[1]
            if key in result:
                raise YamlError(f'line {number}: {key} twice')
            self.pos += 1
            rest = re.sub(r'^#.*', '', (match[2] or '').strip())
            if not rest:
                following = self.peek()
                if following is None or indent_of(following) <= indent:
                    result[key] = None
                    continue
            result[key] = self.value(rest, indent, number)
        line = self.peek()
        if line is not None and indent_of(line) > indent:
            raise YamlError(f'line {self.pos + 1}: unexpected indentation')
        return result

    def block_scalar(self, style, indent):
        lines, block = [], None
        while self.pos < len(self.lines):
            line = self.lines[self.pos]
            if line.strip():
                if indent_of(line) <= indent:
                    break
                block = indent_of(line) if block is None else block
                if indent_of(line) < block:
                    raise YamlError(f'line {self.pos + 1}: block scalar indentation')
                lines.append(line[block:])
            else:
                lines.append('')
            self.pos += 1
        while lines and not lines[-1]:
            lines.pop()
        if style.startswith('|'):
            return '\n'.join(lines) + ('' if style == '|-' else '\n')
        return ' '.join(lines) + ('' if style == '>-' else '\n')


def load(text):
    return Reader(text).document()


# --- The chains. ---

def generated(platform, jobs=None):
    return chain.generate(platform, jobs, PINS)


def expressions(node):
    """Every string in a node"""
    if isinstance(node, dict):
        for value in node.values():
            yield from expressions(value)
    elif isinstance(node, list):
        for value in node:
            yield from expressions(value)
    elif isinstance(node, str):
        yield node


def needs_of(job):
    needs = job.get('needs') or []
    return [needs] if isinstance(needs, str) else needs


EXPRESSION_TOKEN = re.compile(r"\s*(?:(?P<string>'(?:[^']|'')*')|(?P<op>&&|\|\||==|!=|!|\(|\))"
                              r"|(?P<name>[A-Za-z_][A-Za-z0-9_.-]*))")


def evaluate(expression, context):
    """The value of a ${{ }} expression of string literals, true, false, context's names, !, ==,
    !=, && and || with GitHub's semantics (&& and || give an operand; '' and false are falsy)"""
    text = expression.strip()
    if text.startswith('${{') and text.endswith('}}'):
        text = text[3:-2]
    text, python, values, pos = text.strip(), [], {}, 0
    while pos < len(text):
        match = EXPRESSION_TOKEN.match(text, pos)
        if not match:
            raise AssertionError(f'cannot evaluate {expression!r} from {text[pos:]!r}')
        pos = match.end()
        if match['string'] is not None:
            python.append(repr(match['string'][1:-1].replace("''", "'")))
        elif match['op']:
            python.append({'&&': ' and ', '||': ' or ', '!': ' not '}.get(match['op'],
                                                                          match['op']))
        elif match['name'] in ('true', 'false'):
            python.append(str(match['name'] == 'true'))
        else:
            name = f'v{len(values)}'
            values[name] = context[match['name']]
            python.append(name)
    return eval(''.join(python), {'__builtins__': {}}, values)  # pylint: disable=eval-used


class ReaderTest(unittest.TestCase):

    def test_reads_what_the_chains_use(self):
        text = ('a: &x\n  b: "q \\"c\\""\n  c: [d, e]\n  f: |\n    one\n\n    two\n'
                'g: *x\nh:\n  - &y\n    i: j # note\n  - *y\n  - k: >-\n      l\n      m\n'
                "n: 'it''s'\n")
        self.assertEqual(load(text), {
            'a': {'b': 'q "c"', 'c': ['d', 'e'], 'f': 'one\n\ntwo\n'},
            'g': {'b': 'q "c"', 'c': ['d', 'e'], 'f': 'one\n\ntwo\n'},
            'h': [{'i': 'j'}, {'i': 'j'}, {'k': 'l m'}], 'n': "it's"})

    def test_refuses_what_github_would_read_otherwise(self):
        for text in ('a: !cancelled()\n', 'a: b: c\n', 'a: *nope\n', 'a: 1\na: 2\n',
                     'a:\n    b: 1\n  c: 2\n', 'a: [x, y\n', 'a: {b: c}\n'):
            with self.assertRaises(YamlError, msg=text):
                load(text)


class ChainTest(unittest.TestCase):

    def check_common(self, platform, workflow, jobs, build_ids, sign_ids, number,
                     sign_needs=lambda build: [build]):
        text = generated(platform)
        self.assertEqual(text, generated(platform), 'the output is not deterministic')
        self.assertTrue(text.startswith(f'# Generated by `python3 ci/zelium_ci chain '
                                        f'--platform {platform}`'))
        # Each job that runs reapi-trust-proxy builds it: no binary or digest of it goes from one
        # job to another.
        self.assertIsNone(re.search(r'outputs\.proxy|proxy-sha256:|zelium-proxy-', text))
        self.assertEqual(text.count('proxy build'), 2)
        self.assertNotIn('ZELIUM_REPO_TOKEN', text)
        self.assertNotIn('@PIN', text)
        self.assertIsNone(re.search(r'%[A-Z][A-Z0-9_]*%', text))
        self.assertEqual(set(workflow['jobs']), set(jobs))
        all_jobs = workflow['jobs']
        for job_id, job in all_jobs.items():
            with self.subTest(job=job_id):
                needs = needs_of(job)
                self.assertTrue(set(needs) <= set(all_jobs), needs)
                referenced = set()
                for value in expressions(job):
                    referenced |= set(re.findall(r'needs\.([A-Za-z0-9_-]+)\.', value))
                self.assertTrue(referenced <= set(needs), (referenced, needs))
                for step in job.get('steps') or []:
                    uses = step.get('uses', '')
                    if uses and not uses.startswith('./'):
                        self.assertRegex(uses, r'^[a-z-]+/[a-z-]+@[0-9a-f]{40}$')
                # id-token and attestations: write only where no build code runs, on GitHub's
                # runners.
                permissions = job.get('permissions') or {}
                if 'write' in (permissions.get('id-token'), permissions.get('attestations')):
                    self.assertIn(job_id, sign_ids)
                    self.assertEqual(job['runs-on'], 'ubuntu-latest')
                    self.assertFalse(any(step.get('uses', '').startswith('./')
                                         and step.get('uses') != './.github/actions/zelium-ci'
                                         for step in job.get('steps') or []))
                # The cache's secrets: unconditional only in the jobs that sign; the build
                # jobs get them only when the build uses the cache.
                for value in expressions(job):
                    for match in re.finditer(r'secrets\.(ZELIUM_CACHE_[A-Z_]+)', value):
                        if job_id in sign_ids:
                            continue
                        self.assertRegex(value, r"!= 'off' && secrets\.ZELIUM_CACHE_[A-Z_]+ "
                                                r"\|\| ''", job_id)
        self.assertNotIn('id-token: write', text.split('\njobs:\n')[0])
        # The chain: each build job after the one before and its signing job; manifests by
        # number.
        for n, (build, sign) in enumerate(zip(build_ids, sign_ids), 1):
            with self.subTest(build=build):
                self.assertEqual(all_jobs[build]['env'][number], str(n))
                self.assertEqual(all_jobs[sign]['env'][number], str(n))
                self.assertEqual(needs_of(all_jobs[sign]), sign_needs(build))
                self.assertEqual(all_jobs[sign]['environment'], 'cache-write')
                download = [step for step in all_jobs[sign]['steps']
                            if 'download-artifact' in step.get('uses', '')][0]
                self.assertEqual(download['with']['name'],
                                 f'zelium-cache-manifest-${{{{ inputs.arch }}}}-${{{{ env.{number} }}}}')
                check = [step for step in all_jobs[sign]['steps']
                         if step.get('name') == 'Check the manifest'][0]
                self.assertEqual(check['env']['SHA256'],
                                 "${{ join(needs.*.outputs.manifest-sha256, '') }}")
                if n > 1:
                    self.assertEqual(set(needs_of(all_jobs[build])),
                                     {'setup', build_ids[n - 2], sign_ids[n - 2]})
                outputs = all_jobs[build]['outputs']
                for name in ('tree-sha256', 'manifest-sha256', 'thinlto-sha256', 'thinlto-base',
                             'thinlto-base-out', 'thinlto-verdict'):
                    self.assertIn(name, outputs)
        # What thinlto plan counts.
        thinlto = all_jobs['thinlto']
        self.assertEqual(thinlto['name'], policy.PUBLISH_JOB)
        self.assertEqual(thinlto['environment'], 'cache-write')
        # The reset marker is attested before it goes in, and the publish turns revoked files
        # down.
        uses = [step.get('uses', step.get('name')) for step in thinlto['steps']]
        marker = uses.index('Write the reset marker')
        self.assertIn('attest-build-provenance', uses[marker + 1])
        self.assertEqual(uses[marker + 2], 'Reset the ThinLTO cache')
        self.assertIn('--revoked-file "$ZELIUM_CI/revoked.txt"',
                      thinlto['steps'][uses.index('Publish the ThinLTO cache')]['run'])
        # Every build job takes what the link started from from the job before, and the cache's
        # epoch.
        for build in build_ids:
            step = [step for step in all_jobs[build]['steps']
                    if step.get('id') in ('build', 'stage')][0]
            self.assertEqual(step['with']['thinlto-base-in'],
                             "${{ join(needs.*.outputs.thinlto-base-out, '') }}")
            self.assertEqual(step['with']['cache-min-epoch'],
                             '${{ env.ZELIUM_CACHE_MIN_EPOCH }}')
        self.assertEqual(workflow['env']['ZELIUM_CACHE_MIN_EPOCH'],
                         "${{ vars.ZELIUM_CACHE_MIN_EPOCH || '0' }}")
        self.assertIn("format('_e{0}', vars.ZELIUM_CACHE_MIN_EPOCH)",
                      workflow['env']['ZELIUM_CACHE_SLOT'])
        # The smoke test after the packages, not after the ThinLTO cache's publishing.
        smoke = all_jobs['smoke']
        if platform == 'macos':
            self.assertEqual(smoke['steps'][-1]['uses'], './.github/actions/smoke')
        else:
            self.assertEqual(smoke['uses'], './.github/workflows/smoke.yml')
        self.assertNotIn('thinlto', needs_of(smoke))
        self.assertIn('inputs.smoke', smoke['if'])
        names = [step.get('name') for step in thinlto['steps']]
        self.assertIn(policy.VERDICT_PASSED, names)
        self.assertIn(policy.VERDICT_DIFFER, names)
        self.assertIn(f'thinlto check --platform {platform}', text)
        self.assertEqual(workflow['on']['workflow_call']['outputs']['packages-sha256']['value']
                         .count('packages-sha256'), 14 if platform == 'windows' else 1)

    def test_linux(self):
        workflow = load(generated('linux'))
        parts = [f'build_part_{n}' for n in range(1, 5)]
        signs = [f'cache_part_{n}' for n in range(1, 5)]
        self.check_common('linux', workflow, ['setup', *parts, *signs, 'thinlto_check',
                                              'package', 'smoke', 'gate', 'gpg_sign', 'attest',
                                              'thinlto', 'cleanup'],
                          parts, signs + ['thinlto', 'attest'], 'ZELIUM_PART',
                          sign_needs=lambda build: ['setup', build])
        text = generated('linux')
        jobs = workflow['jobs']
        # Part 1 prepares the tree where it builds it, after setup and only on one of GitHub's
        # standard labels: the sources and the builder image (into Docker: no file to hand on)
        # in that job, then the build action, which takes no step.
        first = jobs['build_part_1']
        self.assertEqual(needs_of(first), ['setup'])
        self.assertEqual(' '.join(first['if'].split()),
                         "!cancelled() && needs.setup.result == 'success' && contains(fromJSON("
                         "'[\"ubuntu-latest\",\"ubuntu-24.04\",\"ubuntu-22.04\"]'), "
                         "inputs.runs-on)")
        steps = first['steps']
        self.assertEqual([step['uses'].split('@')[0] for step in steps],
                         ['actions/checkout', './.github/actions/sources',
                          './.github/actions/builder-image', './.github/actions/build'])
        self.assertEqual([step.get('if') for step in steps],
                         [None, "env.ZELIUM_PART == '1'", "env.ZELIUM_PART == '1'", None])
        self.assertEqual(steps[1]['with'], {'zelium-ref': '${{ inputs.zelium-ref }}'})
        self.assertEqual(steps[2]['with'], {'outputs': 'type=docker',
                                            'no-cache': "${{ env.RELEASE_BUILD == 'true' }}"})
        build = steps[3]['with']
        self.assertNotIn('step', build)
        self.assertEqual(build['pgo'], '${{ inputs.pgo }}')
        self.assertEqual(build['final'], "${{ env.ZELIUM_PART == '4' }}")
        self.assertEqual(build['in-part-check'], 'true')
        # Every build but a repro one, a release included, loads the warm-up's manifests of the
        # tree's Helium (auto), which `cache run` verifies; a repro build loads none.
        self.assertEqual(build['cache-warm-key'], "${{ !inputs.repro && 'auto' || '' }}")
        for repro, release, check in itertools.product((False, True), repeat=3):
            context = {'inputs.repro': repro, 'inputs.release-build': release,
                       'inputs.release-check': check, 'inputs.zelium-ref': ''}
            context['env.RELEASE_BUILD'] = evaluate(workflow['env']['RELEASE_BUILD'], context)
            with self.subTest(repro=repro, release=release, check=check):
                self.assertEqual(context['env.RELEASE_BUILD'],
                                 'true' if (release or check) and not repro else 'false')
                self.assertEqual(evaluate(build['cache-warm-key'], context),
                                 '' if repro else 'auto')
        # The later parts alias those steps, and skip what only part 1 does. No job hands on a
        # tree or builder image that a build action did not report.
        for part in parts[1:]:
            self.assertIs(jobs[part]['steps'], steps)
        for action in ('sources', 'builder-image'):
            self.assertEqual(text.count(f'./.github/actions/{action}\n'), 1, action)
        self.assertNotIn('./.github/actions/upload-artifact', text)
        self.assertNotIn('prepare', ' '.join(expressions(jobs)))
        # The tree and what the link starts from come from the only job of needs with those
        # outputs: none for part 1 ('' in the joins), the part before for every other.
        self.assertEqual(build['tree-sha256'], "${{ join(needs.*.outputs.tree-sha256, '') }}")
        for n, part in enumerate(parts, 1):
            for output in ('tree-sha256', 'thinlto-base-out'):
                with self.subTest(part=part, output=output):
                    self.assertEqual([job for job in needs_of(jobs[part])
                                      if output in (jobs[job].get('outputs') or {})],
                                     [f'build_part_{n - 1}'] if n > 1 else [])
        self.assertIn('"docker-image-$ARCH"', jobs['cleanup']['steps'][-1]['run'])
        self.assertEqual(needs_of(jobs['attest']), ['setup', 'package', 'gate'])
        self.assertIn("needs.gate.outputs.ok == 'true'", jobs['attest']['if'])
        self.assertTrue(jobs['cache_part_1']['continue-on-error'])
        # The trust check before the CI package of the pinned zelium loads; the cache's
        # credentials, its writing and the signing jobs only for a zelium on main.
        setup = jobs['setup']['steps']
        self.assertEqual(setup[0]['with'], {'persist-credentials': 'false'})
        self.assertEqual(setup[1]['id'], 'zelium')
        self.assertEqual(setup[2]['uses'], './.github/actions/zelium-ci')
        self.assertIn("--legacy-job 'Check the ThinLTO cache'", setup[3]['run'])
        self.assertEqual(jobs['setup']['outputs']['trusted-zelium'],
                         '${{ steps.zelium.outputs.trusted }}')
        trusted = "needs.setup.outputs.trusted-zelium == 'true'"
        self.assertIn(trusted, build['cache'])
        self.assertIn(trusted, build['cache-client-key'])
        for job_id in (*signs, 'thinlto', 'gpg_sign', 'attest'):
            self.assertIn(trusted, ' '.join(jobs[job_id]['if'].split()), job_id)
        # The thinlto job publishes while the packages are made; thinlto_check only compares
        # what no part did.
        self.assertNotIn('package', needs_of(jobs['thinlto']))
        self.assertIn("join(needs.*.outputs.thinlto-verdict, '') == ''", jobs['thinlto_check']['if'])
        # The GPG key: only in gpg_sign, in the environment release, which runs no build code and
        # signs the tarball it checked against the package job's checksums.
        package = jobs['package']['steps'][1]
        self.assertEqual(set(package['with']), {'tree-sha256'})
        for job_id, job in jobs.items():
            if job_id != 'gpg_sign':
                self.assertNotIn('GPG_', json.dumps(job), job_id)
        sign = jobs['gpg_sign']
        self.assertEqual(sign['environment'], 'release')
        self.assertEqual(sign['runs-on'], 'ubuntu-latest')
        self.assertEqual(needs_of(sign), ['setup', 'package', 'gate'])
        self.assertIn('!inputs.release-check', sign['if'])
        self.assertIn("needs.gate.outputs.ok == 'true'", sign['if'])
        self.assertFalse([step['uses'] for step in sign['steps'] if step.get('uses', '')
                          .startswith('./') and step['uses'] != './.github/actions/zelium-ci'])
        names = [step.get('name') for step in sign['steps']]
        self.assertLess(names.index('Check the tarball'), names.index('Sign the tarball'))
        self.assertEqual(workflow['on']['workflow_call']['outputs']['signatures-sha256']['value'],
                         '${{ jobs.gpg_sign.outputs.signatures-sha256 }}')

    def test_windows(self):
        workflow = load(generated('windows'))
        stages = [f'stage-{n}' for n in range(1, 13)]
        signs = [f'cache-{n}' for n in range(1, 13)]
        self.check_common('windows', workflow, ['setup', *stages, *signs, 'package',
                                                'incomplete', 'gate', 'sign', 'repack',
                                                'sign-installers', 'smoke', 'thinlto',
                                                'delete-tree'],
                          stages, signs + ['thinlto'], 'ZELIUM_STAGE')
        jobs = workflow['jobs']
        setup = jobs['setup']['steps']
        self.assertEqual(setup[0]['with'], {'persist-credentials': 'false'})
        self.assertEqual(setup[1]['uses'], './.github/actions/zelium-ci')
        self.assertIs(jobs['cache-7']['steps'], jobs['cache-1']['steps'])  # an alias
        self.assertEqual(jobs['incomplete']['needs'], 'stage-12')
        # Signing credentials only in the two signing jobs, in the environment release, which
        # run no build code: neither the tree nor the build's actions.
        for job_id, job in jobs.items():
            text = json.dumps(job)
            if job_id not in ('sign', 'sign-installers'):
                self.assertNotIn('AZURE_', text, job_id)
                self.assertNotIn('PFX', text, job_id)
            if job_id != 'sign':
                self.assertNotIn('EVS_', text, job_id)
        for job_id in ('sign', 'sign-installers'):
            job = jobs[job_id]
            self.assertEqual(job['environment'], 'release')
            self.assertEqual(job['permissions'], {'contents': 'read'})
            self.assertIn('!inputs.release-check', job['if'])
            self.assertIn("needs.gate.outputs.ok == 'true'", job['if'])
            uses = [step['uses'] for step in job['steps'] if step.get('uses', '').startswith('./')]
            self.assertEqual(uses, ['./.github/actions/zelium-ci', './.github/actions/sign'])
            names = [step.get('name') or step.get('uses') for step in job['steps']]
            check = [n for n, name in enumerate(names) if name.startswith('Check the')][0]
            self.assertLess(check, names.index('./.github/actions/sign'))
        self.assertEqual(jobs['sign']['steps'][-3]['with']['azure-client-secret'],
                         '${{ secrets.AZURE_CLIENT_SECRET }}')
        self.assertEqual(needs_of(jobs['repack']), [*stages, 'sign'])
        self.assertNotIn('environment', jobs['repack'])
        self.assertEqual(jobs['package']['steps'][-1]['with'],
                         {'arch': '${{ inputs.arch }}', 'prepare-signing': '${{ env.SIGNING }}'})
        self.assertEqual(jobs['package']['outputs']['unsigned-pe-sha256'],
                         '${{ steps.package.outputs.unsigned-pe-sha256 }}')
        self.assertIn("!inputs.release-check", workflow['env']['SIGNING'])
        stage = jobs['stage-1']['steps'][3]['with']
        self.assertEqual(stage['package-allowed'], "${{ env.SIGNING != 'true' }}")
        # Every build but a repro one, a release included, loads the warm-up's manifests of
        # warm-key, which `cache run` verifies; a build in a repro slot loads none.
        self.assertEqual(stage['cache-warm-key'],
                         "${{ inputs.repro-slot == '' && inputs.warm-key || '' }}")
        self.assertEqual(jobs['package']['steps'][3]['with']['cache-warm-key'],
                         stage['cache-warm-key'])
        key = '0.23.3.1-83f1451d2e01'
        for repro_slot, release, check, warm_key in itertools.product(
                ('', 'win-x64-repro-2ceb87c33'), (False, True), (False, True), ('', key)):
            context = {'inputs.repro-slot': repro_slot, 'inputs.release-build': release,
                       'inputs.release-check': check, 'inputs.warm-key': warm_key}
            with self.subTest(repro_slot=repro_slot, release=release, check=check,
                              warm_key=warm_key):
                self.assertEqual(evaluate(stage['cache-warm-key'], context),
                                 warm_key if repro_slot == '' else '')
        self.assertEqual(stage['cache-slot'], '${{ env.ZELIUM_CACHE_SLOT }}')
        self.assertIn('jobs.sign-installers.outputs.packages-sha256',
                      workflow['on']['workflow_call']['outputs']['packages-sha256']['value'])
        self.assertEqual(workflow['on']['workflow_call']['outputs']['thinlto-ok']['value'],
                         '${{ jobs.gate.outputs.ok }}')

    def test_macos(self):
        workflow = load(generated('macos'))
        parts = [f'build_part_{n}' for n in range(1, 9)]
        signs = [f'cache_part_{n}' for n in range(1, 9)]
        self.check_common('macos', workflow, ['setup', *parts, *signs, 'thinlto_check',
                                              'package', 'smoke', 'gate', 'gpg_sign', 'attest',
                                              'thinlto', 'cleanup'],
                          parts, signs + ['thinlto', 'attest'], 'ZELIUM_PART',
                          sign_needs=lambda build: ['setup', build])
        text = generated('macos')
        jobs = workflow['jobs']
        # Part 1 prepares the tree where it builds it, on the runner: no sources or builder-image
        # action, no container and no image handed on. It runs only on one of GitHub's macOS
        # labels; every build job runs on the one the caller chose.
        first = jobs['build_part_1']
        self.assertEqual(needs_of(first), ['setup'])
        self.assertEqual(' '.join(first['if'].split()),
                         "!cancelled() && needs.setup.result == 'success' && contains(fromJSON("
                         "'[\"macos-26-intel\",\"macos-26\"]'), inputs.runs-on)")
        self.assertEqual(chain.MACOS_RUNNERS, ('macos-26-intel', 'macos-26'))
        steps = first['steps']
        self.assertEqual([step['uses'].split('@')[0] for step in steps],
                         ['actions/checkout', './.github/actions/build'])
        for word in ('docker', 'builder-image', './.github/actions/sources', 'container'):
            self.assertNotIn(word, text)
        build = steps[1]['with']
        self.assertNotIn('step', build)
        self.assertEqual(build['zelium-ref'], '${{ inputs.zelium-ref }}')
        self.assertEqual(build['pgo'], '${{ inputs.pgo }}')
        self.assertEqual(build['final'], "${{ env.ZELIUM_PART == '8' }}")
        self.assertEqual(build['in-part-check'], 'true')
        self.assertEqual(build['tree-sha256'], "${{ join(needs.*.outputs.tree-sha256, '') }}")
        self.assertEqual(build['cache-warm-key'], "${{ !inputs.repro && 'auto' || '' }}")
        for repro, release, check in itertools.product((False, True), repeat=3):
            context = {'inputs.repro': repro, 'inputs.release-build': release,
                       'inputs.release-check': check, 'inputs.zelium-ref': ''}
            context['env.RELEASE_BUILD'] = evaluate(workflow['env']['RELEASE_BUILD'], context)
            with self.subTest(repro=repro, release=release, check=check):
                self.assertEqual(context['env.RELEASE_BUILD'],
                                 'true' if (release or check) and not repro else 'false')
                self.assertEqual(evaluate(build['cache-warm-key'], context),
                                 '' if repro else 'auto')
        for part in parts[1:]:
            self.assertIs(jobs[part]['steps'], steps)
        for job_id in (*parts, 'thinlto_check', 'package'):
            self.assertEqual(jobs[job_id]['runs-on'], '${{ inputs.runs-on }}', job_id)
        # The slot is the platform's, and differs from every other platform's.
        self.assertTrue(workflow['env']['ZELIUM_CACHE_SLOT'].startswith(
            f"${{{{ format('{platforms.get('macos').slot_prefix}-{{0}}-official"))
        for other in ('linux', 'windows'):
            self.assertNotEqual(platforms.get(other).slot_prefix,
                                platforms.get('macos').slot_prefix)
        # The trust check of Linux, before the CI package of the pinned zelium loads; every
        # job that writes the cache or signs only for a zelium on main. Both architectures
        # may publish a ThinLTO cache, each to its own slot.
        setup = jobs['setup']['steps']
        linux_setup = load(generated('linux'))['jobs']['setup']['steps']
        self.assertEqual(setup[1], linux_setup[1])
        self.assertEqual(setup[2]['uses'], './.github/actions/zelium-ci')
        self.assertNotIn('--legacy-job', setup[3]['run'])
        self.assertNotIn('inputs.arch', setup[3]['env']['ELIGIBLE'])
        trusted = "needs.setup.outputs.trusted-zelium == 'true'"
        self.assertIn(trusted, build['cache'])
        self.assertIn(trusted, build['cache-client-key'])
        for job_id in (*signs, 'thinlto', 'gpg_sign', 'attest'):
            self.assertIn(trusted, ' '.join(jobs[job_id]['if'].split()), job_id)
        self.assertNotIn('package', needs_of(jobs['thinlto']))
        self.assertIn("join(needs.*.outputs.thinlto-verdict, '') == ''",
                      jobs['thinlto_check']['if'])
        self.assertIn('"build-cache-$ARCH"', jobs['cleanup']['steps'][-1]['run'])
        # The smoke test: on a runner of the disk image's architecture, of the image the package
        # job reported, checked before it runs; no secret, nothing it may write.
        smoke = jobs['smoke']
        self.assertEqual(needs_of(smoke), ['package'])
        for arch, runner in (('arm64', 'macos-26'), ('x64', 'macos-26-intel')):
            self.assertEqual(evaluate(smoke['runs-on'], {'inputs.arch': arch}), runner)
        self.assertEqual([step.get('uses', step.get('name')).split('@')[0]
                          for step in smoke['steps']],
                         ['actions/checkout', './.github/actions/zelium-ci',
                          'actions/download-artifact', 'Check the disk image',
                          './.github/actions/smoke'])
        self.assertEqual(smoke['steps'][2]['with'], {'name': 'zelium-macos-${{ inputs.arch }}',
                                                     'path': 'dmg'})
        self.assertEqual(smoke['steps'][-1]['with'], {'arch': '${{ inputs.arch }}',
                                                      'dir': 'dmg'})
        self.assertNotIn('permissions', smoke)
        self.assertNotIn('secrets.', json.dumps(smoke))
        # The GPG key: only in gpg_sign, in the environment release, which runs no build code
        # and signs the disk image it checked against the package job's checksums.
        self.assertEqual(set(jobs['package']['steps'][1]['with']), {'tree-sha256'})
        for job_id, job in jobs.items():
            if job_id != 'gpg_sign':
                self.assertNotIn('GPG_', json.dumps(job), job_id)
        sign = jobs['gpg_sign']
        self.assertEqual(sign['environment'], 'release')
        self.assertEqual(sign['runs-on'], 'ubuntu-latest')
        self.assertEqual(sign['permissions'], {'contents': 'read'})
        self.assertEqual(needs_of(sign), ['setup', 'package', 'gate'])
        self.assertIn('!inputs.release-check', sign['if'])
        self.assertIn("github.ref == 'refs/heads/main'", sign['if'])
        self.assertIn("needs.gate.outputs.ok == 'true'", sign['if'])
        self.assertFalse([step['uses'] for step in sign['steps'] if step.get('uses', '')
                          .startswith('./') and step['uses'] != './.github/actions/zelium-ci'])
        names = [step.get('name') for step in sign['steps']]
        self.assertLess(names.index('Check the disk image'), names.index('Sign the disk image'))
        self.assertEqual(needs_of(jobs['attest']), ['setup', 'package', 'gate'])
        self.assertEqual(workflow['on']['workflow_call']['outputs']['signatures-sha256']['value'],
                         '${{ jobs.gpg_sign.outputs.signatures-sha256 }}')

    @unittest.skipIf(os.name == 'nt' or not shutil.which('bash'), 'needs bash')
    def test_macos_checks_the_disk_image(self):
        """The steps that check the package job's disk image before the smoke test, the
        signature and the attestation, run as a job runs them, on the name release.py expects"""
        from zelium_ci import release  # pylint: disable=import-outside-toplevel
        jobs = load(generated('macos'))['jobs']
        checks = {'smoke': [s for s in jobs['smoke']['steps']
                            if s.get('name') == 'Check the disk image'][0],
                  'gpg_sign': [s for s in jobs['gpg_sign']['steps']
                               if s.get('name') == 'Check the disk image'][0],
                  'attest': [s for s in jobs['attest']['steps']
                             if s.get('name') == 'Check the checksums'][0]}
        tag = release.release_tag('macos', '0.23.4.1', '6e9b17a' + '0' * 33)
        dmg = release.expected_files('macos', tag, ['arm64'])[0].packages[0]
        self.assertEqual(dmg, f'zelium_{tag}_arm64-macos.dmg')

        def run(job_id, files, checksums):
            with support.temporary_dir() as d:
                (d / 'dmg').mkdir()
                (d / 'temp').mkdir()
                for name, data in files.items():
                    (d / 'dmg' / name).write_bytes(data)
                env = {'PATH': os.environ['PATH'], 'RUNNER_TEMP': str(d / 'temp'),
                       'ZELIUM_CI': str(support.CI_DIR), 'CHECKSUMS': checksums}
                done = subprocess.run(['bash', '-e', '-c', checks[job_id]['run']], cwd=d,
                                      env=env, capture_output=True, text=True, check=False,
                                      timeout=60)
                return done.returncode, done.stdout + done.stderr

        data = b'a disk image'
        line = f'{hashlib.sha256(data).hexdigest()}  {dmg}'
        for job_id in checks:
            with self.subTest(job=job_id):
                code, log = run(job_id, {dmg: data}, line + '\n')
                self.assertEqual(code, 0, log)
                # A second line, no line or another name fails it; and where the job has the
                # image (attest never sees it), another image or one more file.
                bad = [({dmg: data}, line + '\n' + line.replace('arm64', 'x64')),
                       ({dmg: data}, ''),
                       ({dmg: data}, line.replace('-macos.dmg', '-macos.zip'))]
                if job_id != 'attest':
                    bad += [({dmg: b'another image'}, line),
                            ({dmg: data, 'extra.dmg': data}, line)]
                for files, checksums in bad:
                    code, log = run(job_id, files, checksums)
                    self.assertNotEqual(code, 0, (job_id, checksums, log))

    def test_signers_are_the_platforms(self):
        for platform, name in chain.FILES.items():
            self.assertEqual(platforms.get(platform).build_signer, name)

    def test_other_lengths(self):
        for platform in chain.GENERATORS:
            for jobs in (1, 2, 7):
                with self.subTest(platform=platform, jobs=jobs):
                    workflow = load(generated(platform, jobs))
                    builds = [job for job in workflow['jobs']
                              if re.fullmatch(r'(build_part_|stage-)[0-9]+', job)]
                    self.assertEqual(len(builds), jobs)
        for jobs in (0, chain.MAX_JOBS + 1):
            with self.assertRaises(chain.ChainError):
                generated('linux', jobs)
        with self.assertRaises(chain.ChainError):
            generated('solaris')

    def test_pins(self):
        with self.assertRaisesRegex(chain.ChainError, 'no pin for actions/setup-go'):
            chain.generate('linux', pins={k: v for k, v in PINS.items()
                                          if k != 'actions/setup-go'})
        other = PIN_FILE.replace('11d5960a', '0000000a')
        with self.assertRaisesRegex(chain.ChainError, 'pins actions/checkout'):
            chain.pins_of([('a.yml', PIN_FILE), ('b.yml', other)])
        self.assertEqual(chain.pins_of([('a.yml', PIN_FILE + '  - uses: ./local\n'
                                         '  - uses: a/b@v1\n')]), PINS)


# --- The zelium_ci commands the chains run, against the commands' own parsers. ---

RUNNER_TEMP = '/home/runner/work/_temp'
# What the runner sets in every job.
RUNNER_ENV = {'RUNNER_TEMP': RUNNER_TEMP, 'GITHUB_REPOSITORY': 'zeliumhq/zelium-windows',
              'GITHUB_RUN_ID': '12345678901', 'GITHUB_WORKSPACE': '/home/runner/work/x/x',
              'ZELIUM_CI': f'{RUNNER_TEMP}/zelium-ci/ci',
              'ZELIUM_CI_ROOT': f'{RUNNER_TEMP}/zelium-ci'}
# The values an expression of the chains' env can take, by the first pattern it matches. An
# expression that matches none fails the test: a new one needs its values here.
EXPRESSION_VALUES = (
    (r'^github\.token$', ['ghs_token']),
    (r'^secrets\.ZELIUM_CACHE_[A-Z_]+$', ['secret']),
    (r'^steps\.proxy\.outputs\.path$', [f'{RUNNER_TEMP}/zelium-proxy/reapi-trust-proxy']),
    (r'^steps\.proxy\.outputs\.sha256$', ['c' * 64]),
    (r'^steps\.check\.outputs\.manifest$', [f'{RUNNER_TEMP}/zelium-cache-publish/ac.new.zst']),
    (r'^steps\.decide\.outputs\.action$', ['publish', 'reset']),
    (r'^steps\.marker\.outputs\.sha256$', ['e' * 64]),
    (r'^needs\.(package\.outputs\.unsigned-pe|sign\.outputs\.signed-pe|'
     r'repack\.outputs\.repacked)-sha256$', ['d' * 64]),
    (r"^join\(needs\.\*\.outputs\.(manifest|thinlto)-sha256, ''\)$", ['a' * 64]),
    (r"^join\(needs\.\*\.outputs\.thinlto-base, ''\)$", ['cold', 'b' * 64]),
    (r"^join\(needs\.\*\.outputs\.thinlto-verdict, ''\)$",
     ['', 'identical', 'differ', 'incomplete']),
    (r'^inputs\.thinlto-check$', ['auto', 'always', 'never', 'true', 'false']),
    (r'^(env\.ZELIUM_CACHE|inputs\.cache)$', ['write']),
    (r'^(env\.RELEASE_BUILD|inputs\.release-build)$', ['true', 'false']),
    (r'^inputs\.(use-cache|cache) ', ['true', 'false']),  # whether the build may check
    (r'^inputs\.arch$', ['x64', 'arm64']),
    (r'^inputs\.profile$', ['official', 'fast']),
    (r"^format\('linux-\{0\}-official\{1\}\{2\}\{3\}', inputs\.arch,",
     ['linux-x86_64-official', 'linux-arm64-official-nopgo-repro', 'linux-x86_64-official_e3']),
    (r"^format\('win-\{0\}-\{1\}\{2\}', inputs\.arch, inputs\.profile,",
     ['win-x64-official', 'win-arm64-fast_e3']),
    (r"^format\('mac-\{0\}-official\{1\}\{2\}\{3\}', inputs\.arch,",
     ['mac-arm64-official', 'mac-x64-official-nopgo-repro', 'mac-arm64-official_e3']),
)
# The step outputs that the commands write, which later steps read as steps.ID.outputs.NAME.
FIXED_OUTPUTS = {
    ('thinlto', 'plan'): {'check'},
    ('thinlto', 'publish-action'): {'action'},
    ('thinlto', 'gate'): {'ok'},
    ('thinlto', 'check'): {'entries', 'bytes'},
    ('thinlto', 'reset-marker'): {'path', 'sha256'},
}
SHELL_VARIABLE = re.compile(r'\$\{(?P<braced>[A-Za-z_][A-Za-z0-9_]*)(?::\+(?P<word>[^}]*))?\}'
                            r'|\$(?P<plain>[A-Za-z_][A-Za-z0-9_]*)')


class Parsed(Exception):
    """The arguments a command's parser accepted"""


def expression_values(expression):
    expression = ' '.join(expression.split())
    for pattern, values in EXPRESSION_VALUES:
        if re.search(pattern, expression):
            return values
    raise AssertionError(f'no values for the expression ${{{{ {expression} }}}}: add them to '
                         'EXPRESSION_VALUES')


def env_values(value):
    """Every value an env entry can take: each ${{ }} in it replaced by each of its values"""
    value = str(value)
    parts = re.split(r'\$\{\{(.*?)\}\}', value)
    choices = [[part] if n % 2 == 0 else expression_values(part.strip())
               for n, part in enumerate(parts)]
    return sorted({''.join(combination).strip() for combination in itertools.product(*choices)})


def invocations(script):
    """The lines of a run: script that run zelium_ci, continuation lines joined"""
    script = re.sub(r'\\\n\s*', ' ', script)
    lines = [line.strip() for line in script.split('\n')]
    return [line for line in lines if 'zelium_ci' in line]


def zelium_ci_steps(workflow):
    """(job id, job, step) of every step whose run: script runs zelium_ci"""
    for job_id, job in workflow['jobs'].items():
        for step in job.get('steps') or []:
            if 'zelium_ci' in step.get('run', ''):
                yield job_id, job, step


def expand(line, variables):
    """Every argv of a command line, for every combination of its variables' values

    variables: {name: its env value, with ${{ }} expressions (env_values)}
    """
    names = []
    for match in SHELL_VARIABLE.finditer(line):
        name = match['braced'] or match['plain']
        if name not in names:
            names.append(name)
    missing = [name for name in names if name not in variables]
    if missing:
        raise AssertionError(f'{line!r} uses {missing}, which neither the step, the job, the '
                             'workflow nor the runner sets')
    for combination in itertools.product(*(env_values(variables[name]) for name in names)):
        values = dict(zip(names, combination))
        for value in values.values():
            if re.search(r'["\'\\$`]', value):
                raise AssertionError(f'a value the test cannot quote: {value!r}')

        def substitute(match, values=values):
            if match['plain']:
                return values[match['plain']]
            value = values[match['braced']]
            if match['word'] is not None:
                return match['word'] if value else ''
            return value

        yield shlex.split(SHELL_VARIABLE.sub(substitute, line))


def parse(argv):
    """The namespace the zelium_ci command of argv parsed from it, through cli.main as a job runs
    it, stopped before the command does anything; AssertionError with the usage error"""
    original = argparse.ArgumentParser.parse_args

    def parse_args(self, args=None, namespace=None):
        raise Parsed(original(self, args, namespace))

    with unittest.mock.patch.object(argparse.ArgumentParser, 'parse_args', parse_args), \
            support.environment(**RUNNER_ENV), support.captured() as (out, err):
        try:
            cli.main(argv)
        except Parsed as parsed:
            return parsed.args[0]
        except SystemExit as error:
            raise AssertionError(f'zelium_ci {shlex.join(argv)}: exit {error.code}\n'
                                 f'{out.getvalue()}{err.getvalue()}') from None
    raise AssertionError(f'zelium_ci {shlex.join(argv)} did not parse its arguments: '
                         f'{out.getvalue()}{err.getvalue()}')


def outputs_of(argv, args):
    """The step outputs a zelium_ci command writes"""
    names = set(FIXED_OUTPUTS.get(tuple(argv[:2]), ()))
    if argv[:2] == ['proxy', 'build']:
        names |= {args.output, args.path_output} - {None}
    if argv[:2] == ['cache', 'inspect-manifest']:
        names.add(args.output)
    if argv[:2] == ['artifact', 'hash'] and args.output:
        names.add(args.output)
    return names


class ContractTest(unittest.TestCase):
    """Every zelium_ci command of both chains, with realistic values in place of ${{ }} and the
    shell's variables, is one the package's own parser accepts; and every steps.ID.outputs.NAME
    a job reads is an output its step's command writes"""

    # The CI package as the jobs on Linux runners and in bash on Windows run it.
    PREFIXES = {chain.CI: ['python3', f'{RUNNER_TEMP}/zelium-ci/ci/zelium_ci'],
                chain.CI_WINDOWS: ['python', f'{RUNNER_TEMP}/zelium-ci/ci/zelium_ci']}

    def commands(self, platform):
        """[(job id, step, argv, namespace)] of a chain, in every combination of values"""
        workflow = load(generated(platform))
        found = []
        for job_id, job, step in zelium_ci_steps(workflow):
            variables = dict(RUNNER_ENV)
            for scope in (workflow.get('env'), job.get('env'), step.get('env')):
                variables.update(scope or {})
            for line in invocations(step['run']):
                with self.subTest(platform=platform, job=job_id, line=line):
                    self.assertNotIn('${{', line, 'an expression in a run: line')
                    prefix = [self.PREFIXES[ci] for ci in self.PREFIXES
                              if line.startswith(ci + ' ')]
                    self.assertEqual(len(prefix), 1, line)
                    if prefix[0][0] == 'python':
                        # Only in bash, on a Windows runner.
                        self.assertEqual(step.get('shell'), 'bash', line)
                        self.assertTrue(job['runs-on'].startswith(('windows-', '${{')), job_id)
                    for argv in expand(line, variables):
                        self.assertEqual(argv[:2], prefix[0])
                        argv = argv[2:]
                        found.append((job_id, step, argv, parse(argv)))
        return found

    def test_every_command_parses(self):
        for platform in chain.GENERATORS:
            commands = self.commands(platform)
            seen = {tuple(argv[:2]) for _, _, argv, _ in commands}
            # Both chains run each of these, and nothing else.
            self.assertEqual(seen, {
                ('thinlto', 'plan'), ('proxy', 'build'), ('cache', 'inspect-manifest'),
                ('cache', 'publish-manifest'), ('thinlto', 'publish-action'),
                ('artifact', 'verify'), ('thinlto', 'check'), ('thinlto', 'reset-marker'),
                ('cache', 'reset-file'), ('cache', 'publish-file'), ('thinlto', 'gate'),
                ('artifact', 'verify-set'), ('artifact', 'hash'), ('artifact', 'delete')},
                platform)

    def test_what_the_commands_are_given(self):
        for platform in chain.GENERATORS:
            for job_id, _, argv, args in self.commands(platform):
                with self.subTest(platform=platform, job=job_id, argv=argv):
                    if argv[0] == 'cache':
                        # The publish commands: write mode, the job's own proxy, checked against
                        # the digest of the build that made it.
                        self.assertEqual(args.mode, 'write')
                        self.assertEqual(args.proxy,
                                         f'{RUNNER_TEMP}/zelium-proxy/reapi-trust-proxy')
                        self.assertEqual(args.proxy_sha256, 'c' * 64)
                        self.assertNotEqual(args.state_dir, os.path.dirname(args.proxy))
                    if argv[:2] == ['cache', 'publish-file']:
                        self.assertTrue(args.slot.endswith('.thinlto'))
                        self.assertIn(args.base, ('cold', 'b' * 64))
                        self.assertEqual(args.revoked_file,
                                         [f'{RUNNER_TEMP}/zelium-ci/ci/revoked.txt'])
                    if argv[:2] == ['cache', 'reset-file']:
                        # The marker that the step before attested.
                        self.assertEqual(args.expected_sha256, 'e' * 64)
                    if argv[:2] == ['thinlto', 'reset-marker']:
                        self.assertTrue(args.slot.endswith('.thinlto'))
                        self.assertTrue(args.out.startswith(f'{RUNNER_TEMP}/'))
                    if argv[:2] == ['artifact', 'verify-set']:
                        self.assertTrue(args.expected_sha256 or args.manifest)
                    if argv[:2] == ['thinlto', 'check']:
                        self.assertEqual(args.platform.name, platform)
                    if argv[:2] == ['proxy', 'build']:
                        # Not under the state directory, which each cache command empties.
                        self.assertFalse(args.out.startswith(f'{RUNNER_TEMP}/zelium-reapi'))

    def test_step_outputs_are_written(self):
        for platform in chain.GENERATORS:
            workflow = load(generated(platform))
            written = {}
            for job_id, step, argv, args in self.commands(platform):
                if step.get('id'):
                    written.setdefault((job_id, step['id']), set()).update(outputs_of(argv, args))
            for job_id, job in workflow['jobs'].items():
                ids = {step.get('id'): step for step in job.get('steps') or []}
                for value in expressions(job):
                    for step_id, name in re.findall(r'steps\.([A-Za-z0-9_-]+)\.outputs\.'
                                                    r'([A-Za-z0-9_-]+)', value):
                        with self.subTest(platform=platform, job=job_id, step=step_id,
                                          output=name):
                            self.assertIn(step_id, ids)
                            if 'zelium_ci' in ids[step_id].get('run', ''):
                                self.assertIn(name, written[(job_id, step_id)])

    def test_the_test_finds_usage_errors(self):
        with self.assertRaisesRegex(AssertionError, 'exit 2'):
            parse(['cache', 'push-manifest', '--slot', 'x', 'file'])
        with self.assertRaisesRegex(AssertionError, 'exit 2'):
            parse(['thinlto', 'check', '--platform', 'linux', 'a.tar.zst', 'not a slot'])
        with self.assertRaisesRegex(AssertionError, 'neither the step'):
            list(expand(f'{chain.CI} artifact delete "$NOWHERE"', {}))
        with self.assertRaisesRegex(AssertionError, 'no values for the expression'):
            env_values('${{ inputs.something-new }}')
        found = list(expand('x --checked "${V:+true}" $W', {
            'V': "${{ join(needs.*.outputs.thinlto-verdict, '') }}", 'W': 'w'}))
        self.assertEqual(found, [['x', '--checked', '', 'w']] + [['x', '--checked', 'true',
                                                                   'w']] * 3)


# What the chains need of a platform's smoke.yml.
SMOKE_STUB = '''\
name: Smoke test
on:
  workflow_call:
    inputs:
      arch:
        required: true
        type: string
permissions:
  contents: read
jobs:
  smoke:
    runs-on: ubuntu-latest
    permissions:
      contents: read
      actions: read
    steps:
      - env:
          ARCH: ${{ inputs.arch }}
        run: echo "$ARCH"
'''

SHA = '0123456789abcdef0123456789abcdef01234567'


@unittest.skipIf(os.name == 'nt' or not shutil.which('bash'), 'needs bash')
class TrustCheckTest(unittest.TestCase):
    """Linux's setup step that says whether the pinned zelium is on zelium's main, run with a gh
    and a git that answer as GitHub would"""

    def run_check(self, compare, release='false', gitlink=SHA):
        """(exit status, outputs, stdout and stderr, gh's calls); compare: [(status, stdout,
        stderr)] of gh's answers in turn"""
        workflow = load(generated('linux'))
        step = [step for step in workflow['jobs']['setup']['steps']
                if step.get('id') == 'zelium'][0]
        with support.temporary_dir() as d:
            bin_dir = d / 'bin'
            bin_dir.mkdir()
            answers = d / 'answers'
            answers.mkdir()
            for n, (status, out, err) in enumerate(compare, 1):
                (answers / f'{n}.status').write_text(str(status))
                (answers / f'{n}.out').write_text(out)
                (answers / f'{n}.err').write_text(err)
            tools = {
                'git': f'[ "$*" = "rev-parse --verify --quiet HEAD:zelium" ] || exit 2\n'
                       f'[ -n "{gitlink}" ] && echo "{gitlink}" || exit 1\n',
                'gh': 'echo "$*" >> "$ANSWERS/calls"\n'
                      'n=$(( $(wc -l < "$ANSWERS/calls") ))\n'
                      '[ -f "$ANSWERS/$n.status" ] || { echo "HTTP 500" >&2; exit 1; }\n'
                      'cat "$ANSWERS/$n.out"; cat "$ANSWERS/$n.err" >&2\n'
                      'exit "$(cat "$ANSWERS/$n.status")"\n',
                'sleep': 'echo "slept $1" >> "$ANSWERS/sleeps"\n',
            }
            for name, script in tools.items():
                (bin_dir / name).write_text('#!/bin/bash\n' + script)
                (bin_dir / name).chmod(0o755)
            output = d / 'output'
            output.write_text('')
            temp = d / 'temp'
            temp.mkdir()
            env = {'PATH': f'{bin_dir}{os.pathsep}{os.environ["PATH"]}', 'ANSWERS': str(answers),
                   'GITHUB_OUTPUT': str(output), 'RUNNER_TEMP': str(temp),
                   'RELEASE_BUILD': release, 'GH_TOKEN': 'ghs_token'}
            done = subprocess.run(['bash', '-e', '-c', step['run']], cwd=d, env=env,
                                  capture_output=True, text=True, check=False, timeout=60)
            outputs = dict(line.split('=', 1) for line in output.read_text().splitlines())
            calls = (answers / 'calls').read_text().splitlines() \
                if (answers / 'calls').exists() else []
            return done.returncode, outputs, done.stdout + done.stderr, calls

    def test_on_main(self):
        for status in ('identical', 'behind'):
            code, outputs, log, calls = self.run_check([(0, status + '\n', '')])
            self.assertEqual((code, outputs), (0, {'trusted': 'true'}), log)
            self.assertEqual(calls, [f'api repos/zeliumhq/zelium/compare/main...{SHA}?per_page=1 '
                                     '--jq .status'])
            code, outputs, log, _ = self.run_check([(0, status + '\n', '')], release='true')
            self.assertEqual((code, outputs), (0, {'trusted': 'true'}), log)

    def test_not_on_main(self):
        for answer in ((0, 'ahead\n', ''), (0, 'diverged\n', ''),
                       (1, '', 'gh: Not Found (HTTP 404)\n'),
                       (1, '', 'gh: No common ancestor (HTTP 422)\n')):
            code, outputs, log, calls = self.run_check([answer])
            self.assertEqual((code, outputs), (0, {'trusted': 'false'}), log)
            self.assertEqual(len(calls), 1)
            self.assertIn('::warning::', log)
            # A release stops.
            code, outputs, log, _ = self.run_check([answer], release='true')
            self.assertEqual((code, outputs), (1, {'trusted': 'false'}), log)
            self.assertIn('::error::a release needs a zelium on', log)

    def test_github_unavailable(self):
        code, outputs, log, calls = self.run_check([(1, '', 'HTTP 502\n')] * 2 +
                                                   [(0, 'behind\n', '')])
        self.assertEqual((code, outputs), (0, {'trusted': 'true'}), log)
        self.assertEqual(len(calls), 3)
        code, outputs, log, calls = self.run_check([(1, '', 'HTTP 502\n')] * 4)
        self.assertEqual((code, outputs), (0, {'trusted': 'false'}), log)
        self.assertEqual(len(calls), 4)
        self.assertIn('no answer', log)

    def test_no_gitlink(self):
        code, outputs, log, calls = self.run_check([], gitlink='')
        self.assertEqual((code, outputs, calls), (1, {}, []), log)
        self.assertIn("pins no zelium commit", log)


class CliTest(unittest.TestCase):

    def run_cli(self, *argv):
        with support.captured() as (out, err):
            code = chain.main([*map(str, argv)])
        return code, out.getvalue(), err.getvalue()

    def test_write_and_check(self):
        with support.temporary_dir() as d:
            (d / 'pins.yml').write_text(PIN_FILE)
            output = d / '.github' / 'workflows' / 'build-steps.yml'
            args = ['--platform', 'windows', '--output', output, '--pins', d / '*.yml']
            code, out, err = self.run_cli(*args, '--check')
            self.assertEqual(code, 1)
            self.assertIn('+name: Build Windows stages', out)
            self.assertEqual(self.run_cli(*args)[0], 0)
            self.assertEqual(output.read_bytes(), generated('windows').encode())
            self.assertEqual(self.run_cli(*args, '--check')[0], 0)
            output.write_text(output.read_text().replace('Stage 7', 'Stage seven'))
            code, out, err = self.run_cli(*args, '--check')
            self.assertEqual(code, 1)
            self.assertIn('-    name: Stage seven', out)
            self.assertIn('not what chain', err)
            code, _, err = self.run_cli('--platform', 'linux', '--output', output, '--pins',
                                        d / 'missing.yml')
            self.assertEqual(code, 1)
            self.assertIn('cannot read the pin file', err)

    @unittest.skipUnless(os.environ.get('ACTIONLINT') or shutil.which('actionlint'),
                         'no actionlint')
    def test_actionlint(self):
        actionlint = os.environ.get('ACTIONLINT') or shutil.which('actionlint')
        # Each platform in a repository of its own: Linux's and macOS' are both build-parts.yml.
        for platform, name in chain.FILES.items():
            with self.subTest(platform=platform), support.temporary_dir() as d:
                workflows = d / '.github' / 'workflows'
                workflows.mkdir(parents=True)
                (workflows / name).write_text(generated(platform))
                # The platforms' smoke test, as far as the chains call it.
                (workflows / 'smoke.yml').write_text(SMOKE_STUB)
                done = subprocess.run([actionlint, '-no-color',
                                       *sorted(map(str, workflows.iterdir()))],
                                      cwd=d, capture_output=True, text=True, check=False)
                self.assertEqual(done.returncode, 0, done.stdout + done.stderr)


if __name__ == '__main__':
    unittest.main()
