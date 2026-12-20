import json
import os
import re
import shutil
import subprocess
import unittest
from pathlib import Path

import support
from zelium_ci import chain, platforms
from zelium_ci.thinlto import policy

PINS = {
    'actions/checkout': '11d5960a326750d5838078e36cf38b85af677262 # v4.4.0',
    'actions/setup-go': 'd8cbb8045d7f43706b9177cceb36c1f91a6644d5 # v7.1.0',
    'actions/download-artifact': 'd3f86a106a0bac45b974a628896c90dbdf5c8093 # v4.3.0',
    'actions/attest-build-provenance': '4d101475d8b20a2381f78447822ac1eab6504dd8 # v4.2.2',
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

    def check_common(self, platform, workflow, jobs, build_ids, sign_ids, number):
        text = generated(platform)
        self.assertEqual(text, generated(platform), 'the output is not deterministic')
        self.assertTrue(text.startswith(f'# Generated by `python3 ci/zelium_ci chain '
                                        f'--platform {platform}`'))
        self.assertNotIn('proxy-sha256', text)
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
                self.assertEqual(needs_of(all_jobs[sign]), [build])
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
                             'thinlto-verdict'):
                    self.assertIn(name, outputs)
        # What thinlto plan counts.
        thinlto = all_jobs['thinlto']
        self.assertEqual(thinlto['name'], policy.PUBLISH_JOB)
        names = [step.get('name') for step in thinlto['steps']]
        self.assertIn(policy.VERDICT_PASSED, names)
        self.assertIn(policy.VERDICT_DIFFER, names)
        self.assertIn(f'thinlto check --platform {platform}', text)
        self.assertEqual(workflow['on']['workflow_call']['outputs']['packages-sha256']['value']
                         .count('packages-sha256'), 1 if platform == 'linux' else 13)

    def test_linux(self):
        workflow = load(generated('linux'))
        parts = [f'build_part_{n}' for n in range(1, 5)]
        signs = [f'cache_part_{n}' for n in range(1, 5)]
        self.check_common('linux', workflow, ['setup', 'prep', *parts, *signs, 'thinlto_check',
                                              'package', 'gate', 'attest', 'thinlto', 'cleanup'],
                          parts, signs + ['thinlto', 'attest'], 'ZELIUM_PART')
        jobs = workflow['jobs']
        self.assertEqual(jobs['build_part_1']['steps'][1]['with']['final'],
                         "${{ env.ZELIUM_PART == '4' }}")
        self.assertIn("'ubuntu-latest'", jobs['prep']['if'].replace('"', "'"))
        self.assertEqual(needs_of(jobs['attest']), ['package', 'gate'])
        self.assertIn("needs.gate.outputs.ok == 'true'", jobs['attest']['if'])
        package = jobs['package']['steps'][1]['with']
        self.assertIn('secrets.GPG_PRIVATE_KEY', package['gpg-private-key'])
        self.assertIn("!inputs.release-check", package['gpg-private-key'])
        self.assertTrue(jobs['cache_part_1']['continue-on-error'])
        setup = jobs['setup']['steps']
        self.assertEqual(setup[0]['with']['submodules'], 'true')
        self.assertIn("--legacy-job 'Check the ThinLTO cache'", setup[1]['run'])

    def test_windows(self):
        workflow = load(generated('windows'))
        stages = [f'stage-{n}' for n in range(1, 13)]
        signs = [f'cache-{n}' for n in range(1, 13)]
        self.check_common('windows', workflow, ['setup', *stages, *signs, 'package',
                                                'incomplete', 'gate', 'thinlto', 'delete-tree'],
                          stages, signs + ['thinlto'], 'ZELIUM_STAGE')
        jobs = workflow['jobs']
        trusted = jobs['setup']['steps'][0]
        self.assertEqual(trusted['with']['repository'], 'zeliumhq/zelium')
        self.assertEqual(trusted['with']['ref'], '${{ inputs.zelium-sha }}')
        self.assertIs(jobs['cache-7']['steps'], jobs['cache-1']['steps'])  # an alias
        self.assertEqual(jobs['incomplete']['needs'], 'stage-12')
        # Signing credentials only in the package job, and only for a release of main.
        for job_id, job in jobs.items():
            text = json.dumps(job)
            if job_id != 'package':
                self.assertNotIn('AZURE_', text, job_id)
        signing = jobs['package']['steps'][-1]['with']
        self.assertEqual(signing['azure-client-secret'],
                         "${{ env.SIGNING == 'true' && secrets.AZURE_CLIENT_SECRET || '' }}")
        self.assertIn("!inputs.release-check", workflow['env']['SIGNING'])
        stage = jobs['stage-1']['steps'][3]['with']
        self.assertEqual(stage['package-allowed'], "${{ env.SIGNING != 'true' }}")
        self.assertEqual(workflow['on']['workflow_call']['outputs']['thinlto-ok']['value'],
                         '${{ jobs.gate.outputs.ok }}')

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
        with support.temporary_dir() as d:
            workflows = d / '.github' / 'workflows'
            workflows.mkdir(parents=True)
            for platform, name in chain.FILES.items():
                (workflows / name).write_text(generated(platform))
            done = subprocess.run([actionlint, '-no-color', *sorted(map(str,
                                                                        workflows.iterdir()))],
                                  cwd=d, capture_output=True, text=True, check=False)
            self.assertEqual(done.returncode, 0, done.stdout + done.stderr)


if __name__ == '__main__':
    unittest.main()
