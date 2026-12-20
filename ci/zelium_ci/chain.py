"""The build-chain workflow of a platform, written out: GitHub Actions has no loops.

A GitHub-hosted job ends after 6 hours, and a Chromium build takes longer on its 2 cores. So the
build is a chain of jobs that each build until their time is nearly up and hand the tree to the
next one as an artifact; a build that finishes early skips the rest. This writes that chain:

    linux     .github/workflows/build-parts.yml of zelium-linux: 4 parts
    windows   .github/workflows/build-steps.yml of zelium-windows: 12 stages

    python3 ci/zelium_ci chain --platform linux|windows --output FILE --pins FILE...
        [--jobs N] [--check]

--pins names files that pin the actions (`uses: owner/name@<commit> # v<tag>`), such as the
caller's other workflows and actions: Dependabot updates those, and this takes the pins from
there. --check exits 1 with a unified diff when FILE is not what this writes.

The jobs of a chain differ only in their number, which each has in its env (ZELIUM_PART or
ZELIUM_STAGE), and in the job before them: the first of them holds the steps and outputs as
YAML anchors, the others alias them.

Who may do what, in both chains:

- The build jobs (parts, stages, the package and comparison jobs) run the build's code with
  contents: read and attestations: read (to verify what they load). They sign nothing, get the
  cache's credentials only when the build uses the cache, and the signing keys only in the job
  that packages a release of main. No job gets a token that writes to another repository.
- The jobs that sign (cache_part_N or cache-N, thinlto, and on Linux attest) run no build code,
  on GitHub-hosted runners, with the CI package of a trusted zelium: on Linux the submodule the
  repository pins, on Windows the zelium commit, which write mode requires to be on zelium's
  main. Only they have id-token: write and attestations: write, and their workflow file on main
  is the certificate identity that builds verify, so its name never changes.
- Every hand-over is bound to a SHA-256 that the producing job reported as a job output, which
  no other job can set: the tree (tree-sha256), each cache manifest (manifest-sha256, in an
  artifact of its own per job, zelium-cache-manifest-<arch>-<N>), the ThinLTO archive
  (thinlto-sha256) and the packages (packages-sha256: sha256sum lines).
- The jobs that need reapi-trust-proxy build it from their own checkout of zelium.

What the chains expect of the platform repositories' composite actions (inputs -> outputs):

    linux    ./.github/actions/sources, builder-image, upload-artifact: as in the prep job
             ./.github/actions/build: step | part, final, tree-sha256, thinlto-check,
               manifest-artifact, cache, cache-slot, cache-endpoint, cache-ca-cert,
               cache-client-cert, cache-client-key -> status (running or completed),
               tree-sha256, manifest-sha256, thinlto-sha256, thinlto-base, thinlto-verdict
             ./.github/actions/thinlto-check: tree-sha256 -> verdict
             ./.github/actions/package: tree-sha256, gpg-private-key, gpg-passphrase ->
               version, checksums
    windows  ./.github/actions/prepare-environment: zelium-sha
             ./.github/actions/stage: arch, profile, tree-sha256, save-tree, job-minutes,
               manifest-artifact, cache, cache-endpoint, cache-ca-cert, cache-client-cert,
               cache-client-key, cache-warm-key, thinlto-check, repro-slot, package-allowed ->
               finished, package-here, tree-sha256, manifest-sha256, thinlto-check,
               thinlto-sha256, thinlto-base, thinlto-verdict
             ./.github/actions/package: arch and the signing inputs -> packages-sha256

An empty output means none: no tree handed on, no manifest, no archive, no packages. The job that
finishes the build reports thinlto-base (cold, or the SHA-256 of the archive it restored) and
uploads its archive as zelium-thinlto-<arch> (thinlto-<arch>.tar.zst); the job that compared
the link with one without the cache reports thinlto-verdict (identical, differ or incomplete).
The finishing job decides with `thinlto stage-plan` whether it compares and packages itself; the
package job of Windows compares when the stage did not.

And the zelium_ci commands that the jobs which run no build code run (tests/test_chain.py
parses every one of them with the commands' own parsers):

    thinlto plan                   setup: whether the build compares its ThinLTO link
    proxy build --out PATH --output sha256 --path-output path
                                   builds reapi-trust-proxy once per job; the cache commands
                                   after it take --proxy and --proxy-sha256 from those outputs
    cache inspect-manifest         the manifest is the one the build job reported, and one the
                                   proxy accepts for the slot: the copy that is attested
    cache publish-manifest         checks that copy again, and pushes it
    thinlto publish-action         reset, publish or none
    artifact verify, thinlto check the archive is the one the build job reported, whole, in the
                                   format and of the slot that `thinlto pack` writes
    cache publish-file --base B    pushes it only while the slot holds the archive of SHA-256 B
                                   (anything at all for B cold)
    cache reset-file               puts the reset marker in the slot: builds link cold
    thinlto gate                   whether a release may ship the link
    artifact delete NAME...        deletes this run's artifacts of those names
"""

from __future__ import annotations

import argparse
import difflib
import glob
import re
import sys
import textwrap
from pathlib import Path

CI = 'python3 zelium/ci/zelium_ci'
# The jobs that publish build reapi-trust-proxy once, and give it to each cache command.
PROXY_BUILD = (f'{CI} proxy build\n'
               '          --out "$RUNNER_TEMP/zelium-proxy/reapi-trust-proxy" --output sha256 '
               '--path-output path')
PROXY_ENV = ('          PROXY: ${{ steps.proxy.outputs.path }}\n'
             '          PROXY_SHA256: ${{ steps.proxy.outputs.sha256 }}\n')
PROXY_ARGS = '--proxy "$PROXY" --proxy-sha256 "$PROXY_SHA256"'
DEFAULT_JOBS = {'linux': 4, 'windows': 12}
MAX_JOBS = 40
FILES = {'linux': 'build-parts.yml', 'windows': 'build-steps.yml'}
WIDTH = 100

# `uses: owner/name@PIN` in the templates below; `uses: owner/name@<commit> # v<tag>` in a pin
# file.
PIN_USE = re.compile(r'(?m)^(?P<prefix> *(?:- )?uses: )(?P<action>[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+)'
                     r'@PIN$')
PIN_SOURCE = re.compile(r'(?m)^ *(?:- )?uses: (?P<action>[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+)'
                        r'@(?P<ref>[0-9a-f]{40} # v[0-9][0-9A-Za-z.-]*) *$')
PLACEHOLDER = re.compile(r'%([A-Z][A-Z0-9_]*)%')


class ChainError(ValueError):
    """The workflow cannot be written"""


def pins_of(texts):
    """{owner/name: '<commit> # v<tag>'} of [(source, text)]; an action has one pin"""
    pins = {}
    for source, text in texts:
        for match in PIN_SOURCE.finditer(text):
            action, ref = match['action'], match['ref']
            if pins.setdefault(action, ref) != ref:
                raise ChainError(f'{source} pins {action} at {ref}, another file at '
                                 f'{pins[action]}')
    return pins


def pin(text, pins):
    def pinned(match):
        if match['action'] not in pins:
            raise ChainError(f'no pin for {match["action"]}: name a file that uses it')
        return f'{match["prefix"]}{match["action"]}@{pins[match["action"]]}'

    return PIN_USE.sub(pinned, text)


def fill(template, **values):
    """template with each %NAME% replaced by values['name']"""
    def value(match):
        key = match[1].lower()
        if key not in values:
            raise ChainError(f'no value for %{match[1]}%')
        return str(values[key])

    return PLACEHOLDER.sub(value, template)


def last_set(jobs, output, prefix='needs'):
    """The output of the last of jobs that set it: [prefix.last.outputs.o, ...]"""
    return [f'{prefix}.{job}.outputs.{output}' for job in reversed(jobs)]


def joined(output):
    return f"join(needs.*.outputs.{output}, '')"


def flow(items):
    return '[' + ', '.join(items) + ']'


def folded(terms, separator, indent):
    """terms joined by separator, in lines of at most WIDTH at indent (a >- scalar)"""
    lines, line = [], ''
    for term in terms:
        piece = f'{line} {separator} {term}' if line else term
        if line and indent + len(piece) > WIDTH:
            lines.append(line)
            piece = f'{separator} {term}'
        line = piece
    lines.append(line)
    return ('\n' + ' ' * indent).join(lines)


# --- Shared pieces. ---

CACHE_SECRETS = ('ZELIUM_CACHE_ENDPOINT', 'ZELIUM_CACHE_CA_CERT', 'ZELIUM_CACHE_CLIENT_CERT',
                 'ZELIUM_CACHE_CLIENT_KEY')
CACHE_INPUTS = ('cache-endpoint', 'cache-ca-cert', 'cache-client-cert', 'cache-client-key')


def cache_inputs(condition):
    """The build actions' cache credentials (10 spaces in), empty unless condition"""
    return ''.join(f"          {name}: ${{{{ {condition} && secrets.{secret} || '' }}}}\n"
                   for name, secret in zip(CACHE_INPUTS, CACHE_SECRETS))


def cache_env():
    return ''.join(f'          {secret}: ${{{{ secrets.{secret} }}}}\n' for secret in CACHE_SECRETS)


def secret_declarations(names):
    return ''.join(f'      {name}:\n        required: false\n' for name in names)


SETUP = '''\
  # No build code: whether the build compares its link with one without the ThinLTO cache
  # (`thinlto plan`: auto checks until three checks in a row passed, then weekly; a release
  # always checks a cache it restored).
  setup:
    name: Plan the build
    runs-on: ubuntu-latest
    timeout-minutes: 10
    permissions:
      contents: read
      actions: read
    outputs:
      check: ${{ steps.plan.outputs.check }}
    steps:
      # The CI package that every job which runs no build code uses.
      - &zelium
%TRUSTED%      - id: plan
        env:
          GH_TOKEN: ${{ github.token }}
          MODE: ${{ inputs.thinlto-check }}
          RELEASE: %RELEASE%
          ELIGIBLE: >-
            ${{ %ELIGIBLE% }}
          WHY_NOT: %WHY%
        run: >-
          %CI% thinlto plan --schedule --mode "$MODE" --release "$RELEASE"
          --eligible "$ELIGIBLE" --why-not "$WHY_NOT"%LEGACY%
'''

SIGN_FIRST = '''\
%WHO%  %ID%:
    name: %NAME%
    needs: %BUILD%
    if: >-
      %WHEN%
    runs-on: ubuntu-latest
    timeout-minutes: 30
%ON_ERROR%    permissions: &sign
      contents: read
      id-token: write
      attestations: write
    env:
      %NUMBER%: "%N%"
    steps: &sign-manifest
      - *zelium
      - uses: actions/setup-go@PIN
        with:
          go-version-file: zelium/tools/reapi-trust-proxy/go.mod
          cache: false
      - uses: actions/download-artifact@PIN
        with:
          name: zelium-cache-manifest-${{ inputs.arch }}-${{ env.%NUMBER% }}
          path: manifest
      - name: Build reapi-trust-proxy
        id: proxy
        run: >-
          %PROXY_BUILD%
      # Before the attestation: the manifest the build job reported, and one the proxy accepts
      # for the slot. The attestation signs the copy that was checked.
      - name: Check the manifest
        id: check
        env:
          MODE: %MODE%
          SHA256: ${{ join(needs.*.outputs.manifest-sha256, '') }}
%PROXY_ENV%        run: >-
          %CI% cache inspect-manifest --manifest manifest/ac.new.zst
          --expected-sha256 "$SHA256" --slot "$ZELIUM_CACHE_SLOT" --mode "$MODE"
          %PROXY_ARGS%
      - uses: actions/attest-build-provenance@PIN
        with:
          subject-path: ${{ steps.check.outputs.manifest }}
      # After it, so that a job that finds the new manifest can verify it.
      - name: Publish the manifest
        env:
          MODE: %MODE%
          SHA256: ${{ join(needs.*.outputs.manifest-sha256, '') }}
          MANIFEST: ${{ steps.check.outputs.manifest }}
%PROXY_ENV%%SECRETS%        run: >-
          %CI% cache publish-manifest --manifest "$MANIFEST"
          --expected-sha256 "$SHA256" --slot "$ZELIUM_CACHE_SLOT" --mode "$MODE"
          %PROXY_ARGS%
'''

SIGN_NEXT = '''\
  %ID%:
    name: %NAME%
    needs: %BUILD%
    if: >-
      %WHEN%
    runs-on: ubuntu-latest
    timeout-minutes: 30
%ON_ERROR%    permissions: *sign
    env:
      %NUMBER%: "%N%"
    steps: *sign-manifest
'''

THINLTO = '''\
  # Runs no build code, and signs as this workflow on main, which a later build verifies before it
  # unpacks the archive. Resets the slot when a check found differences; publishes the archive of
  # a link without a restored cache, or of one with a restored cache this run checked. `thinlto
  # plan` counts the two verdict steps in earlier runs.
  thinlto:
    name: Publish the ThinLTO cache
    needs: %NEEDS%
    if: >-
      !cancelled() && %WRITE% &&
      (%VERDICT% == 'differ' ||
      %ARCHIVE% != '' && !contains(needs.*.result, 'failure'))
    runs-on: ubuntu-latest
    timeout-minutes: 60
%ON_ERROR%    permissions: *sign
    env:
      ARCHIVE_SHA256: ${{ %ARCHIVE% }}
      BASE: ${{ %BASE% }}
      VERDICT: ${{ %VERDICT% }}
    steps:
      - *zelium
      - name: Decide what to publish
        id: decide
        run: >-
          %CI% thinlto publish-action --verdict "$VERDICT"
          --archive-sha256 "$ARCHIVE_SHA256" --base "$BASE" --checked "${VERDICT:+true}"
      - name: ThinLTO cache check passed
        if: env.VERDICT == 'identical'
        run: echo "The link with the restored cache gave the same bytes as one without it"
      - name: ThinLTO cache check found differences
        if: env.VERDICT == 'differ'
        run: >-
          echo "::warning title=ThinLTO cache::The link with the restored cache gave other
          bytes than one without it; resetting $ZELIUM_CACHE_SLOT.thinlto"
      - uses: actions/setup-go@PIN
        if: steps.decide.outputs.action != 'none'
        with:
          go-version-file: zelium/tools/reapi-trust-proxy/go.mod
          cache: false
      - name: Build reapi-trust-proxy
        id: proxy
        if: steps.decide.outputs.action != 'none'
        run: >-
          %PROXY_BUILD%
      - uses: actions/download-artifact@PIN
        if: steps.decide.outputs.action == 'publish'
        with:
          name: zelium-thinlto-${{ inputs.arch }}
          path: archive
      # Before the attestation: the archive the build job reported, whole (zstd's checksums,
      # tar's end and nothing after it), in the format and of the slot that `thinlto pack` writes.
      - name: Check the archive
        if: steps.decide.outputs.action == 'publish'
        env:
          ARCH: ${{ inputs.arch }}
        run: |
          mv "archive/thinlto-$ARCH.tar.zst" thinlto.tar.zst
          %CI% artifact verify thinlto.tar.zst \\
            --expected-sha256 "$ARCHIVE_SHA256"
          %CI% thinlto check --platform %PLATFORM% \\
            thinlto.tar.zst "$ZELIUM_CACHE_SLOT.thinlto"
      - uses: actions/attest-build-provenance@PIN
        if: steps.decide.outputs.action == 'publish'
        with:
          subject-path: thinlto.tar.zst
      - name: Reset the ThinLTO cache
        if: steps.decide.outputs.action == 'reset'
        env:
          MODE: %MODE%
%PROXY_ENV%%SECRETS%        run: >-
          %CI% cache reset-file --slot "$ZELIUM_CACHE_SLOT.thinlto"
          --mode "$MODE" %PROXY_ARGS%
      # The archive replaces the slot's only while the slot holds the one this build restored
      # (anything after a cold link): a build never puts back what a check reset.
      - name: Publish the ThinLTO cache
        if: steps.decide.outputs.action == 'publish'
        env:
          MODE: %MODE%
%PROXY_ENV%%SECRETS%        run: >-
          %CI% cache publish-file --file thinlto.tar.zst
          --expected-sha256 "$ARCHIVE_SHA256" --slot "$ZELIUM_CACHE_SLOT.thinlto"
          --base "$BASE" --mode "$MODE" %PROXY_ARGS%
'''

GATE = '''\
  # A release ships a link that started from a restored ThinLTO cache only when this run compared
  # it with a link without the cache and found the same bytes. ok says whether the link passes
  # that, for any build; only a release fails here.
  gate:
    name: Check the ThinLTO link
    needs: %NEEDS%
    if: >-
      %WHEN%
    runs-on: ubuntu-latest
    timeout-minutes: 10
    outputs:
      ok: ${{ steps.gate.outputs.ok }}
    steps:
      - *zelium
      - id: gate
        env:
          RELEASE: %RELEASE%
          BASE: ${{ %BASE% }}
          VERDICT: ${{ %VERDICT% }}
        run: >-
          %CI% thinlto gate --release "$RELEASE"
          --base "$BASE" --verdict "$VERDICT"
'''

DELETE_TREE = '''\
  # The tree is tens of GB and billed by the hour; once packaged it is not needed. After a
  # failure it stays, so that "Re-run failed jobs" continues from it.
  %ID%:
    name: Delete the build tree
    needs: %NEEDS%
    if: >-
      %WHEN%
    runs-on: ubuntu-latest
    timeout-minutes: 15
    permissions:
      contents: read
      actions: write
    steps:
      - *zelium
      - env:
          GH_TOKEN: ${{ github.token }}
          ARCH: ${{ inputs.arch }}
        run: %CI% artifact delete %ARTIFACTS%
'''


def comment(text):
    """text as a comment of a job, in lines of at most WIDTH"""
    return textwrap.fill(text, WIDTH, initial_indent='  # ', subsequent_indent='  # ') + '\n'


def on_error(continue_on_error):
    return '    continue-on-error: true\n' if continue_on_error else ''


def setup(trusted, release, eligible, why, legacy_job=None):
    legacy = f"\n          --legacy-job '{legacy_job}'" if legacy_job else ''
    # The checkout's lines without their '      - ', under the anchor.
    anchored = trusted.replace('      - uses:', '        uses:', 1)
    return fill(SETUP, trusted=anchored, release=release, eligible=eligible, why=why,
                legacy=legacy, ci=CI)


def publishing(template, mode, continue_on_error, **values):
    """The template of a job that publishes to the cache, filled; mode: the cache's mode"""
    return fill(template, mode=mode, proxy_build=PROXY_BUILD, proxy_env=PROXY_ENV,
                proxy_args=PROXY_ARGS, ci=CI, secrets=cache_env(),
                on_error=on_error(continue_on_error), **values)


def sign_jobs(prefix, number, builds, name, when, who, mode, continue_on_error):
    """The jobs that sign the manifests of builds, one each: prefix + N"""
    text = []
    for n, build in enumerate(builds, 1):
        text.append('\n' + publishing(SIGN_FIRST if n == 1 else SIGN_NEXT, mode,
                                      continue_on_error, id=f'{prefix}{n}', n=n,
                                      name=name.format(n=n), build=build, when=when(n, build),
                                      number=number, who=comment(who)))
    return text


def thinlto(needs, write, platform, mode, continue_on_error):
    return publishing(THINLTO, mode, continue_on_error, needs=flow(needs), write=write,
                      platform=platform, verdict=joined('thinlto-verdict'),
                      archive=joined('thinlto-sha256'), base=joined('thinlto-base'))


def gate(needs, when, release):
    return fill(GATE, needs=flow(needs), when=when, release=release, ci=CI,
                base=joined('thinlto-base'), verdict=joined('thinlto-verdict'))


def delete_tree(job_id, needs, when, artifacts):
    return fill(DELETE_TREE, id=job_id, needs=flow(needs), when=when, ci=CI, artifacts=artifacts)


# --- Linux: build-parts.yml. ---

LINUX_HEADER = '''\
# Generated by `python3 ci/zelium_ci chain --platform linux` of zeliumhq/zelium; change
# ci/zelium_ci/chain.py there and write this again, not this file.
name: Build (chained jobs)

# The build in %JOBS% parts of up to 6 hours that hand the tree on as an artifact; chain.py says
# who may do what. prep, build_part_N, thinlto_check and package run the build's code; setup,
# cache_part_N, thinlto, gate and attest run zelium's CI package, of the pinned submodule.
# Every job runs on a GitHub-hosted runner: runs-on is one of GitHub's standard labels, which
# prep checks before anything is built.

defaults:
  run:
    shell: bash

on:
  workflow_call:
    inputs:
      arch:
        required: true
        type: string
      runs-on:
        description: "The build jobs' runner: ubuntu-latest, ubuntu-24.04 or ubuntu-22.04"
        required: true
        type: string
      zelium-ref:
        required: false
        type: string
        default: ""
      pgo:
        required: false
        type: boolean
        default: true
      use-cache:
        required: false
        type: boolean
        default: true
      thinlto-check:
        description: auto, always or never (README.md, "ThinLTO cache")
        required: false
        type: string
        default: auto
      repro:
        description: >-
          A build from nothing, to compare with a cached one: a slot of its own that holds no
          manifest, warm-up or ThinLTO cache, read-only
        required: false
        type: boolean
        default: false
      release-build:
        description: Request signing only for a publishable build
        type: boolean
        default: false
      release-check:
        description: Exercise the release path without access to GPG signing keys
        type: boolean
        default: false
      cold-link:
        description: Skip restoring ThinLTO objects, even when the compile cache is enabled
        required: true
        type: boolean
    secrets:
%SECRETS%    outputs:
      packages-sha256:
        description: The package job's sha256sum lines of the packages
        value: ${{ jobs.package.outputs.packages-sha256 }}

# The build jobs'; the jobs that need more ask for it.
permissions:
  contents: read
  attestations: read

env:
  ARCH: ${{ inputs.arch }}
  THINLTO_CHECK: ${{ inputs.thinlto-check }}
  RELEASE_BUILD: ${{ (inputs.release-build || inputs.release-check) && !inputs.repro && inputs.zelium-ref == '' && 'true' || 'false' }}
  COLD_LINK: ${{ (inputs.cold-link || inputs.repro) && 'true' || 'false' }}
  # Only a build of main and of the pinned zelium writes the cache; one of a zelium-ref (anyone's
  # code) or without use-cache gets none of its credentials.
  ZELIUM_CACHE: >-
    ${{ (!inputs.use-cache || inputs.zelium-ref != '') && 'off'
    || (github.ref == 'refs/heads/main' && !inputs.repro) && 'write' || 'read' }}
  ZELIUM_CACHE_SLOT: >-
    ${{ format('linux-{0}-official{1}{2}', inputs.arch, !inputs.pgo && '-nopgo' || '',
    inputs.repro && '-repro' || '') }}

jobs:
'''

LINUX_TRUSTED = '''\
      - uses: actions/checkout@PIN
        with:
          persist-credentials: false
          submodules: true
'''

LINUX_CHECKOUT = '''\
      - uses: actions/checkout@PIN
        with:
          persist-credentials: false
'''

LINUX_WRITE = ("inputs.use-cache && inputs.zelium-ref == '' && !inputs.repro &&\n"
               "      github.ref == 'refs/heads/main'")
# The cache's mode, which the publish commands require to be write.
LINUX_MODE = '${{ env.ZELIUM_CACHE }}'

LINUX_PREP = '''\
  prep:
    name: Prepare the tree
    if: contains(fromJSON('["ubuntu-latest","ubuntu-24.04","ubuntu-22.04"]'), inputs.runs-on)
    runs-on: ${{ inputs.runs-on }}
    timeout-minutes: 360
    steps:
%CHECKOUT%      - uses: ./.github/actions/sources
        with:
          zelium-ref: ${{ inputs.zelium-ref }}
      # A release builds its image from scratch and leaves the Actions cache alone.
      - uses: ./.github/actions/builder-image
        with:
          outputs: type=docker,dest=/tmp/zelium-builder.tar
          no-cache: ${{ env.RELEASE_BUILD == 'true' }}
      - uses: ./.github/actions/upload-artifact
        with:
          name: docker-image-${{ inputs.arch }}
          path: /tmp/zelium-builder.tar
          retention-days: 3
      - uses: ./.github/actions/build
        with:
          step: prepare
          pgo: ${{ inputs.pgo }}
          cache: ${{ env.ZELIUM_CACHE }}
'''

LINUX_FIRST_PART = '''\
  build_part_1:
    name: Build, part 1
    needs: [setup, prep]
    if: "!cancelled() && needs.prep.result == 'success'"
    runs-on: ${{ inputs.runs-on }}
    timeout-minutes: 360
    env:
      ZELIUM_PART: "1"
    outputs: &part-outputs
      status: ${{ steps.build.outputs.status }}
      tree-sha256: ${{ steps.build.outputs.tree-sha256 }}
      manifest-sha256: ${{ steps.build.outputs.manifest-sha256 }}
      thinlto-sha256: ${{ steps.build.outputs.thinlto-sha256 }}
      thinlto-base: ${{ steps.build.outputs.thinlto-base }}
      thinlto-verdict: ${{ steps.build.outputs.thinlto-verdict }}
    # The tree of the part before: the only job of needs with that output.
    steps: &part-steps
%CHECKOUT%      - uses: ./.github/actions/build
        id: build
        with:
          part: ${{ env.ZELIUM_PART }}
          final: ${{ env.ZELIUM_PART == '%LAST%' }}
          tree-sha256: ${{ join(needs.*.outputs.tree-sha256, '') }}
          thinlto-check: ${{ needs.setup.outputs.check }}
          manifest-artifact: zelium-cache-manifest-${{ inputs.arch }}-${{ env.ZELIUM_PART }}
          cache: ${{ env.ZELIUM_CACHE }}
          cache-slot: ${{ env.ZELIUM_CACHE_SLOT }}
%CACHE%'''

LINUX_NEXT_PART = '''\
%COMMENT%  build_part_%N%:
    name: Build, part %N%
    needs: [setup, build_part_%P%, cache_part_%P%]
    if: >-
      !cancelled() && needs.build_part_%P%.result == 'success' &&
      needs.build_part_%P%.outputs.status == 'running'
    runs-on: ${{ inputs.runs-on }}
    timeout-minutes: 360
    env:
      ZELIUM_PART: "%N%"
    outputs: *part-outputs
    steps: *part-steps
'''

LINUX_TAIL = '''\
  # A fresh runner links the browser again without the ThinLTO cache, when the build linked with
  # a restored one, the plan wants it checked and the part that linked had no time to compare.
  thinlto_check:
    name: Link without the ThinLTO cache
    needs: %SETUP_PARTS%
    if: >-
      !cancelled() && !contains(needs.*.result, 'failure') &&
      contains(needs.*.outputs.status, 'completed') && needs.setup.outputs.check == 'true' &&
      %VERDICT% == '' && %BASE% != 'cold' && %BASE% != ''
    runs-on: ${{ inputs.runs-on }}
    timeout-minutes: 150
    outputs:
      thinlto-verdict: ${{ steps.check.outputs.verdict }}
    steps:
%CHECKOUT%      - uses: ./.github/actions/thinlto-check
        id: check
        with:
          tree-sha256: >-
            ${{ %TREE% }}

  # The part that completed the build succeeded, and none failed. The GPG key only reaches a
  # release of main and of the pinned zelium.
  package:
    name: Package
    needs: %PARTS%
    if: >-
      !cancelled() && !contains(needs.*.result, 'failure') &&
      contains(needs.*.outputs.status, 'completed')
    runs-on: ${{ inputs.runs-on }}
    timeout-minutes: 120
    outputs:
      version: ${{ steps.package.outputs.version }}
      packages-sha256: ${{ steps.package.outputs.checksums }}
    steps:
%CHECKOUT%      - uses: ./.github/actions/package
        id: package
        with:
          tree-sha256: >-
            ${{ %TREE% }}
          gpg-private-key: >-
            ${{ %SIGN% && secrets.GPG_PRIVATE_KEY || '' }}
          gpg-passphrase: >-
            ${{ %SIGN% && secrets.GPG_PASSPHRASE || '' }}

%GATE%
  # SLSA build provenance of the packages, signed with this job's identity (build-parts.yml on
  # its ref, GitHub-hosted), of the digests the package job reported: it never sees the tree or
  # the packages. Only for a build of the pinned zelium whose link passed the gate.
  attest:
    name: Attest the packages
    needs: [package, gate]
    if: >-
      !cancelled() && needs.package.result == 'success' && inputs.zelium-ref == '' &&
      needs.gate.outputs.ok == 'true'
    runs-on: ubuntu-latest
    timeout-minutes: 30
    permissions:
      id-token: write
      attestations: write
    steps:
      - name: Check the checksums
        env:
          CHECKSUMS: ${{ needs.package.outputs.packages-sha256 }}
        run: |
          printf '%s\\n' "$CHECKSUMS" | sed '/^$/d' > "$RUNNER_TEMP/checksums.txt"
          cat "$RUNNER_TEMP/checksums.txt"
          if grep -qvE '^[0-9a-f]{64}  zelium-[A-Za-z0-9._+-]+$' "$RUNNER_TEMP/checksums.txt" \\
              || [ "$(wc -l < "$RUNNER_TEMP/checksums.txt")" -lt 5 ]; then
            echo "::error::the package job's checksums are not those of its five files"
            exit 1
          fi
      - uses: actions/attest-build-provenance@PIN
        with:
          subject-checksums: ${{ runner.temp }}/checksums.txt

%THINLTO%
%DELETE%'''

LINUX_SIGN = ("(inputs.release-build && !inputs.release-check && !inputs.repro &&\n"
              "            github.ref == 'refs/heads/main' && inputs.zelium-ref == '')")


def linux(parts):
    ids = [f'build_part_{n}' for n in range(1, parts + 1)]
    text = [fill(LINUX_HEADER, jobs=parts, secrets=secret_declarations(
        ('GPG_PRIVATE_KEY', 'GPG_PASSPHRASE', *CACHE_SECRETS)))]
    text.append(setup(
        LINUX_TRUSTED, '${{ env.RELEASE_BUILD }}',
        "inputs.use-cache && inputs.zelium-ref == '' && inputs.arch == 'x86_64' &&\n"
        "            !inputs.repro && !inputs.cold-link && github.ref == 'refs/heads/main'",
        'only x86_64 builds of main that write the cache publish a ThinLTO cache',
        legacy_job='Check the ThinLTO cache'))
    text.append('\n' + fill(LINUX_PREP, checkout=LINUX_CHECKOUT))
    parts_text = [fill(LINUX_FIRST_PART, checkout=LINUX_CHECKOUT, last=parts,
                       cache=cache_inputs("env.ZELIUM_CACHE != 'off'"))]
    for n in range(2, parts + 1):
        comment = ('  # After the part before and its cache job, so that this part starts from '
                   'the manifest\n  # it published; that job failing (or skipped) does not stop '
                   'the chain.\n') if n == 2 else ''
        parts_text.append(fill(LINUX_NEXT_PART, n=n, p=n - 1, comment=comment))
    signs = sign_jobs('cache_part_', 'ZELIUM_PART', ids, 'Publish the cache manifest, part {n}',
                      lambda n, build: f"!cancelled() && needs.{build}.outputs.manifest-sha256 "
                                       f"!= '' &&\n      {LINUX_WRITE}",
                      "The only jobs that sign the cache's manifests, of a write build (main and "
                      'the pinned zelium). The build goes on when one fails.',
                      LINUX_MODE, continue_on_error=True)
    for part, sign in zip(parts_text, signs):
        text += ['\n' + part, sign]
    after = [*ids, 'thinlto_check', 'package']
    text.append('\n' + fill(
        LINUX_TAIL, setup_parts=flow(['setup', *ids]), parts=flow(ids), checkout=LINUX_CHECKOUT,
        verdict=joined('thinlto-verdict'), base=joined('thinlto-base'),
        tree=folded(last_set(ids, 'tree-sha256'), '||', 12), sign=LINUX_SIGN,
        gate=gate(after, "!cancelled() && needs.package.result == 'success'",
                  '${{ env.RELEASE_BUILD }}'),
        thinlto=thinlto(after, LINUX_WRITE, 'linux', LINUX_MODE, continue_on_error=True),
        delete=delete_tree('cleanup', ['package', 'thinlto_check'],
                           "!cancelled() && needs.package.result == 'success' &&\n"
                           "      needs.thinlto_check.result != 'failure'",
                           '"build-cache-$ARCH" "docker-image-$ARCH"')))
    return ''.join(text)


# --- Windows: build-steps.yml. ---

WINDOWS_HEADER = '''\
# Generated by `python3 ci/zelium_ci chain --platform windows` of zeliumhq/zelium; change
# ci/zelium_ci/chain.py there and write this again, not this file.
name: Build Windows stages

# The build in up to %JOBS% stages of up to 6 hours that hand the tree on as an artifact;
# chain.py says who may do what. stage-N and package run the build's code; setup, cache-N,
# thinlto, gate and delete-tree run zelium's CI package, of the zelium commit.

on:
  workflow_call:
    inputs:
      arch:
        description: x64 or arm64
        required: true
        type: string
      profile:
        description: official or fast
        required: true
        type: string
      zelium-sha:
        description: zeliumhq/zelium commit
        required: true
        type: string
      runs-on:
        description: The label of the GitHub-hosted runner the Windows jobs run on
        required: true
        type: string
      cache:
        description: >-
          zelium's remote cache: off, read, or write (only main's builds of a zelium commit on
          zelium's main, on one of GitHub's standard Windows images; main.yml's cache job decides)
        required: false
        default: 'off'
        type: string
      warm-key:
        description: >-
          <Helium version>-<12 hex digits of its helium-chromium commit>, for the manifests of a
          cache warm-up of this Helium (warm-helium-cache.yml)
        required: false
        default: ''
        type: string
      cold-link:
        description: Skip restoring the link cache for reproducibility builds
        required: true
        type: boolean
      release-build:
        description: Apply the release checks before packaging
        type: boolean
        default: false
      release-check:
        description: Exercise the release path without access to code signing credentials
        required: true
        type: boolean
      thinlto-check:
        description: auto, always or never (or true and false); README.md, "ThinLTO cache"
        required: false
        default: auto
        type: string
      repro-slot:
        description: >-
          A reproducibility build's own slot: every stage only reads, from this slot and its
          shards' manifests, without a ThinLTO cache
        required: false
        default: ''
        type: string
    # main.yml passes the cache's only to a build that uses it, and the signing ones only to a
    # release from main.
    secrets:
%SECRETS%    outputs:
      packages-sha256:
        description: The sha256sum lines of the packages, from the job that made them
        value: >-
          ${{ %PACKAGES% }}
      thinlto-ok:
        description: Whether the link may be released, as far as the ThinLTO cache goes
        value: ${{ jobs.gate.outputs.ok }}

# The build jobs'; the jobs that need more ask for it.
permissions:
  contents: read
  attestations: read

env:
  COLD_LINK: ${{ inputs.cold-link && 'true' || 'false' }}
  HELIUM_KEY: ${{ inputs.warm-key }}
  ZELIUM_CACHE_SLOT: win-${{ inputs.arch }}-${{ inputs.profile }}
  # The signing credentials go only to a release of main, and only to the package job: a stage
  # that finishes the build of a release leaves the packaging to a fresh runner.
  SIGNING: ${{ inputs.release-build && !inputs.release-check && inputs.repro-slot == '' && github.ref == 'refs/heads/main' }}

jobs:
'''

WINDOWS_TRUSTED = '''\
      - uses: actions/checkout@PIN
        with:
          repository: zeliumhq/zelium
          ref: ${{ inputs.zelium-sha }}
          path: zelium
          persist-credentials: false
          sparse-checkout: |
            ci
            tools/reapi-trust-proxy
'''

WINDOWS_CHECKOUT = '''\
      - name: Keep line endings
        run: git config --global core.autocrlf false
      - uses: actions/checkout@PIN
        with:
          submodules: recursive
          persist-credentials: false
      - uses: ./.github/actions/prepare-environment
        with:
          zelium-sha: ${{ inputs.zelium-sha }}
'''

WINDOWS_WRITE = "inputs.cache == 'write' && github.ref == 'refs/heads/main'"
# The cache's mode, which the publish commands require to be write.
WINDOWS_MODE = '${{ inputs.cache }}'

SIGNING_INPUTS = (('azure-tenant-id', 'secrets.AZURE_TENANT_ID'),
                  ('azure-client-id', 'secrets.AZURE_CLIENT_ID'),
                  ('azure-client-secret', 'secrets.AZURE_CLIENT_SECRET'),
                  ('azure-signing-endpoint', 'secrets.AZURE_SIGNING_ENDPOINT'),
                  ('azure-signing-account', 'secrets.AZURE_SIGNING_ACCOUNT'),
                  ('azure-signing-certificate-name', 'secrets.AZURE_SIGNING_CERTIFICATE_NAME'),
                  ('windows-pfx-base64', 'secrets.WINDOWS_PFX_BASE64'),
                  ('windows-pfx-password', 'secrets.WINDOWS_PFX_PASSWORD'),
                  ('evs-account-name', 'vars.EVS_ACCOUNT_NAME'),
                  ('evs-passwd', 'secrets.EVS_PASSWD'))
SIGNING_SECRETS = tuple(value.split('.', 1)[1] for _, value in SIGNING_INPUTS
                        if value.startswith('secrets.'))

WINDOWS_FIRST_STAGE = '''\
  stage-1:
    name: Stage 1
    needs: setup
    runs-on: ${{ inputs.runs-on }}
    timeout-minutes: 360
    env:
      ZELIUM_STAGE: "1"
    outputs: &stage-outputs
      finished: ${{ steps.stage.outputs.finished }}
      tree-sha256: ${{ steps.stage.outputs.tree-sha256 }}
      manifest-sha256: ${{ steps.stage.outputs.manifest-sha256 }}
      thinlto-sha256: ${{ steps.stage.outputs.thinlto-sha256 }}
      thinlto-base: ${{ steps.stage.outputs.thinlto-base }}
      thinlto-verdict: ${{ steps.stage.outputs.thinlto-verdict }}
      packages-sha256: ${{ steps.package.outputs.packages-sha256 }}
    # The tree of the stage before: the only job of needs with that output.
    steps: &stage-steps
%CHECKOUT%      - uses: ./.github/actions/stage
        id: stage
        with:
          arch: ${{ inputs.arch }}
          profile: ${{ inputs.profile }}
          tree-sha256: ${{ join(needs.*.outputs.tree-sha256, '') }}
          job-minutes: 360
          manifest-artifact: zelium-cache-manifest-${{ inputs.arch }}-${{ env.ZELIUM_STAGE }}
          cache: ${{ inputs.cache }}
%CACHE%          cache-warm-key: ${{ inputs.warm-key }}
          thinlto-check: ${{ needs.setup.outputs.check }}
          repro-slot: ${{ inputs.repro-slot }}
          package-allowed: ${{ env.SIGNING != 'true' }}
      - uses: ./.github/actions/package
        id: package
        if: steps.stage.outputs.package-here == 'true'
        with:
          arch: ${{ inputs.arch }}
'''

WINDOWS_NEXT_STAGE = '''\
%COMMENT%  stage-%N%:
    name: Stage %N%
    needs: [setup, stage-%P%, cache-%P%]
    if: >-
      !cancelled() && needs.stage-%P%.result == 'success' &&
      needs.stage-%P%.outputs.finished == 'false' &&
      (needs.cache-%P%.result != 'failure' || needs.stage-%P%.outputs.tree-sha256 != '')
    runs-on: ${{ inputs.runs-on }}
    timeout-minutes: 360
    env:
      ZELIUM_STAGE: "%N%"
    outputs: *stage-outputs
    steps: *stage-steps
'''

WINDOWS_TAIL = '''\
  # The build finished in a stage without the time to compare (when planned) and package there,
  # or it is a release, whose signing credentials no stage gets: a fresh runner does both from
  # the tree that stage handed on.
  package:
    name: Package
    needs: %SETUP_STAGES%
    if: >-
      !cancelled() && !failure() && contains(needs.*.outputs.finished, 'true') &&
      %PACKAGES% == ''
    runs-on: ${{ inputs.runs-on }}
    timeout-minutes: 360
    outputs:
      thinlto-verdict: ${{ steps.stage.outputs.thinlto-verdict }}
      packages-sha256: ${{ steps.package.outputs.packages-sha256 }}
    steps:
%CHECKOUT%      - uses: ./.github/actions/stage
        id: stage
        with:
          arch: ${{ inputs.arch }}
          profile: ${{ inputs.profile }}
          tree-sha256: >-
            ${{ %TREE% }}
          save-tree: false
          job-minutes: 360
          cache: ${{ inputs.cache == 'off' && 'off' || 'read' }}
%CACHE%          cache-warm-key: ${{ inputs.warm-key }}
          thinlto-check: ${{ needs.setup.outputs.check }}
          repro-slot: ${{ inputs.repro-slot }}
      - name: Check that the build is complete
        if: steps.stage.outputs.finished != 'true'
        run: throw 'The tree handed on did not finish building'
      # Before anything is signed.
      - name: Require a passed comparison of a release's checked link
        if: >-
          inputs.release-build && steps.stage.outputs.thinlto-check == 'true' &&
          steps.stage.outputs.thinlto-verdict != 'identical'
        run: throw 'The link did not pass the ThinLTO comparison'
      - uses: ./.github/actions/package
        id: package
        with:
          arch: ${{ inputs.arch }}
%SIGNING%
  incomplete:
    name: Check the build finished
    needs: stage-%LAST%
    if: needs.stage-%LAST%.outputs.finished == 'false'
    runs-on: ubuntu-latest
    timeout-minutes: 5
    steps:
      - env:
          ARCH: ${{ inputs.arch }}
        run: |
          echo "::error::%LAST% stages did not finish the build. Write the chain with more" \\
            "(chain --jobs) or use a larger runner. The tree of the last stage, if it" \\
            "handed one on, is kept for a day as the artifact zelium-tree-$ARCH."
          exit 1

%GATE%
%THINLTO%
%DELETE%'''


def windows(stages):
    ids = [f'stage-{n}' for n in range(1, stages + 1)]
    text = [fill(WINDOWS_HEADER, jobs=stages,
                 packages=folded(last_set([*ids, 'package'], 'packages-sha256', 'jobs'), '||',
                                 10),
                 secrets=secret_declarations((*CACHE_SECRETS, *SIGNING_SECRETS)))]
    text.append(setup(
        WINDOWS_TRUSTED, '${{ inputs.release-build }}',
        "inputs.cache == 'write' && inputs.profile == 'official' && inputs.arch == 'x64' &&\n"
        "            inputs.repro-slot == '' && !inputs.cold-link",
        'only official x64 builds that write the cache publish a ThinLTO cache'))
    cache = cache_inputs("inputs.cache != 'off'")
    stage_text = [fill(WINDOWS_FIRST_STAGE, checkout=WINDOWS_CHECKOUT, cache=cache)]
    for n in range(2, stages + 1):
        comment = ('  # After the stage before and its cache job, whose manifest this stage '
                   'loads and extends.\n  # A failed cache job loses that stage\'s results to '
                   'the cache, not to the build: with\n  # its tree, the chain goes on.\n'
                   ) if n == 2 else ''
        stage_text.append(fill(WINDOWS_NEXT_STAGE, n=n, p=n - 1, comment=comment))
    signs = sign_jobs('cache-', 'ZELIUM_STAGE', ids, 'Sign the cache of stage {n}',
                      lambda n, build: f"{WINDOWS_WRITE} &&\n      needs.{build}.outputs."
                                       "manifest-sha256 != ''",
                      "The only jobs that sign the cache's manifests, in write mode: main.yml's, "
                      "for a stage on one of GitHub's standard Windows images, of a zelium "
                      'commit on main.', WINDOWS_MODE, continue_on_error=False)
    for stage, sign in zip(stage_text, signs):
        text += ['\n' + stage, sign]
    signing = ''.join(f"          {name}: ${{{{ env.SIGNING == 'true' && {value} || '' }}}}\n"
                      for name, value in SIGNING_INPUTS)
    after = [*ids, 'package']
    packaged = f"{joined('packages-sha256')} != ''"
    text.append('\n' + fill(
        WINDOWS_TAIL, setup_stages=flow(['setup', *ids]), packages=joined('packages-sha256'),
        checkout=WINDOWS_CHECKOUT, cache=cache, signing=signing, last=stages,
        tree=folded(last_set(ids, 'tree-sha256'), '||', 12),
        gate=gate(after, f'!cancelled() && {packaged}', '${{ inputs.release-build }}'),
        thinlto=thinlto(after, WINDOWS_WRITE, 'windows', WINDOWS_MODE,
                        continue_on_error=False),
        delete=delete_tree('delete-tree', after, f'!cancelled() && !failure() && {packaged}',
                           '"zelium-tree-$ARCH"')))
    return ''.join(text)


GENERATORS = {'linux': linux, 'windows': windows}


def generate(platform, jobs=None, pins=None):
    """The workflow of a platform's chain of jobs (DEFAULT_JOBS of them), pinned with pins"""
    if platform not in GENERATORS:
        raise ChainError(f'no chain for the platform {platform!r}')
    jobs = DEFAULT_JOBS[platform] if jobs is None else jobs
    if not 1 <= jobs <= MAX_JOBS:
        raise ChainError(f'a chain has 1 to {MAX_JOBS} jobs, not {jobs}')
    text = GENERATORS[platform](jobs)
    text = re.sub(r'\n{3,}', '\n\n', text).rstrip('\n') + '\n'
    return pin(text, pins or {})


def read_pins(patterns):
    """pins_of() the files that the patterns (paths or globs) name"""
    texts = []
    for pattern in patterns:
        for path in sorted(glob.glob(pattern)) or [pattern]:
            try:
                texts.append((path, Path(path).read_text(encoding='utf-8')))
            except (OSError, UnicodeDecodeError) as error:
                raise ChainError(f'cannot read the pin file {path}: {error}') from error
    return pins_of(texts)


def check(path, text):
    """('', True) when path holds text, else (a unified diff, False)"""
    path = Path(path)
    try:
        current = path.read_text(encoding='utf-8') if path.is_file() else ''
    except (OSError, UnicodeDecodeError):
        current = ''
    if current == text:
        return '', True
    return ''.join(difflib.unified_diff(current.splitlines(True), text.splitlines(True),
                                        f'{path} (now)', f'{path} (generated)')), False


def main(argv=None):
    parser = argparse.ArgumentParser(prog='chain', description=__doc__.split('\n\n', 1)[0])
    parser.add_argument('--platform', choices=sorted(GENERATORS), required=True)
    parser.add_argument('--output', required=True,
                        help='the workflow: ' + ', '.join(f'{k} {v}' for k, v in FILES.items()))
    parser.add_argument('--pins', action='append', required=True,
                        help='a file (or glob) whose `uses:` lines pin the actions (repeatable)')
    parser.add_argument('--jobs', type=int, help='parts or stages (default: ' + ', '.join(
        f'{k} {v}' for k, v in DEFAULT_JOBS.items()) + ')')
    parser.add_argument('--check', action='store_true',
                        help='exit 1 with a diff when OUTPUT is not what this writes')
    args = parser.parse_args(argv)
    try:
        text = generate(args.platform, args.jobs, read_pins(args.pins))
    except ChainError as error:
        print(f'chain: error: {error}', file=sys.stderr)
        return 1
    if args.check:
        diff, same = check(args.output, text)
        if same:
            print(f'{args.output} is up to date')
            return 0
        sys.stdout.write(diff)
        print(f'chain: {args.output} is not what chain --platform {args.platform} writes',
              file=sys.stderr)
        return 1
    output = Path(args.output)
    output.parent.mkdir(parents=True, exist_ok=True)
    with open(output, 'w', encoding='utf-8', newline='\n') as file:
        file.write(text)
    print(f'Wrote {output} ({text.count(chr(10))} lines)')
    return 0
