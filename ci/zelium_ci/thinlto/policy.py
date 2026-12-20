"""When the ThinLTO cache is checked, published, reset, and when a release may use it.

plan()           whether this build checks the cache it restores. auto checks until three checks
                 in a row passed (in this workflow's earlier runs on main, newest first), then
                 once a week; a check that found differences starts the count over. It counts
                 the verdict steps of the jobs that publish the cache (VERDICT_PASSED and
                 VERDICT_DIFFER), so a check that never reached a verdict (an outage, a runner
                 that died) neither counts nor breaks the streak. When the runs cannot be read,
                 the build checks. A release always checks a cache it restores.
stage_plan()     in the job that finishes the build: whether to compare there, before it ends,
                 and whether to package there. A comparison links the browser once more, so it
                 runs there only with time left for it, and for putting the build back and
                 packaging should it not finish (should_check_in_stage); otherwise a fresh
                 runner does it. compare_only (a chain whose package job always packages): the
                 comparison alone, with the time it needs, and never packaging.
publish_action() what the publishing job does with the archive the build packed: reset the slot
                 (only when a check found differences), publish it (after a link without a
                 restored cache, or a restored one this run checked), or nothing (a check that
                 did not finish, an infrastructure failure: the slot keeps its cache).
gate()           whether a release may ship a link: one that started from a restored cache only
                 when this very run checked it and found it identical.
"""

from __future__ import annotations

import dataclasses
import datetime
import json
import re
import subprocess

from .. import retry

MODES = ('auto', 'always', 'never')
WANT = 3
MAX_AGE = 7 * 24 * 3600
PUBLISH_JOB = 'Publish the ThinLTO cache'
VERDICT_PASSED = 'ThinLTO cache check passed'
VERDICT_DIFFER = 'ThinLTO cache check found differences'
SHA256 = re.compile(r'[0-9a-f]{64}')

# The comparison in the finishing job: a fresh link takes up to 90 minutes, and after its
# deadline 120 more are kept to put the build back and package it (or to package the build
# the comparison left). A build without the comparison keeps 75 minutes for packaging.
CHECK_RESERVE = 210 * 60
PACKAGE_RESERVE = 75 * 60


@dataclasses.dataclass
class Decision:
    value: bool
    reason: str

    def __bool__(self):
        return self.value


def normalize_mode(mode):
    """auto, always or never; 'true' and 'false' (a plan made elsewhere) as always and never"""
    mode = (mode or 'auto').strip().lower()
    mode = {'true': 'always', 'false': 'never'}.get(mode, mode)
    if mode not in MODES:
        raise ValueError(f'the ThinLTO check mode is auto, always or never, not {mode!r}')
    return mode


def _parse_time(text):
    return datetime.datetime.fromisoformat(str(text).replace('Z', '+00:00'))


def streak(runs, current_run=None, legacy_job=None):
    """(checks passed in a row, newest pass's completion time) of runs, newest first

    runs: [(run id, [job dicts as the API lists them])]. A run's verdicts are the successful
    VERDICT_PASSED and VERDICT_DIFFER steps of its jobs named ...PUBLISH_JOB. With legacy_job,
    a job named ...legacy_job counts too: success as a pass, failure as a difference (the
    workflows before these verdict steps).
    """
    count, newest = 0, None
    for run_id, jobs in runs:
        if current_run is not None and str(run_id) == str(current_run):
            continue
        for job in jobs:
            name = str(job.get('name', ''))
            verdicts = []
            if name.endswith(PUBLISH_JOB):
                for step in job.get('steps') or []:
                    if step.get('conclusion') == 'success' and step.get('name') in (
                            VERDICT_PASSED, VERDICT_DIFFER):
                        verdicts.append((step['name'] == VERDICT_PASSED,
                                         step.get('completed_at')))
            elif legacy_job and name.endswith(legacy_job):
                if job.get('conclusion') in ('success', 'failure'):
                    verdicts.append((job['conclusion'] == 'success', job.get('completed_at')))
            for passed, completed in verdicts:
                if not passed:
                    return count, newest
                count += 1
                newest = newest or completed
        if count >= WANT:
            break
    return count, newest


def decide(mode, count, newest, now=None, *, release=False, base=None, eligible=True,
           ineligible_reason=''):
    """The plan's decision from the streak (see plan())"""
    mode = normalize_mode(mode)
    if not eligible:
        return Decision(False, ineligible_reason or 'this build publishes no ThinLTO cache')
    if base is not None and not SHA256.fullmatch(base or ''):
        return Decision(False, 'this build linked without a restored ThinLTO cache')
    if mode == 'never':
        if release:
            return Decision(True, 'a release checks the cache it restored, whatever was asked')
        return Decision(False, 'asked not to')
    if mode == 'always':
        return Decision(True, 'asked for')
    if release:
        return Decision(True, 'a release links with a restored cache only when this run checks it')
    if count < WANT:
        return Decision(True, f'{count} of {WANT} checks in a row have passed')
    now = now or datetime.datetime.now(datetime.timezone.utc)
    try:
        age = (now - _parse_time(newest)).total_seconds()
    except (TypeError, ValueError):
        return Decision(True, f'the newest check has no readable time ({newest!r})')
    if age > MAX_AGE:
        return Decision(True, f'the newest check passed on {newest}, over a week ago')
    return Decision(False, f'{count} checks in a row passed, the newest on {newest}')


class GitHubError(RuntimeError):
    """The API could not be read"""


def gh_json(path, *, paginate=False, gh=('gh',), runner=subprocess.run):
    """The JSON documents of `gh api PATH` (one per page with paginate)"""
    command = [*gh, 'api', *(['--paginate'] if paginate else []), path]
    try:
        done = runner(command, capture_output=True, text=True, check=False, timeout=120)
    except (OSError, subprocess.TimeoutExpired) as error:
        raise GitHubError(f'gh api {path}: {error}') from error
    if done.returncode != 0:
        raise GitHubError(f'gh api {path}: {(done.stderr or "").strip()[-300:]}')
    decoder, text, documents, index = json.JSONDecoder(), done.stdout or '', [], 0
    try:
        while True:
            while index < len(text) and text[index].isspace():
                index += 1
            if index >= len(text):
                break
            document, index = decoder.raw_decode(text, index)
            documents.append(document)
    except ValueError as error:
        raise GitHubError(f'gh api {path} printed no JSON: {error}') from error
    return documents


def earlier_runs(repo, run_id, *, per_page=40, gh=('gh',), runner=subprocess.run,
                 backoff=retry.Backoff(attempts=3, delay=5), sleep=None, warn=None):
    """(run id, jobs) of the completed runs on main of the workflow of run_id, newest first

    A generator: the jobs of a run are read when the run is reached, so that a streak that is
    known early reads no more.
    """
    options = {'backoff': backoff, 'errors': (GitHubError,)}
    options.update({'sleep': sleep} if sleep else {})
    options.update({'warn': warn} if warn else {})

    def get(path, paginate=False):
        return retry.call(lambda: gh_json(path, paginate=paginate, gh=gh, runner=runner),
                          f'gh api {path}', **options)

    workflow = get(f'repos/{repo}/actions/runs/{run_id}')[0]['workflow_id']
    listing = get(f'repos/{repo}/actions/workflows/{workflow}/runs'
                  f'?branch=main&status=completed&per_page={per_page}')[0]
    for run in listing.get('workflow_runs', []):
        if str(run['id']) == str(run_id):
            continue
        pages = get(f'repos/{repo}/actions/runs/{run["id"]}/jobs?filter=latest&per_page=100',
                    paginate=True)
        yield run['id'], [job for page in pages for job in page.get('jobs', [])]


def plan(mode='auto', *, repo=None, run_id=None, release=False, base=None, eligible=True,
         ineligible_reason='', legacy_job=None, now=None, runs=None, **api):
    """Whether this build checks its ThinLTO cache: a Decision

    runs: the earlier runs as streak() takes them; by default read from the API (earlier_runs()
    with **api), only for auto.
    """
    first = decide(mode, WANT, None, now, release=release, base=base, eligible=eligible,
                   ineligible_reason=ineligible_reason)
    if normalize_mode(mode) != 'auto' or release or not eligible or (
            base is not None and not SHA256.fullmatch(base or '')):
        return first
    try:
        if runs is None:
            if not repo or run_id is None:
                raise GitHubError('no repository or run to read the earlier runs of')
            runs = earlier_runs(repo, run_id, **api)
        count, newest = streak(runs, run_id, legacy_job)
    except (GitHubError, KeyError, IndexError, TypeError, AttributeError) as error:
        return Decision(True, f'the earlier runs could not be read ({error})')
    return decide(mode, count, newest, now)


# --- The job that finishes the build. ---

def should_check_in_stage(remaining_seconds, min_budget_seconds=CHECK_RESERVE):
    """Whether a job with remaining_seconds left has the time to compare before it ends"""
    return remaining_seconds is not None and remaining_seconds > min_budget_seconds


@dataclasses.dataclass
class StagePlan:
    check_required: bool
    check_here: bool
    package_here: bool
    reason: str


def stage_plan(*, finished, restored, check, mark=True, package_allowed=True, elapsed_seconds,
               job_seconds, check_reserve=CHECK_RESERVE, package_reserve=PACKAGE_RESERVE,
               compare_only=False):
    """What the job that finished the build does before it ends

    check_required: the build linked with a restored cache that this run checks (plan) and
    publishes (mark). The comparison and packaging stay in this job when the time left exceeds
    their reserve; otherwise both go to a fresh runner (the tree keeps the link and its cache).
    compare_only: packaging is never here; the comparison is, with check_reserve left.
    """
    remaining = job_seconds - elapsed_seconds
    check_required = bool(finished and restored and mark and check)
    if not finished:
        return StagePlan(check_required, False, False, 'the build is not finished')
    if compare_only:
        if not check_required:
            return StagePlan(False, False, False, 'nothing to compare; the package job packages')
        if not should_check_in_stage(remaining, check_reserve):
            return StagePlan(True, False, False,
                             f'{remaining // 60} minutes left, {check_reserve // 60} needed: a '
                             'fresh runner compares')
        return StagePlan(True, True, False, f'{remaining // 60} minutes left: compares here')
    if not package_allowed:
        return StagePlan(check_required, False, False, 'packaging is left to the package job')
    reserve = check_reserve if check_required else package_reserve
    if not should_check_in_stage(remaining, reserve):
        return StagePlan(check_required, False, False,
                         f'{remaining // 60} minutes left, {reserve // 60} needed: a fresh '
                         f'runner {"compares and " if check_required else ""}packages')
    return StagePlan(check_required, check_required, True,
                     f'{remaining // 60} minutes left: '
                     f'{"compares and " if check_required else ""}packages here')


# --- The job that publishes the cache. ---

def publish_action(verdict='', archive_sha256='', base='', checked=False):
    """(action, reason): reset, publish or none; ValueError for outputs that make no sense"""
    verdict = (verdict or '').strip()
    if verdict == 'differ':
        return 'reset', 'the check found that the cache changed the output'
    if not archive_sha256:
        return 'none', 'the build packed no archive'
    if not SHA256.fullmatch(archive_sha256 or '') or not (
            base == 'cold' or SHA256.fullmatch(base or '')):
        raise ValueError(f'the build\'s ThinLTO cache outputs are not one archive\'s: '
                         f'{archive_sha256!r} {base!r}')
    if base == 'cold':
        return 'publish', 'a link without a restored cache'
    if checked and verdict == 'identical':
        return 'publish', 'the check found the same bytes with and without the cache'
    return 'none', f'the restored cache was not checked to the end ({verdict or "no verdict"})'


def gate(*, release, base, verdict='', require_same_run_check=True):
    """Whether a build's packages may be released, as far as the ThinLTO cache goes: a Decision"""
    if not release:
        return Decision(True, 'not a release')
    if not base or base == 'cold':
        return Decision(True, 'linked without a restored ThinLTO cache')
    if not SHA256.fullmatch(base):
        return Decision(False, f'the link\'s ThinLTO base {base!r} is not an archive\'s digest')
    if verdict == 'identical':
        return Decision(True, 'linked with a restored cache that this run checked: identical')
    if not require_same_run_check:
        return Decision(True, f'linked with a restored cache this run did not check '
                              f'({verdict or "no verdict"}); earlier checks are trusted')
    return Decision(False, f'linked with the restored cache {base[:12]} without a check in this '
                           f'run that found it identical ({verdict or "no verdict"})')
