"""Releases of the platform builds: the tag, its anchor, one verification gate, publishing, notes.

    tag               the release's tag: zelium's version on Linux (0.23.0.1-z2), the Helium
                      version and the zelium commit on Windows and macOS (0.23.0.1-1a2b3c4d)
    anchor create     at the start of a run that may release: refs/zelium-builds/<run id> on the
                      commit, so that the run's token can still tag it after main's workflows
                      changed (below); deletes the refs of runs over 14 days old. Never fails.
    anchor delete     once the release is out
    verify-packages   the gate that release and release-check alike run, on every platform:
                      1. the exact set of files the platform makes for the architectures (and
                         nothing else): packages, detached signatures when signed, checksums
                      2. each package's SHA-256 is the one its producer job reported as a job
                         output (--producer-sums), which no artifact can rewrite: a swapped
                         package fails even with its checksums file rewritten to match
                      3. each package has a build provenance attestation by the exact signer
                         (--cert-identity of the workflow file on the ref), from a GitHub-hosted
                         runner, made in this workflow run (--run-id: an attestation of the same
                         bytes from an older run at the same commit does not count)
    publish           tags the commit (or takes a tag already on it), creates the release or
                      uploads to it with --clobber, and removes the assets an earlier upload
                      left that this one does not have (only those with --prune-prefix, in a
                      release that other platforms share)
    dev-assets        the files of a shared development release: stable names, their checksums
    notes             how to verify a download, with the exact --cert-identity and --repo

GitHub refuses a GitHub App token, GITHUB_TOKEN among them, a new ref on a commit whose
.github/workflows differ from the default branch's ("Resource not accessible by integration",
HTTP 403), unless a branch or another ref that is not a tag points at that commit already. A
build runs for hours, and main's workflows may change meanwhile; the anchor is that ref. Checked
on 2026-12-18: a tag on an old commit of main with other workflows got 403, the same with such a
ref on that commit went through.

What a release holds, per architecture:

    linux     zelium-<tag>-<arch>.AppImage, .AppImage.zsync and _linux.tar.xz (with
              _linux.tar.xz.asc when signed, and _symbols.zip on request), and one
              zelium-bin_<version>_<deb arch>.deb
    windows   zelium_<tag>_<arch>-installer.exe, -mini-installer.exe and -windows.zip, and
              SHA256SUMS-<arch>.txt
    macos     zelium_<tag>_<arch>-macos.dmg, an ad-hoc signed disk image (with .dmg.asc when
              signed), and SHA256SUMS-<arch>.txt

Calls GitHub through gh (GH_TOKEN). Exit status 0, 1 when the gate or GitHub says no, 2 for a
usage error.
"""

from __future__ import annotations

import argparse
import dataclasses
import datetime
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

from . import attest, gha, retry

ANCHOR_PREFIX = 'zelium-builds'
ANCHOR_MAX_AGE_DAYS = 14
GITHUB = attest.GITHUB
SHA = re.compile(r'[0-9a-f]{40}')
SHA256 = re.compile(r'[0-9a-f]{64}')
LINUX_VERSION = re.compile(r'[0-9]+(?:\.[0-9]+){3}-z[0-9]+')
HELIUM_VERSION = re.compile(r'[0-9]+(?:\.[0-9]+){3}')
ARCHES = {'linux': ('x86_64', 'arm64'), 'windows': ('x64', 'arm64'), 'macos': ('arm64', 'x64')}
# The platforms whose tag is the Helium version and the zelium commit.
HELIUM_TAGGED = ('windows', 'macos')
DEB_ARCH = {'x86_64': 'amd64', 'arm64': 'arm64'}
# gh api prints the body's message and then (HTTP 403), on stderr; the order is not relied on.
REFUSED_403 = (re.compile(r'\bHTTP 403\b'),
               re.compile(r'Resource not accessible by integration'))


class ReleaseError(RuntimeError):
    """The release cannot go on"""


class Refusal(ReleaseError):
    """GitHub said no in a way that no retry changes"""


# --- gh. ---

@dataclasses.dataclass
class Gh:
    """gh, with the output captured; runner and sleep stand in for tests"""

    program: tuple = ('gh',)
    runner: object = subprocess.run
    sleep: object = time.sleep
    backoff: retry.Backoff = retry.Backoff(attempts=4, delay=15, linear=True)

    def run(self, *args, check=True):
        done = self.runner([*self.program, *args], capture_output=True, text=True, check=False)
        out = (done.stdout or '').strip()
        err = (done.stderr or '').strip()
        if check and done.returncode != 0:
            raise ReleaseError(f'gh {" ".join(args[:3])}: {err or out or done.returncode}')
        return done.returncode, out, err

    def json(self, *args):
        _, out, _ = self.run(*args)
        try:
            return json.loads(out) if out else None
        except ValueError as error:
            raise ReleaseError(f'gh {" ".join(args[:3])} printed no JSON: {error}') from error

    def retrying(self, action, what):
        return retry.call(action, what, backoff=self.backoff, errors=(ReleaseError,),
                          transient=lambda error: not isinstance(error, Refusal),
                          sleep=self.sleep)


# --- The tag. ---

def release_tag(platform, version, zelium_sha=None):
    """The tag of a platform's release"""
    if platform == 'linux':
        if not LINUX_VERSION.fullmatch(version or ''):
            raise ReleaseError(f'{version!r} is not a zelium version such as 0.23.0.1-z2')
        return version
    if platform in HELIUM_TAGGED:
        if not HELIUM_VERSION.fullmatch(version or ''):
            raise ReleaseError(f'{version!r} is not a Helium version such as 0.23.0.1')
        if not SHA.fullmatch(zelium_sha or ''):
            raise ReleaseError(f'{zelium_sha!r} is not a zelium commit')
        return f'{version}-{zelium_sha[:8]}'
    raise ReleaseError(f'no release tag for the platform {platform!r}')


def tag_commit(gh, repo, tag):
    """The commit a tag is on (peeled), or None when there is no such tag"""
    code, out, err = gh.run('api', f'repos/{repo}/git/ref/tags/{tag}', check=False)
    if code != 0:
        if 'HTTP 404' in err or 'Not Found' in err:
            return None
        raise ReleaseError(f'cannot read the tag {tag}: {err or code}')
    ref = json.loads(out)
    obj = ref['object']
    for _ in range(4):
        if obj['type'] != 'tag':
            return obj['sha']
        obj = gh.json('api', f'repos/{repo}/git/tags/{obj["sha"]}')['object']
    raise ReleaseError(f'the tag {tag} does not lead to a commit')


def make_tag(gh, repo, tag, sha, run_id=None):
    """Tags sha as tag, or takes the tag when it is on sha already; an error on another commit"""
    existing = tag_commit(gh, repo, tag)
    if existing == sha:
        return 'existing'
    if existing:
        raise Refusal(f'the tag {tag} is on {existing} already, not on this build\'s {sha}')
    code, out, err = gh.run('api', '-X', 'POST', f'repos/{repo}/git/refs', '-f',
                            f'ref=refs/tags/{tag}', '-f', f'sha={sha}', check=False)
    if code == 0:
        print(f'Tagged {sha} as {tag}')
        return 'created'
    text = f'{out}\n{err}'
    if all(pattern.search(text) for pattern in REFUSED_403):
        anchor = f'refs/{ANCHOR_PREFIX}/{run_id}' if run_id else 'an anchor ref'
        raise Refusal(
            f'GitHub refused this job the tag {tag} on {sha} (HTTP 403): main\'s .github/workflows '
            f'differ from this commit\'s, and no {anchor} points at it. Make the tag with a token '
            f'that may change workflows, then re-run this job: gh api -X POST '
            f'repos/{repo}/git/refs -f ref=refs/tags/{tag} -f sha={sha}')
    # Another attempt (of this job, or a race) may have made it meanwhile.
    if tag_commit(gh, repo, tag) == sha:
        return 'existing'
    raise ReleaseError(f'could not tag {sha} as {tag}: {err or out or code}')


# --- The anchor. ---

def anchor_create(gh, repo, run_id, sha, now=None, max_age_days=ANCHOR_MAX_AGE_DAYS,
                  warn=gha.warning):
    """Points refs/zelium-builds/<run_id> at sha and deletes old runs' refs; never raises"""
    ref = f'{ANCHOR_PREFIX}/{int(run_id)}'

    def point():
        code, _, _ = gh.run('api', '-X', 'POST', f'repos/{repo}/git/refs', '-f', f'ref=refs/{ref}',
                            '-f', f'sha={sha}', '--silent', check=False)
        if code == 0:
            return
        code, out, _ = gh.run('api', f'repos/{repo}/git/ref/{ref}', '--jq', '.object.sha',
                              check=False)
        if code != 0 or out != sha:
            raise ReleaseError(f'refs/{ref} is not on {sha}')

    made = True
    try:
        retry.call(point, f'pointing refs/{ref} at {sha}',
                   backoff=retry.Backoff(attempts=3, delay=15, linear=True),
                   errors=(ReleaseError,), sleep=gh.sleep, warn=warn)
        print(f'refs/{ref} -> {sha}')
    except ReleaseError:
        made = False
        warn(f'could not point refs/{ref} at {sha}; if main\'s .github/workflows change before '
             'the release, its tag has to be made by hand (the publish step says how)')
    deleted = []
    now = now or datetime.datetime.now(datetime.timezone.utc)
    cutoff = now - datetime.timedelta(days=max_age_days)
    code, out, _ = gh.run('api', '--paginate', f'repos/{repo}/git/matching-refs/{ANCHOR_PREFIX}/',
                          '--jq', '.[].ref', check=False)
    for old in (out.split() if code == 0 else []):
        run = old.rsplit('/', 1)[-1]
        if not run.isdigit() or run == str(run_id):
            continue
        # Only a run that is old or gone (404): one that can't be looked up now keeps its ref.
        code, created, err = gh.run('api', f'repos/{repo}/actions/runs/{run}', '--jq',
                                    '.created_at', check=False)
        if code == 0:
            try:
                when = datetime.datetime.fromisoformat(created.replace('Z', '+00:00'))
            except ValueError:
                continue
            if when >= cutoff:
                continue
        elif 'HTTP 404' not in err:
            continue
        code, _, _ = gh.run('api', '-X', 'DELETE', f'repos/{repo}/git/{old}', '--silent',
                            check=False)
        if code == 0:
            deleted.append(old)
            print(f'Deleted {old}, of a run over {max_age_days} days old (or gone)')
    return made, deleted


def anchor_delete(gh, repo, run_id):
    ref = f'{ANCHOR_PREFIX}/{int(run_id)}'
    code, _, _ = gh.run('api', f'repos/{repo}/git/ref/{ref}', '--silent', check=False)
    if code != 0:
        return False
    gh.retrying(lambda: gh.run('api', '-X', 'DELETE', f'repos/{repo}/git/refs/{ref}', '--silent'),
                f'deleting refs/{ref}')
    print(f'Deleted refs/{ref}')
    return True


# --- What a release holds. ---

@dataclasses.dataclass(frozen=True)
class Expected:
    """The files of one architecture: packages (attested), signatures and checksums (not)"""

    arch: str
    packages: tuple
    patterns: tuple = ()  # (regex, what): exactly one package file each
    signatures: tuple = ()
    sums: str | None = None


def expected_files(platform, tag, arches, *, signed=False, with_symbols=False):
    """What the release of tag holds for each of arches, by platform"""
    known = ARCHES.get(platform)
    if known is None:
        raise ReleaseError(f'no release files for the platform {platform!r}')
    found = []
    for arch in arches:
        if arch not in known:
            raise ReleaseError(f'{platform} builds {", ".join(known)}, not {arch!r}')
        if platform == 'windows':
            stem = f'zelium_{tag}_{arch}'
            found.append(Expected(arch, (f'{stem}-installer.exe', f'{stem}-mini-installer.exe',
                                         f'{stem}-windows.zip'), sums=f'SHA256SUMS-{arch}.txt'))
        elif platform == 'macos':
            dmg = f'zelium_{tag}_{arch}-macos.dmg'
            found.append(Expected(arch, (dmg,), signatures=(f'{dmg}.asc',) if signed else (),
                                  sums=f'SHA256SUMS-{arch}.txt'))
        else:
            stem = f'zelium-{tag}-{arch}'
            packages = [f'{stem}.AppImage', f'{stem}.AppImage.zsync', f'{stem}_linux.tar.xz']
            if with_symbols:
                packages.append(f'{stem}_symbols.zip')
            deb = (re.compile(rf'zelium-bin_[0-9A-Za-z.+~-]+_{DEB_ARCH[arch]}\.deb'),
                   f'zelium-bin_*_{DEB_ARCH[arch]}.deb')
            found.append(Expected(arch, tuple(packages), (deb,),
                                  signatures=(f'{stem}_linux.tar.xz.asc',) if signed else ()))
    return found


def file_sha256(path):
    return attest.file_digest(path)


def parse_sums(text, what='checksums'):
    """{name: digest} of sha256sum lines (digest, two spaces or space and *, name)"""
    sums = {}
    for line in str(text).replace('\r', '').splitlines():
        if not line.strip():
            continue
        match = re.fullmatch(r'([0-9a-f]{64}) [ *](\S(?:.*\S)?)', line.strip())
        if not match or '/' in match[2] or '\\' in match[2]:
            raise ReleaseError(f'{what}: not a sha256sum line: {line!r}')
        name = match[2]
        if name in sums and sums[name] != match[1]:
            raise ReleaseError(f'{what}: two digests for {name}')
        sums[name] = match[1]
    return sums


def format_sums(digests):
    return ''.join(f'{digests[name]}  {name}\n' for name in sorted(digests))


@dataclasses.dataclass
class Verified:
    packages: dict  # name -> digest, every attested file
    sums_text: str  # sha256sum lines of the packages, sorted by name
    digest: str  # the SHA-256 of sums_text


def verify_packages(directory, expected, *, producer_sums=None, policy=None, verify=attest.verify,
                    echo=print):
    """The gate; returns Verified, raises ReleaseError for the first thing that does not hold

    producer_sums: {name: digest} from the producer jobs' outputs, which must cover every
    package. policy: the attest.Policy every package must verify under (None skips that check,
    for a dry run).
    """
    directory = Path(directory)
    if not directory.is_dir() or directory.is_symlink():
        raise ReleaseError(f'{directory} is not a directory')
    present = {entry.name: entry for entry in os.scandir(directory)}
    wanted, packages = set(), {}
    for item in expected:
        names = list(item.packages)
        for pattern, what in item.patterns:
            matches = sorted(name for name in present if pattern.fullmatch(name))
            if len(matches) != 1:
                raise ReleaseError(f'{item.arch}: want exactly one {what}, found '
                                   f'{", ".join(matches) or "none"}')
            names.append(matches[0])
        for name in names:
            packages[name] = item.arch
        wanted.update(names, item.signatures, [item.sums] if item.sums else [])
    missing = sorted(wanted - set(present))
    extra = sorted(set(present) - wanted)
    if missing or extra:
        raise ReleaseError('the packages are not the expected set: '
                           + '; '.join(part for part in (
                               f'missing {", ".join(missing)}' if missing else '',
                               f'unexpected {", ".join(extra)}' if extra else '') if part))
    for name in sorted(wanted):
        entry = present[name]
        if not entry.is_file(follow_symlinks=False):
            raise ReleaseError(f'{name} is not a regular file')
        if entry.stat(follow_symlinks=False).st_size == 0:
            raise ReleaseError(f'{name} is empty')
    digests = {name: file_sha256(directory / name) for name in sorted(packages)}
    for item in expected:
        if item.sums:
            listed = parse_sums((directory / item.sums).read_text(encoding='utf-8'), item.sums)
            own = {name: digest for name, digest in digests.items() if packages[name] == item.arch}
            if listed != own:
                raise ReleaseError(f'{item.sums} does not list exactly the {item.arch} packages '
                                   'with their digests')
    if producer_sums is not None:
        for name, digest in digests.items():
            if producer_sums.get(name) != digest:
                raise ReleaseError(
                    f'{name} is not the file its producer job reported (SHA-256 {digest[:16]}..., '
                    f'reported {(producer_sums.get(name) or "nothing")[:16]})')
        echo(f'All {len(digests)} packages are the ones their producer jobs reported')
    if policy is not None:
        for name in sorted(digests):
            result = verify(str(directory / name), policy)
            if not result:
                raise ReleaseError(f'{name}: the build provenance is {result.verdict} '
                                   f'({result.reason})')
            echo(f'attested: {name}')
    text = format_sums(digests)
    return Verified(digests, text, hashlib.sha256(text.encode()).hexdigest())


# --- Publishing. ---

def release_info(gh, repo, tag):
    """The release of tag ({'isPrerelease', 'assets'}), or None"""
    code, out, err = gh.run('release', 'view', tag, '-R', repo, '--json', 'isPrerelease,assets',
                            check=False)
    if code != 0:
        if 'release not found' in err.lower() or 'not found' in err.lower():
            return None
        raise ReleaseError(f'cannot read the release {tag}: {err or code}')
    return json.loads(out)


def publish(gh, repo, tag, files, *, target=None, title=None, notes_file=None, prerelease=True,
            existing='fail', create_tag=True, prune_prefix=None, run_id=None):
    """Publishes files as the release of tag; returns the names it uploaded

    existing: what to do with a release of the tag that is there already: fail; reuse (any);
    reuse-prerelease (only a pre-release). prune_prefix: after uploading, delete the release's
    assets with this prefix ('' for all) that this upload did not bring; None keeps them.
    """
    if existing not in ('fail', 'reuse', 'reuse-prerelease'):
        raise ReleaseError(f'unknown existing policy {existing!r}')
    paths = [Path(file) for file in files]
    for path in paths:
        if not path.is_file() or path.is_symlink():
            raise ReleaseError(f'{path} is not a regular file')
    names = [path.name for path in paths]
    if len(set(names)) != len(names):
        raise ReleaseError('two files of the same name')
    if not names:
        raise ReleaseError('no files to publish')
    info = release_info(gh, repo, tag)
    if info is not None and existing == 'fail':
        raise ReleaseError(f'the release {tag} exists already')
    if info is not None and existing == 'reuse-prerelease' and not info.get('isPrerelease'):
        raise ReleaseError(f'the release {tag} exists and is not a pre-release')
    if create_tag:
        if not SHA.fullmatch(target or ''):
            raise Refusal('tagging needs the commit (--target)')
        gh.retrying(lambda: make_tag(gh, repo, tag, target, run_id), f'tagging {tag}')

    def upload():
        if release_info(gh, repo, tag) is None:
            if not create_tag and existing != 'fail':
                raise Refusal(f'there is no release {tag} to upload to')
            args = ['release', 'create', tag, '-R', repo, '--verify-tag',
                    '--title', title or tag]
            args += ['--notes-file', notes_file] if notes_file else ['--notes', '']
            args += ['--prerelease'] if prerelease else []
            gh.run(*args, *map(str, paths))
        else:
            gh.run('release', 'upload', tag, '-R', repo, '--clobber', *map(str, paths))
            if notes_file:
                gh.run('release', 'edit', tag, '-R', repo, '--notes-file', notes_file)

    gh.retrying(upload, f'publishing {tag}')
    if prune_prefix is not None:
        gh.retrying(lambda: prune(gh, repo, tag, names, prune_prefix), f'pruning {tag}')
    if run_id:
        try:
            anchor_delete(gh, repo, run_id)
        except ReleaseError as error:
            gha.warning(f'could not delete refs/{ANCHOR_PREFIX}/{run_id}: {error}')
    gha.set_output('tag', tag)
    return names


def prune(gh, repo, tag, keep, prefix=''):
    """Deletes the release's assets with prefix that are not in keep; returns their names"""
    info = release_info(gh, repo, tag)
    if info is None:
        raise ReleaseError(f'there is no release {tag}')
    removed = []
    for asset in info.get('assets') or []:
        name = asset.get('name', '')
        if not name or not name.startswith(prefix) or name in keep:
            continue
        gh.run('release', 'delete-asset', tag, name, '-R', repo, '--yes')
        removed.append(name)
        print(f'Removed {name}, which this upload did not replace')
    return removed


def dev_assets(platform, directory, out_dir):
    """Copies a build's packages to the stable names of the shared development release

    Returns the names, the checksums file's last. zelium-dev-<platform>-<arch>-installer.exe and
    .zip on Windows (no mini installer); .AppImage, .tar.xz and .deb on Linux; .dmg on macOS.
    """
    directory, out_dir = Path(directory), Path(out_dir)
    prefix = f'zelium-dev-{platform}-'
    if platform == 'windows':
        rules = [(re.compile(r'zelium_[^_]+_([a-z0-9]+)-installer\.exe'), '{}-installer.exe'),
                 (re.compile(r'zelium_[^_]+_([a-z0-9]+)-windows\.zip'), '{}.zip')]
    elif platform == 'linux':
        rules = [(re.compile(r'zelium-[^-]+-z[0-9]+-([a-z0-9_]+)\.AppImage'), '{}.AppImage'),
                 (re.compile(r'zelium-[^-]+-z[0-9]+-([a-z0-9_]+)_linux\.tar\.xz'), '{}.tar.xz'),
                 (re.compile(r'zelium-bin_[0-9A-Za-z.+~-]+_([a-z0-9]+)\.deb'), '{}.deb')]
    elif platform == 'macos':
        rules = [(re.compile(r'zelium_[^_]+_([a-z0-9]+)-macos\.dmg'), '{}.dmg')]
    else:
        raise ReleaseError(f'no development release files for {platform!r}')
    out_dir.mkdir(parents=True, exist_ok=True)
    made = {}
    for path in sorted(directory.iterdir()):
        for pattern, name in rules:
            match = pattern.fullmatch(path.name)
            if match and path.is_file() and not path.is_symlink():
                target = prefix + name.format(match[1])
                if target in made:
                    raise ReleaseError(f'two files for {target}')
                shutil.copyfile(path, out_dir / target)
                made[target] = file_sha256(out_dir / target)
    if not made:
        raise ReleaseError(f'no packages in {directory}')
    sums = f'{prefix}SHA256SUMS.txt'
    (out_dir / sums).write_text(format_sums(made), encoding='utf-8', newline='\n')
    return [*sorted(made), sums]


def notes(*, repo, ref, sha, signer, example, run_url=None, intro='', kinds='package'):
    """The release notes' verification section: Markdown"""
    identity = attest.workflow_identity(repo, signer, ref)
    lines = [intro.rstrip(), ''] if intro.strip() else []
    lines += [
        '## Build verification',
        '',
        f'Each {kinds} here comes with a signed [SLSA build provenance attestation]'
        f'({GITHUB}/{repo}/attestations)'
        + (f' from the GitHub Actions run that built it ([run]({run_url})).' if run_url else '.'),
        f'To check that a download was built by `{signer}` of this repository from `{ref}` on a',
        'GitHub-hosted runner and has not changed since, with the '
        '[GitHub CLI](https://cli.github.com):',
        '',
        '```sh',
        f'gh attestation verify {example} \\',
        f'  --repo {repo} \\',
        f'  --cert-identity {identity} \\',
        f'  --source-ref {ref} --source-digest {sha} \\',
        '  --deny-self-hosted-runners',
        '```',
        '',
    ]
    return '\n'.join(lines)


# --- The command line. ---

def _parser():
    parser = argparse.ArgumentParser(prog='release', description=__doc__.split('\n\n', 1)[0])
    commands = parser.add_subparsers(dest='command', required=True)
    p = commands.add_parser('tag', help="the release's tag")
    p.add_argument('--platform', choices=sorted(ARCHES), required=True)
    p.add_argument('--version', required=True)
    p.add_argument('--zelium-sha')
    p = commands.add_parser('anchor', help='the ref that keeps the commit taggable')
    p.add_argument('action', choices=('create', 'delete'))
    p.add_argument('--repo', default=os.environ.get('GITHUB_REPOSITORY'))
    p.add_argument('--run-id', type=int, default=os.environ.get('GITHUB_RUN_ID'))
    p.add_argument('--sha', default=os.environ.get('GITHUB_SHA'))
    p = commands.add_parser('verify-packages', help='the gate before publishing')
    p.add_argument('--platform', choices=sorted(ARCHES), required=True)
    p.add_argument('--dir', required=True)
    p.add_argument('--tag', required=True)
    p.add_argument('--arch', action='append', required=True)
    p.add_argument('--signed', action='store_true',
                   help='Linux: the tarballs carry .asc; macOS: the disk images')
    p.add_argument('--with-symbols', action='store_true', help='Linux: the symbols too')
    p.add_argument('--producer-sums', action='append', default=[],
                   help='a file of the producer jobs\' sha256sum lines (repeatable)')
    p.add_argument('--repo', default=os.environ.get('GITHUB_REPOSITORY'))
    p.add_argument('--signer-workflow', help='the workflow file that attested the packages')
    p.add_argument('--ref', default=os.environ.get('GITHUB_REF'))
    p.add_argument('--source-digest', default=os.environ.get('GITHUB_SHA'))
    p.add_argument('--run-id', type=int, default=os.environ.get('GITHUB_RUN_ID'))
    p.add_argument('--run-attempt', type=int)
    p.add_argument('--no-attestations', action='store_true', help='skip check 3 (a dry run)')
    p.add_argument('--write-sums', help='write the packages\' sha256sum lines here')
    p.add_argument('--gh', default='gh')
    p = commands.add_parser('publish', help='tag, create or upload, prune')
    p.add_argument('files', nargs='+')
    p.add_argument('--repo', default=os.environ.get('GITHUB_REPOSITORY'))
    p.add_argument('--tag', required=True)
    p.add_argument('--target', default=os.environ.get('GITHUB_SHA'))
    p.add_argument('--no-tag', action='store_true', help='the release is there; tag nothing')
    p.add_argument('--title')
    p.add_argument('--notes-file')
    p.add_argument('--prerelease', choices=('true', 'false'), default='true')
    p.add_argument('--existing', choices=('fail', 'reuse', 'reuse-prerelease'), default='fail')
    p.add_argument('--prune-prefix', help="remove other assets with this prefix ('' for all)")
    p.add_argument('--anchor-run-id', type=int, help='delete this run\'s anchor afterwards')
    p = commands.add_parser('dev-assets', help='the files of a shared development release')
    p.add_argument('--platform', choices=sorted(ARCHES), required=True)
    p.add_argument('--dir', required=True)
    p.add_argument('--out', required=True)
    p = commands.add_parser('notes', help='how to verify a download')
    p.add_argument('--repo', default=os.environ.get('GITHUB_REPOSITORY'))
    p.add_argument('--ref', default=os.environ.get('GITHUB_REF'))
    p.add_argument('--sha', default=os.environ.get('GITHUB_SHA'))
    p.add_argument('--signer-workflow', required=True)
    p.add_argument('--example', required=True)
    p.add_argument('--run-url')
    p.add_argument('--intro', default='')
    p.add_argument('--kinds', default='package')
    p.add_argument('--output', help='write the notes here (default: stdout)')
    return parser


def _required(parser, args, *names):
    missing = [name for name in names if not getattr(args, name.replace('-', '_'))]
    if missing:
        parser.error(f'{args.command} needs ' + ', '.join(f'--{name}' for name in missing))


def main(argv=None, *, gh=None, verify=attest.verify):
    parser = _parser()
    args = parser.parse_args(argv)
    try:
        if args.command == 'tag':
            tag = release_tag(args.platform, args.version, args.zelium_sha)
            print(tag)
            gha.set_output('tag', tag)
        elif args.command == 'anchor':
            _required(parser, args, 'repo', 'run-id', *(['sha'] if args.action == 'create' else []))
            gh = gh or Gh()
            if args.action == 'create':
                anchor_create(gh, args.repo, args.run_id, args.sha)
            else:
                anchor_delete(gh, args.repo, args.run_id)
        elif args.command == 'verify-packages':
            return _verify_packages(parser, args, verify)
        elif args.command == 'publish':
            _required(parser, args, 'repo')
            publish(gh or Gh(), args.repo, args.tag, args.files, target=args.target,
                    title=args.title, notes_file=args.notes_file,
                    prerelease=args.prerelease == 'true', existing=args.existing,
                    create_tag=not args.no_tag, prune_prefix=args.prune_prefix,
                    run_id=args.anchor_run_id)
        elif args.command == 'dev-assets':
            for name in dev_assets(args.platform, args.dir, args.out):
                print(name)
        else:
            _required(parser, args, 'repo', 'ref', 'sha')
            text = notes(repo=args.repo, ref=args.ref, sha=args.sha, signer=args.signer_workflow,
                         example=args.example, run_url=args.run_url, intro=args.intro,
                         kinds=args.kinds)
            if args.output:
                Path(args.output).write_text(text, encoding='utf-8', newline='\n')
            else:
                sys.stdout.write(text)
    except (ReleaseError, OSError, ValueError, KeyError) as error:
        gha.error(str(error), title='Release', out=sys.stderr)
        return 1
    return 0


def _verify_packages(parser, args, verify):
    expected = expected_files(args.platform, args.tag, args.arch, signed=args.signed,
                              with_symbols=args.with_symbols)
    producer = None
    if args.producer_sums:
        producer = {}
        for path in args.producer_sums:
            for name, digest in parse_sums(Path(path).read_text(encoding='utf-8'), path).items():
                if producer.setdefault(name, digest) != digest:
                    raise ReleaseError(f'the producers report two digests for {name}')
    policy = None
    if not args.no_attestations:
        _required(parser, args, 'repo', 'signer-workflow', 'ref', 'source-digest', 'run-id')
        policy = attest.Policy(
            args.repo,
            cert_identity=attest.workflow_identity(args.repo, args.signer_workflow, args.ref),
            source_ref=args.ref, source_digest=args.source_digest,
            deny_self_hosted_runners=True,
            run_invocation_uri=attest.run_invocation_uri(args.repo, args.run_id,
                                                         args.run_attempt))
    # stdout is the checksums alone, for a file or a job output.
    result = verify_packages(args.dir, expected, producer_sums=producer, policy=policy,
                             verify=lambda path, policy_: verify(path, policy_, gh=(args.gh,)),
                             echo=lambda text: print(text, file=sys.stderr))
    if args.write_sums:
        Path(args.write_sums).write_text(result.sums_text, encoding='utf-8', newline='\n')
    sys.stdout.write(result.sums_text)
    gha.set_output('digest', result.digest)
    gha.summary(f'Verified {len(result.packages)} packages; checksums SHA-256 `{result.digest}`')
    return 0
