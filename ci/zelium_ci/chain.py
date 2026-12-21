"""The build-chain workflow of a platform, written out: GitHub Actions has no loops.

A GitHub-hosted job ends after 6 hours, and a Chromium build takes longer on its 2 cores. So the
build is a chain of jobs that each build until their time is nearly up and hand the tree to the
next one as an artifact; a build that finishes early skips the rest. This writes that chain:

    linux     .github/workflows/build-parts.yml of zelium-linux: 4 parts
    windows   .github/workflows/build-steps.yml of zelium-windows: 12 stages
    macos     .github/workflows/build-parts.yml of zelium-macos: 8 parts

    python3 ci/zelium_ci chain --platform linux|windows|macos --output FILE --pins FILE...
        [--jobs N] [--check]

--pins names files that pin the actions (`uses: owner/name@<commit> # v<tag>`), such as the
caller's other workflows and actions: Dependabot updates those, and this takes the pins from
there. --check exits 1 with a unified diff when FILE is not what this writes.

The jobs of a chain differ only in their number, which each has in its env (ZELIUM_PART or
ZELIUM_STAGE), and in the job before them: the first of them holds the steps and outputs as
YAML anchors, the others alias them.

Who may do what, in every chain:

- The build jobs (parts, stages, the package, comparison and repack jobs) run the build's code
  with contents: read and attestations: read (to verify what they load). They sign nothing, get
  the cache's credentials only when the build uses the cache, and never a signing key: no job
  that touches the source or build tree has GPG_*, AZURE_*, WINDOWS_PFX_* or EVS_* in its
  reach. No job gets a token that writes to another repository.
- The jobs that sign (cache_part_N or cache-N, thinlto, and on Linux and macOS attest) run no
  build code, on GitHub-hosted runners, with the CI package of a trusted zelium: on Linux and
  macOS the submodule the repository pins, which the setup job checks is on zelium's main
  (trusted-zelium) before anything loads it; on Windows the zelium commit, which write mode
  requires to be on zelium's main. Only they have id-token: write and attestations: write, and
  their workflow file on main is the certificate identity that builds verify, so its name never
  changes. Those that write the cache run in the environment cache-write.
- The release's signing keys reach only jobs in the environment release that run no build code
  and see only the files they sign, each checked against the digest the job before reported: on
  Linux gpg_sign (the tarball's detached signature), on macOS gpg_sign (the disk image's), on
  Windows sign (the binaries) and sign-installers (the installers repack assembled from them).
  The macOS app is signed ad hoc only (no identity, no key), in the package job.
- Every hand-over is bound to a SHA-256 that the producing job reported as a job output, which
  no other job can set: the tree (tree-sha256, from the first part or stage on, which prepares
  it), each cache manifest (manifest-sha256, in an artifact of its own per job,
  zelium-cache-manifest-<arch>-<N>), the ThinLTO archive (thinlto-sha256), the packages
  (packages-sha256: sha256sum lines), and on the way to a signed release the unsigned and signed
  binaries, the repacked packages and the signatures (unsigned-pe-sha256, signed-pe-sha256,
  repacked-sha256, signatures-sha256: digests of `artifact hash` sets).
- What the link started from (thinlto-base) is `cache run`'s own finding, handed from job to job
  (thinlto-base-out, thinlto-base-in), never the build's word.
- Every build but a reproducibility one, a release included, loads a cache warm-up's manifests
  (cache-warm-key), and `cache run` loads only those it verified: signed by
  warm-helium-shard.yml on main (refs/heads/main), on a GitHub-hosted runner, in the slots of
  the exact Helium version and commit (<Helium version>-<12 hex digits>), of the current epoch
  and not revoked. A reproducibility build loads none.
- The jobs that need reapi-trust-proxy build it from their own checkout of zelium.

The cache's epoch: the repository variable ZELIUM_CACHE_MIN_EPOCH (empty or 0: none) appends
_e<N> to every slot name and turns down every file of an older epoch (cache run --min-epoch N).
Raising it starts every slot over; ci/revoked.txt turns down single files for good (README.md,
"Revoking cache files").

What the chains expect of the platform repositories' composite actions (inputs -> outputs). A
name in brackets is new in this version of the chains:

    linux    ./.github/actions/sources: zelium-ref; in build_part_1 only
             ./.github/actions/builder-image: outputs (type=docker: into Docker, no file),
               no-cache; in build_part_1 only
             ./.github/actions/build: part, final, [pgo], tree-sha256 ('' for part 1),
               thinlto-check, [in-part-check], manifest-artifact, cache, cache-slot,
               [cache-min-epoch], [cache-warm-key] (auto: the tree's Helium; '' for a
               repro build: no warm-up manifests), [thinlto-base-in], cache-endpoint,
               cache-ca-cert, cache-client-cert, cache-client-key -> status (running or
               completed), tree-sha256, manifest-sha256, thinlto-sha256, thinlto-base,
               [thinlto-base-out], thinlto-verdict
               It takes no step input. Part 1 prepares the tree in place (pgo: with a PGO
               profile), in the image that builder-image loaded and in the build's container, as
               untrusted code like the compile, then builds on; it uploads that image as
               docker-image-<arch> (zelium-builder.tar, bound to the tree by its SHA-256 in the
               tree's docker-image.sha256) only when a later job loads it: a later part, or
               thinlto_check after a completing part that did not compare its link. A part after
               the first fails without a tree-sha256, and loads the image the tree names.
               `cache run` gets --min-epoch, --revoked-file "$ZELIUM_CI/revoked.txt" and
               --thinlto-base-in; thinlto-base and thinlto-base-out are its thinlto-base output
               (thinlto-base of the completing part only), never what the build reports. With
               in-part-check, the completing part links again without the cache when `thinlto
               stage-plan --compare-only` finds the time, and reports thinlto-verdict as
               `thinlto verdict` finds it on the host, outside the build's container
             ./.github/actions/thinlto-check: tree-sha256 -> verdict
             ./.github/actions/package: tree-sha256 -> version, checksums; it gets no GPG key
               and signs nothing: gpg_sign signs the tarball, from its artifact
               zelium-<version>-<arch>-linux, which then holds the tarball alone
             ./.github/workflows/smoke.yml: arch
    windows  ./.github/actions/prepare-environment: zelium-sha
             ./.github/actions/stage: arch, profile, tree-sha256, save-tree, job-minutes,
               manifest-artifact, cache, [cache-slot], [cache-min-epoch], cache-endpoint,
               cache-ca-cert, cache-client-cert, cache-client-key, cache-warm-key ('' for a
               repro build), thinlto-check, [thinlto-base-in], repro-slot, package-allowed ->
               finished, package-here, tree-sha256, manifest-sha256, thinlto-check,
               thinlto-sha256, thinlto-base, [thinlto-base-out], thinlto-verdict
               `cache run` as on Linux; the build forwards no thinlto-link-base (cache run
               refuses the name)
             ./.github/actions/package: arch, [prepare-signing] -> packages-sha256 (uploads
               zelium-windows-<arch>), or with prepare-signing true: [unsigned-pe-sha256]
               (uploads zelium-unsigned-pe-<arch>: the binaries to sign, and what repack needs
               besides the tree), no packages-sha256; it gets no signing input
             [./.github/actions/sign]: what (binaries or installers), input, output (directories
               of the job's workspace), and the signing inputs: azure-tenant-id,
               azure-client-id, azure-client-secret, azure-signing-endpoint,
               azure-signing-account, azure-signing-certificate-name, windows-pfx-base64,
               windows-pfx-password, and for binaries evs-account-name and evs-passwd ->
               output holds exactly the signed files (installers: the three packages)
             [./.github/actions/repack]: arch, signed-pe (a checked directory), tree-sha256 ->
               repacked-sha256, uploading zelium-repacked-<arch> (installers not signed yet)
             ./.github/workflows/smoke.yml: arch
    macos    every one new; the scripts run in the images' bash 3.2 as well as a later one
             ./.github/actions/zelium-ci: -> dir, root, sha, setting ZELIUM_CI and
               ZELIUM_CI_ROOT, as zelium-linux's: ci/ and tools/reapi-trust-proxy/ of the zelium
               commit the repository pins as its submodule zelium (HEAD:zelium); python3 on PATH
               is 3.10 or newer (the package's floor) on the macOS runners too
             ./.github/actions/build: part, final, zelium-ref, pgo, tree-sha256 ('' for part
               1), thinlto-check, in-part-check, manifest-artifact, cache, cache-slot,
               cache-min-epoch, cache-warm-key, thinlto-base-in, cache-endpoint, cache-ca-cert,
               cache-client-cert, cache-client-key -> Linux's outputs
               It takes no step input. Part 1 fetches the sources (of zelium-ref, when given)
               and prepares the tree in place on the runner, with the image's Xcode: no
               container and no image to hand on; every part hands the tree on as
               build-cache-<arch>, which a later part checks against tree-sha256. It sets up Go
               for reapi-trust-proxy, which the images lack. With the cache, gn gen follows
               Helium's configure_siso.py with --reapi_backend_config_path=nativelink.star, and
               siso gets `siso-flags --platform macos` (instance main, the proxy on loopback).
               `cache run` and in-part-check as on Linux, with --platform macos. The binaries'
               names are paths that hold spaces: the relink targets are the lines of `thinlto
               targets --platform macos`, one a line, never a list split at blanks, and aside,
               put-back and verdict get --platform macos too
             ./.github/actions/thinlto-check: tree-sha256 -> verdict
             ./.github/actions/package: tree-sha256 -> version, checksums (one sha256sum line:
               zelium_<version>_<arch>-macos.dmg); it signs the app ad hoc (codesign --sign -)
               and nothing else, and uploads zelium-macos-<arch>, which holds the disk image
               alone
             ./.github/actions/smoke: arch, dir (a directory that holds the checked disk image
               alone) -> runs `smoke --dmg` on it

An empty output means none: no tree handed on, no manifest, no archive, no packages. The job that
finishes the build reports thinlto-base (cold, or the SHA-256 of the archive restored) and
uploads its archive as zelium-thinlto-<arch> (thinlto-<arch>.tar.zst); the job that compared
the link with one without the cache reports thinlto-verdict (identical, differ or incomplete).
The finishing job decides with `thinlto stage-plan` whether it compares (and on Windows packages)
itself; the package job of Windows compares when the stage did not, and the thinlto_check job of
Linux and macOS when the part did not. With the input smoke, the chain runs smoke.yml (on macOS
its job smoke, with the smoke action, on a runner of the disk image's architecture: macos-26 for
arm64, macos-26-intel for x64) as soon as the packages are there, without waiting for the
ThinLTO cache's publishing (on Linux and macOS, nor for the signature); a failed smoke test fails
the chain's workflow, and so the job that calls it.

The callers: they call the chain with smoke: true in place of a smoke job of their own. Linux's
passes GPG_PRIVATE_KEY and GPG_PASSPHRASE for gpg_sign and reads signatures-sha256 (the set of
zelium-signatures-<arch>: <tarball>.asc) next to packages-sha256; macOS' likewise (<disk
image>.asc); Windows' gets packages-sha256 of sign-installers for a signed release (the workflow
output names the last job that set it).

No chain publishes a release: a release holds every architecture, and a chain builds one. The
callers' publish job, after the chain of each architecture, runs no build code, downloads the
packages (and signatures) of each, checks each set against the chain's packages-sha256 (and
signatures-sha256), writes SHA256SUMS-<arch>.txt from packages-sha256 and runs `release
verify-packages` before `release publish`. On macOS that is ./.github/actions/publish: arches,
packages-sha256 and signatures-sha256 of each, signed, release-to (zelium-macos or zelium-dev)
and prerelease; GitHub's token for zelium-macos's own release, and for zelium-dev (`release
dev-assets --platform macos`, then `release publish` to zeliumhq/zelium's tag dev with
--prune-prefix zelium-dev-macos-) ZELIUM_REPO_TOKEN, in the environment release and only in
that step, whose `if` is release-to == 'zelium-dev'.
The environments cache-write (the cache's jobs), release (the signing jobs) and, for
notify-builds.yml of zelium, watcher hold the secrets of those jobs, and allow main only.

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
                                   (for B cold: nothing, a reset marker or a revoked file)
    thinlto reset-marker           the slot's reset marker, which the job attests before
    cache reset-file               puts it in the slot: builds link cold
    thinlto gate                   whether a release may ship the link
    artifact verify-set, hash      the files a signing job signs, against the digest of the job
                                   before; the digest of what it signed, for the job after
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

CI = 'python3 "$ZELIUM_CI/zelium_ci"'
# The jobs that publish build reapi-trust-proxy once, and give it to each cache command.
PROXY_BUILD = (f'{CI} proxy build --zelium-root "$ZELIUM_CI_ROOT"\n'
               '          --out "$RUNNER_TEMP/zelium-proxy/reapi-trust-proxy" --output sha256 '
               '--path-output path')
PROXY_ENV = ('          PROXY: ${{ steps.proxy.outputs.path }}\n'
             '          PROXY_SHA256: ${{ steps.proxy.outputs.sha256 }}\n')
PROXY_ARGS = '--proxy "$PROXY" --proxy-sha256 "$PROXY_SHA256"'
DEFAULT_JOBS = {'linux': 4, 'windows': 12, 'macos': 8}
MAX_JOBS = 40
FILES = {'linux': 'build-parts.yml', 'windows': 'build-steps.yml',
         'macos': 'build-parts.yml'}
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
    lines = []
    for name, secret in zip(CACHE_INPUTS, CACHE_SECRETS):
        line = f"          {name}: ${{{{ {condition} && secrets.{secret} || '' }}}}\n"
        if len(line) > WIDTH + 1:
            terms = condition.split(' && ')
            terms = ['${{ ' + terms[0], *terms[1:], f"secrets.{secret} || '' }}}}"]
            line = f'          {name}: >-\n            {folded(terms, "&&", 12)}\n'
        lines.append(line)
    return ''.join(lines)


def cache_env():
    return ''.join(f'          {secret}: ${{{{ secrets.{secret} }}}}\n' for secret in CACHE_SECRETS)


def secret_declarations(names):
    return ''.join(f'      {name}:\n        required: false\n' for name in names)


TRUSTED_CHECKOUT = '''\
      - uses: actions/checkout@PIN
        with:
          persist-credentials: false
'''
LOAD_CI = '''\
      - uses: ./.github/actions/zelium-ci
'''
TRUSTED = TRUSTED_CHECKOUT + LOAD_CI

# Linux's setup job, before anything loads the CI package of the zelium commit the repository
# pins: GitHub serves a fork's commits from zelium's own URL, so the commit must not vouch for
# itself. Its output trusted-zelium gates every job that writes the cache or signs.
TRUST_CHECK = '''\
      # Before any of its code runs: the zelium commit this repository pins, whose CI package the
      # jobs that write the cache or sign load, is on zelium's main (identical to it or behind
      # it). Otherwise the build neither writes nor reads the cache and signs nothing, and a
      # release stops here.
      - name: Check that the pinned zelium is on zelium's main
        id: zelium
        env:
          GH_TOKEN: ${{ github.token }}
        run: |
          set -euo pipefail
          sha="$(git rev-parse --verify --quiet HEAD:zelium || true)"
          if ! [[ "$sha" =~ ^[0-9a-f]{40}$ ]]; then
            echo "::error::HEAD's tree pins no zelium commit"
            exit 1
          fi
          status=''
          for attempt in 1 2 3 4; do
            if status="$(gh api "repos/zeliumhq/zelium/compare/main...${sha}?per_page=1" \\
                --jq .status 2> "$RUNNER_TEMP/zelium-compare.err")"; then
              break
            fi
            status=''
            cat "$RUNNER_TEMP/zelium-compare.err" >&2
            if grep -qE 'HTTP (404|422)' "$RUNNER_TEMP/zelium-compare.err"; then
              status='unknown'
              break
            fi
            if [ "$attempt" -lt 4 ]; then
              echo "::warning::GitHub did not compare zelium ${sha} with main" \\
                "(attempt ${attempt} of 4); trying again in $((attempt * 15)) s"
              sleep $((attempt * 15))
            fi
          done
          case "$status" in
            identical|behind)
              trusted=true
              echo "zelium ${sha} is on zelium's main (${status})" ;;
            *)
              trusted=false
              echo "::warning::zelium ${sha} is not on zelium's main (${status:-no answer}):" \\
                "this build neither uses the cache nor signs" ;;
          esac
          echo "trusted=${trusted}" >> "$GITHUB_OUTPUT"
          if [ "$RELEASE_BUILD" = true ] && [ "$trusted" != true ]; then
            echo "::error::a release needs a zelium on zelium's main: its CI package checks" \\
              "and signs what the release ships"
            exit 1
          fi
'''
TRUST_OUTPUT = '      trusted-zelium: ${{ steps.zelium.outputs.trusted }}\n'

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
%TRUST_OUTPUT%    steps:
      # The CI package that every job which runs no build code uses.
%CHECKOUT%%TRUST_CHECK%%LOAD%      - id: plan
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
    needs: %NEEDS%
    if: >-
      %WHEN%
    runs-on: ubuntu-latest
    timeout-minutes: 30
    environment: cache-write
%ON_ERROR%    permissions: &sign
      contents: read
      id-token: write
      attestations: write
    env:
      %NUMBER%: "%N%"
    steps: &sign-manifest
%TRUSTED%      - uses: actions/setup-go@PIN
        with:
          go-version-file: ${{ env.ZELIUM_CI_ROOT }}/tools/reapi-trust-proxy/go.mod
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
    needs: %NEEDS%
    if: >-
      %WHEN%
    runs-on: ubuntu-latest
    timeout-minutes: 30
    environment: cache-write
%ON_ERROR%    permissions: *sign
    env:
      %NUMBER%: "%N%"
    steps: *sign-manifest
'''

THINLTO = '''\
  # Runs no build code, and signs as this workflow on main, which a later build verifies before it
  # unpacks the archive or links cold for a reset marker. Resets the slot when a check found
  # differences; publishes the archive of a link without a restored cache, or of one with a
  # restored cache this run checked. `thinlto plan` counts the two verdict steps in earlier runs.
  thinlto:
    name: Publish the ThinLTO cache
    needs: %NEEDS%
    if: >-
      !cancelled() && %WRITE% &&
      (%VERDICT% == 'differ' ||
      %ARCHIVE% != '' && !contains(needs.*.result, 'failure'))
    runs-on: ubuntu-latest
    timeout-minutes: 60
    environment: cache-write
%ON_ERROR%    permissions: *sign
    env:
      ARCHIVE_SHA256: ${{ %ARCHIVE% }}
      BASE: ${{ %BASE% }}
      VERDICT: ${{ %VERDICT% }}
    steps:
%TRUSTED%      - name: Decide what to publish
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
          bytes than one without it; resetting $ZELIUM_CACHE_SLOT.thinlto. To turn down the
          archive $BASE everywhere, list it in ci/revoked.txt of zelium or raise
          ZELIUM_CACHE_MIN_EPOCH (README.md, Revoking cache files)"
      - uses: actions/setup-go@PIN
        if: steps.decide.outputs.action != 'none'
        with:
          go-version-file: ${{ env.ZELIUM_CI_ROOT }}/tools/reapi-trust-proxy/go.mod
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
      # A build that finds the marker in the slot links cold only when it verifies the marker as
      # this workflow's, of that slot: anyone else's file there is no reset.
      - name: Write the reset marker
        id: marker
        if: steps.decide.outputs.action == 'reset'
        run: >-
          %CI% thinlto reset-marker --slot "$ZELIUM_CACHE_SLOT.thinlto"
          --out "$RUNNER_TEMP/zelium-thinlto-reset/reset"
      - uses: actions/attest-build-provenance@PIN
        if: steps.decide.outputs.action == 'reset'
        with:
          subject-path: ${{ steps.marker.outputs.path }}
      - name: Reset the ThinLTO cache
        if: steps.decide.outputs.action == 'reset'
        env:
          MODE: %MODE%
          MARKER_SHA256: ${{ steps.marker.outputs.sha256 }}
%PROXY_ENV%%SECRETS%        run: >-
          %CI% cache reset-file --slot "$ZELIUM_CACHE_SLOT.thinlto"
          --expected-sha256 "$MARKER_SHA256" --mode "$MODE"
          %PROXY_ARGS%
      # The archive replaces the slot's only while the slot holds the one this build restored
      # (after a cold link: nothing, a reset marker or a revoked file): a build never puts back
      # what a check reset.
      - name: Publish the ThinLTO cache
        if: steps.decide.outputs.action == 'publish'
        env:
          MODE: %MODE%
%PROXY_ENV%%SECRETS%        run: >-
          %CI% cache publish-file --file thinlto.tar.zst
          --expected-sha256 "$ARCHIVE_SHA256" --slot "$ZELIUM_CACHE_SLOT.thinlto"
          --base "$BASE" --revoked-file "$ZELIUM_CI/revoked.txt" --mode "$MODE"
          %PROXY_ARGS%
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
%TRUSTED%      - id: gate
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
%TRUSTED%      - env:
          GH_TOKEN: ${{ github.token }}
          ARCH: ${{ inputs.arch }}
        run: %CI% artifact delete %ARTIFACTS%
'''

SMOKE = '''\
  # The smoke test of the packages (smoke.yml, which runs the build's code), as soon as they are
  # there: it does not wait for the ThinLTO cache's publishing.
  smoke:
    name: Smoke test
    needs: %NEEDS%
    if: >-
      %WHEN%
    permissions:
      contents: read
      actions: read
    uses: ./.github/workflows/smoke.yml
    with:
      arch: ${{ inputs.arch }}
'''


def comment(text):
    """text as a comment of a job, in lines of at most WIDTH"""
    return textwrap.fill(text, WIDTH, initial_indent='  # ', subsequent_indent='  # ') + '\n'


def on_error(continue_on_error):
    return '    continue-on-error: true\n' if continue_on_error else ''


def setup(release, eligible, why, legacy_job=None, trust=False):
    """The setup job; trust: check the pinned zelium first (output trusted-zelium)"""
    legacy = f"\n          --legacy-job '{legacy_job}'" if legacy_job else ''
    return fill(SETUP, checkout=TRUSTED_CHECKOUT, load=LOAD_CI,
                trust_check=TRUST_CHECK if trust else '',
                trust_output=TRUST_OUTPUT if trust else '', release=release, eligible=eligible,
                why=why, legacy=legacy, ci=CI)


def publishing(template, mode, continue_on_error, **values):
    """The template of a job that publishes to the cache, filled; mode: the cache's mode"""
    return fill(template, trusted=TRUSTED, mode=mode, proxy_build=PROXY_BUILD,
                proxy_env=PROXY_ENV, proxy_args=PROXY_ARGS, ci=CI, secrets=cache_env(),
                on_error=on_error(continue_on_error), **values)


def sign_jobs(prefix, number, builds, name, when, who, mode, continue_on_error,
              needs=lambda build: [build]):
    """The jobs that sign the manifests of builds, one each: prefix + N"""
    text = []
    for n, build in enumerate(builds, 1):
        job_needs = needs(build)
        text.append('\n' + publishing(SIGN_FIRST if n == 1 else SIGN_NEXT, mode,
                                      continue_on_error, id=f'{prefix}{n}', n=n,
                                      name=name.format(n=n),
                                      needs=job_needs[0] if len(job_needs) == 1
                                      else flow(job_needs),
                                      when=when(n, build), number=number, who=comment(who)))
    return text


def thinlto(needs, write, platform, mode, continue_on_error):
    return publishing(THINLTO, mode, continue_on_error, needs=flow(needs), write=write,
                      platform=platform, verdict=joined('thinlto-verdict'),
                      archive=joined('thinlto-sha256'), base=joined('thinlto-base'))


def gate(needs, when, release):
    return fill(GATE, trusted=TRUSTED, needs=flow(needs), when=when, release=release, ci=CI,
                base=joined('thinlto-base'), verdict=joined('thinlto-verdict'))


def delete_tree(job_id, needs, when, artifacts):
    return fill(DELETE_TREE, trusted=TRUSTED, id=job_id, needs=flow(needs), when=when, ci=CI,
                artifacts=artifacts)


def smoke(needs, when):
    return fill(SMOKE, needs=needs[0] if len(needs) == 1 else flow(needs), when=when)


# The cache's epoch (ZELIUM_CACHE_MIN_EPOCH: empty or 0 for none), and the suffix it gives every
# slot's name, in the workflow's env; slots.py reads the suffix back.
MIN_EPOCH = "${{ vars.ZELIUM_CACHE_MIN_EPOCH || '0' }}"
EPOCH_SUFFIX = ("(vars.ZELIUM_CACHE_MIN_EPOCH != '' && vars.ZELIUM_CACHE_MIN_EPOCH != '0') &&\n"
                "    format('_e{0}', vars.ZELIUM_CACHE_MIN_EPOCH) || ''")


# --- Linux: build-parts.yml. ---

LINUX_HEADER = '''\
# Generated by `python3 ci/zelium_ci chain --platform linux` of zeliumhq/zelium; change
# ci/zelium_ci/chain.py there and write this again, not this file.
name: Build (chained jobs)

# The build in %JOBS% parts of up to 6 hours that hand the tree on as an artifact; chain.py says
# who may do what. build_part_N, thinlto_check, package and smoke run the build's code; setup,
# cache_part_N, thinlto, gate, gpg_sign and attest run zelium's CI package, of the pinned
# submodule, which setup checks is on zelium's main. Every job runs on a GitHub-hosted runner:
# runs-on is one of GitHub's standard labels, which build_part_1 checks before anything is built.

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
      smoke:
        description: >-
          Run smoke.yml on the packages as soon as they are there; its failure fails the build
        required: false
        type: boolean
        default: false
    secrets:
%SECRETS%    outputs:
      packages-sha256:
        description: The package job's sha256sum lines of the packages
        value: ${{ jobs.package.outputs.packages-sha256 }}
      signatures-sha256:
        description: >-
          The digest of the set of the artifact zelium-signatures-<arch> (the tarball's .asc),
          for a signed release
        value: ${{ jobs.gpg_sign.outputs.signatures-sha256 }}

# The build jobs'; the jobs that need more ask for it.
permissions:
  contents: read
  attestations: read

env:
  ARCH: ${{ inputs.arch }}
  THINLTO_CHECK: ${{ inputs.thinlto-check }}
  RELEASE_BUILD: ${{ (inputs.release-build || inputs.release-check) && !inputs.repro && inputs.zelium-ref == '' && 'true' || 'false' }}
  COLD_LINK: ${{ (inputs.cold-link || inputs.repro) && 'true' || 'false' }}
  # Only a build of main and of the pinned zelium, on zelium's main, writes the cache; one of a
  # zelium-ref (anyone's code) or without use-cache gets none of its credentials.
  ZELIUM_CACHE: >-
    ${{ (!inputs.use-cache || inputs.zelium-ref != '') && 'off'
    || (github.ref == 'refs/heads/main' && !inputs.repro) && 'write' || 'read' }}
  ZELIUM_CACHE_MIN_EPOCH: %MIN_EPOCH%
  ZELIUM_CACHE_SLOT: >-
    ${{ format('linux-{0}-official{1}{2}{3}', inputs.arch, !inputs.pgo && '-nopgo' || '',
    inputs.repro && '-repro' || '',
    %EPOCH_SUFFIX%) }}

jobs:
'''

LINUX_CHECKOUT = '''\
      - uses: actions/checkout@PIN
        with:
          persist-credentials: false
'''

# What setup found of the pinned zelium.
LINUX_TRUSTED = "needs.setup.outputs.trusted-zelium == 'true'"
LINUX_WRITE = ("inputs.use-cache && inputs.zelium-ref == '' && !inputs.repro &&\n"
               f"      github.ref == 'refs/heads/main' && {LINUX_TRUSTED}")
# The cache's mode, which the publish commands require to be write.
LINUX_MODE = '${{ env.ZELIUM_CACHE }}'

# Part 1 prepares the tree where it builds, as Windows' first stage does: no tree or builder image
# goes through an artifact before the compile starts. It runs only on one of GitHub's standard
# labels, which it checks before anything is built.
LINUX_FIRST_PART = '''\
  build_part_1:
    name: Build, part 1
    needs: [setup]
    if: >-
      !cancelled() && needs.setup.result == 'success' &&
      contains(fromJSON('["ubuntu-latest","ubuntu-24.04","ubuntu-22.04"]'), inputs.runs-on)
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
      thinlto-base-out: ${{ steps.build.outputs.thinlto-base-out }}
      thinlto-verdict: ${{ steps.build.outputs.thinlto-verdict }}
    # The tree (and what the link starts from) of the part before: the only job of needs with
    # that output, so '' for part 1, which prepares the tree. The part that completes the build
    # compares its link itself when it has the time (in-part-check); thinlto_check does it
    # otherwise.
    steps: &part-steps
%CHECKOUT%      # Part 1 only: the sources, and the builder image loaded into Docker, which
      # the build action prepares the tree in. A release builds its image from scratch and
      # leaves the Actions cache alone.
      - uses: ./.github/actions/sources
        if: env.ZELIUM_PART == '1'
        with:
          zelium-ref: ${{ inputs.zelium-ref }}
      - uses: ./.github/actions/builder-image
        if: env.ZELIUM_PART == '1'
        with:
          outputs: type=docker
          no-cache: ${{ env.RELEASE_BUILD == 'true' }}
      - uses: ./.github/actions/build
        id: build
        with:
          part: ${{ env.ZELIUM_PART }}
          final: ${{ env.ZELIUM_PART == '%LAST%' }}
          pgo: ${{ inputs.pgo }}
          tree-sha256: ${{ join(needs.*.outputs.tree-sha256, '') }}
          thinlto-check: ${{ needs.setup.outputs.check }}
          in-part-check: true
          manifest-artifact: zelium-cache-manifest-${{ inputs.arch }}-${{ env.ZELIUM_PART }}
          cache: ${{ %TRUSTED_ZELIUM% && env.ZELIUM_CACHE || 'off' }}
          cache-slot: ${{ env.ZELIUM_CACHE_SLOT }}
          cache-min-epoch: ${{ env.ZELIUM_CACHE_MIN_EPOCH }}
          cache-warm-key: ${{ !inputs.repro && 'auto' || '' }}
          thinlto-base-in: ${{ join(needs.*.outputs.thinlto-base-out, '') }}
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
  # Only when the part that linked had no time to compare: a fresh runner links the browser again
  # without the ThinLTO cache, when the build linked with a restored one and the plan wants it
  # checked.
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

  # The part that completed the build succeeded, and none failed. It signs nothing: gpg_sign
  # signs the tarball, from the artifact this uploads.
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

%SMOKE%
%GATE%
  # The tarball's detached signature, in the environment release (which holds the GPG key):
  # no build code, and only the tarball, checked against its line of the package job's
  # checksums. Only for a release of main, of a zelium on zelium's main, whose link passed the
  # gate.
  gpg_sign:
    name: Sign the tarball
    needs: [setup, package, gate]
    if: >-
      !cancelled() && needs.package.result == 'success' && needs.gate.outputs.ok == 'true' &&
      %TRUSTED_ZELIUM% &&
      %SIGN%
    runs-on: ubuntu-latest
    timeout-minutes: 30
    environment: release
    permissions:
      contents: read
    outputs:
      signatures-sha256: ${{ steps.hash.outputs.signatures-sha256 }}
    steps:
%TRUSTED%      - uses: actions/download-artifact@PIN
        with:
          name: zelium-${{ needs.package.outputs.version }}-${{ inputs.arch }}-linux
          path: tarball
      - name: Check the tarball
        env:
          CHECKSUMS: ${{ needs.package.outputs.packages-sha256 }}
        run: |
          printf '%s\\n' "$CHECKSUMS" \\
            | grep -E '^[0-9a-f]{64}  zelium-[A-Za-z0-9._+-]+_linux\\.tar\\.xz$' \\
            > "$RUNNER_TEMP/tarball.sha256" || true
          if [ "$(wc -l < "$RUNNER_TEMP/tarball.sha256")" -ne 1 ]; then
            echo "::error::the package job's checksums name no single tarball"
            exit 1
          fi
          %CI% artifact verify-set --dir tarball \\
            --manifest "$RUNNER_TEMP/tarball.sha256"
      - name: Sign the tarball
        env:
          GPG_PRIVATE_KEY: ${{ secrets.GPG_PRIVATE_KEY }}
          GPG_PASSPHRASE: ${{ secrets.GPG_PASSPHRASE }}
        run: |
          set -euo pipefail
          tarball="$(cut -d ' ' -f 3- "$RUNNER_TEMP/tarball.sha256")"
          export GNUPGHOME="$RUNNER_TEMP/zelium-gnupg"
          rm -rf "$GNUPGHOME"
          install -d -m 700 "$GNUPGHOME"
          trap 'rm -rf "$GNUPGHOME"' EXIT
          printf '%s\\n' "$GPG_PRIVATE_KEY" | gpg --batch --quiet --import
          mkdir -p signatures
          printf '%s' "$GPG_PASSPHRASE" | gpg --batch --yes --pinentry-mode loopback \\
            --passphrase-fd 0 --armor --detach-sign \\
            --output "signatures/${tarball}.asc" "tarball/${tarball}"
          gpg --batch --verify "signatures/${tarball}.asc" "tarball/${tarball}"
      - name: Hash the signatures
        id: hash
        run: %CI% artifact hash signatures --output signatures-sha256
      - uses: actions/upload-artifact@PIN
        with:
          name: zelium-signatures-${{ inputs.arch }}
          path: signatures/
          if-no-files-found: error
          overwrite: true

  # SLSA build provenance of the packages, signed with this job's identity (build-parts.yml on
  # its ref, GitHub-hosted), of the digests the package job reported: it never sees the tree or
  # the packages. Only for a build of the pinned zelium, on zelium's main, whose link passed the
  # gate.
  attest:
    name: Attest the packages
    needs: [setup, package, gate]
    if: >-
      !cancelled() && needs.package.result == 'success' && inputs.zelium-ref == '' &&
      needs.gate.outputs.ok == 'true' && %TRUSTED_ZELIUM%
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
              "      github.ref == 'refs/heads/main' && inputs.zelium-ref == '')")


def linux(parts):
    ids = [f'build_part_{n}' for n in range(1, parts + 1)]
    text = [fill(LINUX_HEADER, jobs=parts, min_epoch=MIN_EPOCH, epoch_suffix=EPOCH_SUFFIX,
                 secrets=secret_declarations(('GPG_PRIVATE_KEY', 'GPG_PASSPHRASE',
                                              *CACHE_SECRETS)))]
    text.append(setup(
        '${{ env.RELEASE_BUILD }}',
        "inputs.use-cache && inputs.zelium-ref == '' && inputs.arch == 'x86_64' &&\n"
        "            !inputs.repro && !inputs.cold-link && github.ref == 'refs/heads/main' &&\n"
        "            steps.zelium.outputs.trusted == 'true'",
        'only x86_64 builds of main that write the cache publish a ThinLTO cache',
        legacy_job='Check the ThinLTO cache', trust=True))
    parts_text = [fill(LINUX_FIRST_PART, checkout=LINUX_CHECKOUT, last=parts,
                       trusted_zelium=LINUX_TRUSTED,
                       cache=cache_inputs(f"{LINUX_TRUSTED} && env.ZELIUM_CACHE != 'off'"))]
    for n in range(2, parts + 1):
        comment = ('  # After the part before and its cache job, so that this part starts from '
                   'the manifest\n  # it published; that job failing (or skipped) does not stop '
                   'the chain.\n') if n == 2 else ''
        parts_text.append(fill(LINUX_NEXT_PART, n=n, p=n - 1, comment=comment))
    signs = sign_jobs('cache_part_', 'ZELIUM_PART', ids, 'Publish the cache manifest, part {n}',
                      lambda n, build: f"!cancelled() && needs.{build}.outputs.manifest-sha256 "
                                       f"!= '' &&\n      {LINUX_WRITE}",
                      "The only jobs that sign the cache's manifests, of a write build (main and "
                      "the pinned zelium, on zelium's main). The build goes on when one fails.",
                      LINUX_MODE, continue_on_error=True, needs=lambda build: ['setup', build])
    for part, sign in zip(parts_text, signs):
        text += ['\n' + part, sign]
    after = [*ids, 'thinlto_check', 'package']
    text.append('\n' + fill(
        LINUX_TAIL, setup_parts=flow(['setup', *ids]), parts=flow(ids), checkout=LINUX_CHECKOUT,
        verdict=joined('thinlto-verdict'), base=joined('thinlto-base'),
        tree=folded(last_set(ids, 'tree-sha256'), '||', 12), sign=LINUX_SIGN,
        trusted=TRUSTED, trusted_zelium=LINUX_TRUSTED, ci=CI,
        smoke=smoke(['package'], "!cancelled() && inputs.smoke && needs.package.result == "
                                 "'success'"),
        gate=gate(after, "!cancelled() && needs.package.result == 'success'",
                  '${{ env.RELEASE_BUILD }}'),
        # Not after the package job: the archive is published while the packages are made.
        thinlto=thinlto(['setup', *ids, 'thinlto_check'], LINUX_WRITE, 'linux', LINUX_MODE,
                        continue_on_error=True),
        # docker-image-<arch> is there only when part 1 handed the image on; `artifact delete`
        # passes over a name the run has no artifact of.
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
# chain.py says who may do what. stage-N, package, repack and smoke run the build's code; setup,
# cache-N, thinlto, gate, sign, sign-installers and delete-tree run zelium's CI package, of the
# commit the repository's submodule pins.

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
          cache warm-up of this Helium (warm-helium-cache.yml), verified as signed by
          warm-helium-shard.yml on main; a release uses them too, a repro-slot build none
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
      smoke:
        description: >-
          Run smoke.yml on the packages as soon as they are there; its failure fails the build
        required: false
        type: boolean
        default: false
    # main.yml passes the cache's only to a build that uses it, and the signing ones only to a
    # release from main.
    secrets:
%SECRETS%    outputs:
      packages-sha256:
        description: >-
          The sha256sum lines of the packages, from the job that made them (sign-installers for
          a signed release)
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
  ZELIUM_CACHE_MIN_EPOCH: %MIN_EPOCH%
  ZELIUM_CACHE_SLOT: >-
    ${{ format('win-{0}-{1}{2}', inputs.arch, inputs.profile,
    %EPOCH_SUFFIX%) }}
  # A release of main is signed: the package job sets the binaries aside for sign, repack makes
  # the packages of the signed ones, and sign-installers signs those. No stage packages it, and
  # no job that runs the build's code gets a signing credential.
  SIGNING: ${{ %SIGNING% }}

jobs:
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

# The jobs on Windows that run no build code: the repository at the workflow's commit, and zelium's
# CI package of the commit its submodule pins.
WINDOWS_TRUSTED = '''\
      - name: Keep line endings
        run: git config --global core.autocrlf false
''' + TRUSTED

WINDOWS_WRITE = "inputs.cache == 'write' && github.ref == 'refs/heads/main'"
# The cache's mode, which the publish commands require to be write.
WINDOWS_MODE = '${{ inputs.cache }}'
# Whether a build is signed: SIGNING in the workflow's env, and in full where env is not there.
WINDOWS_SIGN = ("inputs.release-build && !inputs.release-check && inputs.repro-slot == '' && "
                "github.ref == 'refs/heads/main'")
# The CI package in a bash step on Windows.
CI_WINDOWS = 'python "$ZELIUM_CI/zelium_ci"'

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
      thinlto-base-out: ${{ steps.stage.outputs.thinlto-base-out }}
      thinlto-verdict: ${{ steps.stage.outputs.thinlto-verdict }}
      packages-sha256: ${{ steps.package.outputs.packages-sha256 }}
    # The tree (and what the link starts from) of the stage before: the only job of needs with
    # that output.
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
          cache-slot: ${{ env.ZELIUM_CACHE_SLOT }}
          cache-min-epoch: ${{ env.ZELIUM_CACHE_MIN_EPOCH }}
%CACHE%          cache-warm-key: %WARM_KEY%
          thinlto-check: ${{ needs.setup.outputs.check }}
          thinlto-base-in: ${{ join(needs.*.outputs.thinlto-base-out, '') }}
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
  # or it is a release, which no stage packages: a fresh runner does both from the tree that
  # stage handed on. For a signed release it packages nothing yet: it sets the binaries to sign
  # aside (unsigned-pe-sha256).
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
      unsigned-pe-sha256: ${{ steps.package.outputs.unsigned-pe-sha256 }}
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
          cache-slot: ${{ env.ZELIUM_CACHE_SLOT }}
          cache-min-epoch: ${{ env.ZELIUM_CACHE_MIN_EPOCH }}
%CACHE%          cache-warm-key: %WARM_KEY%
          thinlto-check: ${{ needs.setup.outputs.check }}
          thinlto-base-in: >-
            ${{ %BASE_IN% }}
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
          prepare-signing: ${{ env.SIGNING }}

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
  # The binaries' signatures, in the environment release (which holds the signing credentials):
  # no build code and no tree, only the binaries the package job set aside, checked against the
  # digest it reported. Only for a release of main whose link passed the gate.
  sign:
    name: Sign the binaries
    needs: [package, gate]
    if: >-
      !cancelled() && needs.package.result == 'success' && needs.gate.outputs.ok == 'true' &&
      needs.package.outputs.unsigned-pe-sha256 != '' &&
      %SIGN%
    runs-on: windows-2025
    timeout-minutes: 60
    environment: release
    permissions:
      contents: read
    outputs:
      signed-pe-sha256: ${{ steps.hash.outputs.signed-pe-sha256 }}
    steps:
%WINDOWS_TRUSTED%      - uses: actions/download-artifact@PIN
        with:
          name: zelium-unsigned-pe-${{ inputs.arch }}
          path: unsigned
      - name: Check the binaries
        shell: bash
        env:
          SHA256: ${{ needs.package.outputs.unsigned-pe-sha256 }}
        run: >-
          %CI_WINDOWS% artifact verify-set --dir unsigned
          --expected-sha256 "$SHA256"
      - uses: ./.github/actions/sign
        with:
          what: binaries
          input: unsigned
          output: signed
%SIGNING_BINARIES%      - name: Hash the signed binaries
        id: hash
        shell: bash
        run: %CI_WINDOWS% artifact hash signed --output signed-pe-sha256
      - uses: actions/upload-artifact@PIN
        with:
          name: zelium-signed-pe-${{ inputs.arch }}
          path: signed/
          if-no-files-found: error
          overwrite: true

  # The packages of the signed binaries and the tree, on a build runner: it runs the build's code
  # and gets no signing credential. sign-installers signs the installers it assembled.
  repack:
    name: Package the signed binaries
    needs: %STAGES_SIGN%
    if: >-
      !cancelled() && needs.sign.result == 'success' &&
      needs.sign.outputs.signed-pe-sha256 != ''
    runs-on: ${{ inputs.runs-on }}
    timeout-minutes: 120
    outputs:
      repacked-sha256: ${{ steps.repack.outputs.repacked-sha256 }}
    steps:
%CHECKOUT%      - uses: actions/download-artifact@PIN
        with:
          name: zelium-signed-pe-${{ inputs.arch }}
          path: signed-pe
      - name: Check the signed binaries
        shell: bash
        env:
          SHA256: ${{ needs.sign.outputs.signed-pe-sha256 }}
        run: >-
          %CI_WINDOWS% artifact verify-set --dir signed-pe
          --expected-sha256 "$SHA256"
      - uses: ./.github/actions/repack
        id: repack
        with:
          arch: ${{ inputs.arch }}
          signed-pe: signed-pe
          tree-sha256: >-
            ${{ %TREE% }}

  # The installers' signatures, in the environment release, of the packages repack reported;
  # their sha256sum lines are the build's packages-sha256.
  sign-installers:
    name: Sign the installers
    needs: [repack, gate]
    if: >-
      !cancelled() && needs.repack.result == 'success' &&
      needs.repack.outputs.repacked-sha256 != '' && needs.gate.outputs.ok == 'true' &&
      %SIGN%
    runs-on: windows-2025
    timeout-minutes: 60
    environment: release
    permissions:
      contents: read
    outputs:
      packages-sha256: ${{ steps.packages.outputs.packages-sha256 }}
    steps:
%WINDOWS_TRUSTED%      - uses: actions/download-artifact@PIN
        with:
          name: zelium-repacked-${{ inputs.arch }}
          path: repacked
      - name: Check the packages
        shell: bash
        env:
          SHA256: ${{ needs.repack.outputs.repacked-sha256 }}
        run: >-
          %CI_WINDOWS% artifact verify-set --dir repacked
          --expected-sha256 "$SHA256"
      - uses: ./.github/actions/sign
        with:
          what: installers
          input: repacked
          output: signed
%SIGNING_INSTALLERS%      - name: Hash the packages
        shell: bash
        run: %CI_WINDOWS% artifact hash signed --manifest-file packages.sha256
      - name: Report the packages
        id: packages
        shell: bash
        run: |
          {
            echo 'packages-sha256<<ZELIUM_PACKAGES_EOF'
            cat packages.sha256
            echo 'ZELIUM_PACKAGES_EOF'
          } >> "$GITHUB_OUTPUT"
      - uses: actions/upload-artifact@PIN
        with:
          name: zelium-windows-${{ inputs.arch }}
          path: signed/
          if-no-files-found: error
          overwrite: true

%SMOKE%
%THINLTO%
%DELETE%'''


def windows(stages):
    ids = [f'stage-{n}' for n in range(1, stages + 1)]
    packagers = [*ids, 'package', 'sign-installers']
    text = [fill(WINDOWS_HEADER, jobs=stages, min_epoch=MIN_EPOCH,
                 epoch_suffix=EPOCH_SUFFIX, signing=WINDOWS_SIGN,
                 packages=folded(last_set(packagers, 'packages-sha256', 'jobs'), '||', 10),
                 secrets=secret_declarations((*CACHE_SECRETS, *SIGNING_SECRETS)))]
    text.append(setup(
        '${{ inputs.release-build }}',
        "inputs.cache == 'write' && inputs.profile == 'official' && inputs.arch == 'x64' &&\n"
        "            inputs.repro-slot == '' && !inputs.cold-link",
        'only official x64 builds that write the cache publish a ThinLTO cache'))
    cache = cache_inputs("inputs.cache != 'off'")
    # Every build but a reproducibility one, a release included, loads the warm-up's manifests
    # that `cache run` verified as warm-helium-shard.yml's on main, of this exact Helium.
    warm_key = "${{ inputs.repro-slot == '' && inputs.warm-key || '' }}"
    stage_text = [fill(WINDOWS_FIRST_STAGE, checkout=WINDOWS_CHECKOUT, cache=cache,
                       warm_key=warm_key)]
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

    def signing(names):
        return ''.join(f'          {name}: ${{{{ {value} }}}}\n' for name, value in SIGNING_INPUTS
                       if name in names)

    every = {name for name, _ in SIGNING_INPUTS}
    after = [*ids, 'package']
    packaged = f"{joined('packages-sha256')} != ''"
    text.append('\n' + fill(
        WINDOWS_TAIL, setup_stages=flow(['setup', *ids]), packages=joined('packages-sha256'),
        checkout=WINDOWS_CHECKOUT, cache=cache, warm_key=warm_key, last=stages,
        tree=folded(last_set(ids, 'tree-sha256'), '||', 12),
        base_in=folded(last_set(ids, 'thinlto-base-out'), '||', 12),
        stages_sign=flow([*ids, 'sign']), ci_windows=CI_WINDOWS,
        sign=WINDOWS_SIGN.replace(' && github.ref', ' &&\n      github.ref'),
        windows_trusted=WINDOWS_TRUSTED,
        signing_binaries=signing(every),
        signing_installers=signing(every - {'evs-account-name', 'evs-passwd'}),
        gate=gate(after, f"!cancelled() && ({packaged} ||\n"
                         "      needs.package.outputs.unsigned-pe-sha256 != '')",
                  '${{ inputs.release-build }}'),
        smoke=smoke(packagers, f'!cancelled() && inputs.smoke && {packaged}'),
        thinlto=thinlto(after, WINDOWS_WRITE, 'windows', WINDOWS_MODE,
                        continue_on_error=False),
        delete=delete_tree('delete-tree', [*ids, 'package', 'repack', 'sign-installers'],
                           f'!cancelled() && !failure() && {packaged}',
                           '"zelium-tree-$ARCH"')))
    return ''.join(text)


# --- macOS: build-parts.yml. ---

MACOS_HEADER = '''\
# Generated by `python3 ci/zelium_ci chain --platform macos` of zeliumhq/zelium; change
# ci/zelium_ci/chain.py there and write this again, not this file.
name: Build (chained jobs)

# The build in %JOBS% parts of up to 6 hours that hand the tree on as an artifact; chain.py says
# who may do what. build_part_N, thinlto_check, package and smoke run the build's code; setup,
# cache_part_N, thinlto, gate, gpg_sign and attest run zelium's CI package, of the pinned
# submodule, which setup checks is on zelium's main. Every job runs on a GitHub-hosted runner:
# the build jobs' runs-on is one of GitHub's macOS labels, which build_part_1 checks before
# anything is built, and the jobs that run no build code run on ubuntu-latest.

defaults:
  run:
    shell: bash

on:
  workflow_call:
    inputs:
      arch:
        description: arm64 or x64 (GN's target_cpu)
        required: true
        type: string
      runs-on:
        description: >-
          The build jobs' runner: macos-26-intel (4 cores, 14 GiB) or macos-26. The smoke test
          runs on the image's own architecture: macos-26 for arm64, macos-26-intel for x64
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
      smoke:
        description: >-
          Run the smoke test on the disk image as soon as it is there; its failure fails the build
        required: false
        type: boolean
        default: false
    secrets:
%SECRETS%    outputs:
      packages-sha256:
        description: The package job's sha256sum line of the disk image
        value: ${{ jobs.package.outputs.packages-sha256 }}
      signatures-sha256:
        description: >-
          The digest of the set of the artifact zelium-signatures-<arch> (the disk image's .asc),
          for a signed release
        value: ${{ jobs.gpg_sign.outputs.signatures-sha256 }}

# The build jobs'; the jobs that need more ask for it.
permissions:
  contents: read
  attestations: read

env:
  ARCH: ${{ inputs.arch }}
  THINLTO_CHECK: ${{ inputs.thinlto-check }}
  RELEASE_BUILD: >-
    ${{ (inputs.release-build || inputs.release-check) && !inputs.repro && inputs.zelium-ref == ''
    && 'true' || 'false' }}
  COLD_LINK: ${{ (inputs.cold-link || inputs.repro) && 'true' || 'false' }}
  # Only a build of main and of the pinned zelium, on zelium's main, writes the cache; one of a
  # zelium-ref (anyone's code) or without use-cache gets none of its credentials.
  ZELIUM_CACHE: >-
    ${{ (!inputs.use-cache || inputs.zelium-ref != '') && 'off'
    || (github.ref == 'refs/heads/main' && !inputs.repro) && 'write' || 'read' }}
  ZELIUM_CACHE_MIN_EPOCH: %MIN_EPOCH%
  ZELIUM_CACHE_SLOT: >-
    ${{ format('mac-{0}-official{1}{2}{3}', inputs.arch, !inputs.pgo && '-nopgo' || '',
    inputs.repro && '-repro' || '',
    %EPOCH_SUFFIX%) }}

jobs:
'''

# The macOS runners that build: GitHub's standard labels, which part 1 checks.
MACOS_RUNNERS = ('macos-26-intel', 'macos-26')

# Part 1 prepares the tree where it builds, as Linux's does, on the runner itself: no container,
# and no builder image. It runs only on one of GitHub's macOS labels, which it checks before
# anything is built.
MACOS_FIRST_PART = '''\
  build_part_1:
    name: Build, part 1
    needs: [setup]
    if: >-
      !cancelled() && needs.setup.result == 'success' &&
      contains(fromJSON('%RUNNERS%'), inputs.runs-on)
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
      thinlto-base-out: ${{ steps.build.outputs.thinlto-base-out }}
      thinlto-verdict: ${{ steps.build.outputs.thinlto-verdict }}
    # The tree (and what the link starts from) of the part before: the only job of needs with
    # that output, so '' for part 1, which prepares the tree (of zelium-ref, when given). The part
    # that completes the build compares its link itself when it has the time (in-part-check);
    # thinlto_check does it otherwise.
    steps: &part-steps
%CHECKOUT%      - uses: ./.github/actions/build
        id: build
        with:
          part: ${{ env.ZELIUM_PART }}
          final: ${{ env.ZELIUM_PART == '%LAST%' }}
          zelium-ref: ${{ inputs.zelium-ref }}
          pgo: ${{ inputs.pgo }}
          tree-sha256: ${{ join(needs.*.outputs.tree-sha256, '') }}
          thinlto-check: ${{ needs.setup.outputs.check }}
          in-part-check: true
          manifest-artifact: zelium-cache-manifest-${{ inputs.arch }}-${{ env.ZELIUM_PART }}
          cache: ${{ %TRUSTED_ZELIUM% && env.ZELIUM_CACHE || 'off' }}
          cache-slot: ${{ env.ZELIUM_CACHE_SLOT }}
          cache-min-epoch: ${{ env.ZELIUM_CACHE_MIN_EPOCH }}
          cache-warm-key: ${{ !inputs.repro && 'auto' || '' }}
          thinlto-base-in: ${{ join(needs.*.outputs.thinlto-base-out, '') }}
%CACHE%'''

MACOS_TAIL = '''\
  # Only when the part that linked had no time to compare: a fresh runner links the app's
  # binaries again without the ThinLTO cache, when the build linked with a restored one and the
  # plan wants it checked.
  thinlto_check:
    name: Link without the ThinLTO cache
    needs: %SETUP_PARTS%
    if: >-
      !cancelled() && !contains(needs.*.result, 'failure') &&
      contains(needs.*.outputs.status, 'completed') && needs.setup.outputs.check == 'true' &&
      %VERDICT% == '' && %BASE% != 'cold' && %BASE% != ''
    runs-on: ${{ inputs.runs-on }}
    timeout-minutes: 240
    outputs:
      thinlto-verdict: ${{ steps.check.outputs.verdict }}
    steps:
%CHECKOUT%      - uses: ./.github/actions/thinlto-check
        id: check
        with:
          tree-sha256: >-
            ${{ %TREE% }}

  # The part that completed the build succeeded, and none failed. It signs the app ad hoc (no
  # identity, no key) and nothing else: gpg_sign signs the disk image, from the artifact this
  # uploads.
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

  # The smoke test of the disk image (it runs the build's code), as soon as it is there, on a
  # runner of the image's architecture: it does not wait for the ThinLTO cache's publishing nor
  # for the image's signature. Its failure fails the chain.
  smoke:
    name: Smoke test
    needs: [package]
    if: >-
      !cancelled() && inputs.smoke && needs.package.result == 'success'
    runs-on: ${{ inputs.arch == 'arm64' && 'macos-26' || 'macos-26-intel' }}
    timeout-minutes: 30
    steps:
%TRUSTED%      - uses: actions/download-artifact@PIN
        with:
          name: zelium-macos-${{ inputs.arch }}
          path: dmg
      - name: Check the disk image
        env:
          CHECKSUMS: ${{ needs.package.outputs.packages-sha256 }}
        run: |
          printf '%s\\n' "$CHECKSUMS" | sed '/^$/d' > "$RUNNER_TEMP/dmg.sha256"
          %CI% artifact verify-set --dir dmg \\
            --manifest "$RUNNER_TEMP/dmg.sha256"
      - uses: ./.github/actions/smoke
        with:
          arch: ${{ inputs.arch }}
          dir: dmg

%GATE%
  # The disk image's detached signature, in the environment release (which holds the GPG key):
  # no build code, and only the image, checked against the package job's checksums. Only for a
  # release of main, of a zelium on zelium's main, whose link passed the gate.
  gpg_sign:
    name: Sign the disk image
    needs: [setup, package, gate]
    if: >-
      !cancelled() && needs.package.result == 'success' && needs.gate.outputs.ok == 'true' &&
      %TRUSTED_ZELIUM% &&
      %SIGN%
    runs-on: ubuntu-latest
    timeout-minutes: 30
    environment: release
    permissions:
      contents: read
    outputs:
      signatures-sha256: ${{ steps.hash.outputs.signatures-sha256 }}
    steps:
%TRUSTED%      - uses: actions/download-artifact@PIN
        with:
          name: zelium-macos-${{ inputs.arch }}
          path: dmg
      - name: Check the disk image
        env:
          CHECKSUMS: ${{ needs.package.outputs.packages-sha256 }}
        run: |
          printf '%s\\n' "$CHECKSUMS" \\
            | grep -E '^[0-9a-f]{64}  %DMG%$' \\
            > "$RUNNER_TEMP/dmg.sha256" || true
          if [ "$(wc -l < "$RUNNER_TEMP/dmg.sha256")" -ne 1 ]; then
            echo "::error::the package job's checksums name no single disk image"
            exit 1
          fi
          %CI% artifact verify-set --dir dmg \\
            --manifest "$RUNNER_TEMP/dmg.sha256"
      - name: Sign the disk image
        env:
          GPG_PRIVATE_KEY: ${{ secrets.GPG_PRIVATE_KEY }}
          GPG_PASSPHRASE: ${{ secrets.GPG_PASSPHRASE }}
        run: |
          set -euo pipefail
          dmg="$(cut -d ' ' -f 3- "$RUNNER_TEMP/dmg.sha256")"
          export GNUPGHOME="$RUNNER_TEMP/zelium-gnupg"
          rm -rf "$GNUPGHOME"
          install -d -m 700 "$GNUPGHOME"
          trap 'rm -rf "$GNUPGHOME"' EXIT
          printf '%s\\n' "$GPG_PRIVATE_KEY" | gpg --batch --quiet --import
          mkdir -p signatures
          printf '%s' "$GPG_PASSPHRASE" | gpg --batch --yes --pinentry-mode loopback \\
            --passphrase-fd 0 --armor --detach-sign \\
            --output "signatures/${dmg}.asc" "dmg/${dmg}"
          gpg --batch --verify "signatures/${dmg}.asc" "dmg/${dmg}"
      - name: Hash the signatures
        id: hash
        run: %CI% artifact hash signatures --output signatures-sha256
      - uses: actions/upload-artifact@PIN
        with:
          name: zelium-signatures-${{ inputs.arch }}
          path: signatures/
          if-no-files-found: error
          overwrite: true

  # SLSA build provenance of the disk image, signed with this job's identity (build-parts.yml on
  # its ref, GitHub-hosted), of the digest the package job reported: it never sees the tree or
  # the image. Only for a build of the pinned zelium, on zelium's main, whose link passed the
  # gate.
  attest:
    name: Attest the disk image
    needs: [setup, package, gate]
    if: >-
      !cancelled() && needs.package.result == 'success' && inputs.zelium-ref == '' &&
      needs.gate.outputs.ok == 'true' && %TRUSTED_ZELIUM%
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
          if grep -qvE '^[0-9a-f]{64}  %DMG%$' \\
                "$RUNNER_TEMP/checksums.txt" \\
              || [ "$(wc -l < "$RUNNER_TEMP/checksums.txt")" -ne 1 ]; then
            echo "::error::the package job's checksums are not those of its one disk image"
            exit 1
          fi
      - uses: actions/attest-build-provenance@PIN
        with:
          subject-checksums: ${{ runner.temp }}/checksums.txt

%THINLTO%
%DELETE%'''

# The disk image's name, as release.py expects it: zelium_<tag>_<arch>-macos.dmg.
MACOS_DMG = r'zelium_[A-Za-z0-9._+-]+-macos\.dmg'


def macos(parts):
    ids = [f'build_part_{n}' for n in range(1, parts + 1)]
    text = [fill(MACOS_HEADER, jobs=parts, min_epoch=MIN_EPOCH, epoch_suffix=EPOCH_SUFFIX,
                 secrets=secret_declarations(('GPG_PRIVATE_KEY', 'GPG_PASSPHRASE',
                                              *CACHE_SECRETS)))]
    # Both architectures publish ThinLTO caches, each to its own slot.
    text.append(setup(
        '${{ env.RELEASE_BUILD }}',
        "inputs.use-cache && inputs.zelium-ref == '' && !inputs.repro && !inputs.cold-link &&\n"
        "            github.ref == 'refs/heads/main' && steps.zelium.outputs.trusted == 'true'",
        'only builds of main that write the cache publish a ThinLTO cache', trust=True))
    runners = '[' + ','.join(f'"{label}"' for label in MACOS_RUNNERS) + ']'
    parts_text = [fill(MACOS_FIRST_PART, checkout=LINUX_CHECKOUT, last=parts, runners=runners,
                       trusted_zelium=LINUX_TRUSTED,
                       cache=cache_inputs(f"{LINUX_TRUSTED} && env.ZELIUM_CACHE != 'off'"))]
    for n in range(2, parts + 1):
        comment = ('  # After the part before and its cache job, so that this part starts from '
                   'the manifest\n  # it published; that job failing (or skipped) does not stop '
                   'the chain.\n') if n == 2 else ''
        parts_text.append(fill(LINUX_NEXT_PART, n=n, p=n - 1, comment=comment))
    signs = sign_jobs('cache_part_', 'ZELIUM_PART', ids, 'Publish the cache manifest, part {n}',
                      lambda n, build: f"!cancelled() && needs.{build}.outputs.manifest-sha256 "
                                       f"!= '' &&\n      {LINUX_WRITE}",
                      "The only jobs that sign the cache's manifests, of a write build (main and "
                      "the pinned zelium, on zelium's main). The build goes on when one fails.",
                      LINUX_MODE, continue_on_error=True, needs=lambda build: ['setup', build])
    for part, sign in zip(parts_text, signs):
        text += ['\n' + part, sign]
    after = [*ids, 'thinlto_check', 'package']
    text.append('\n' + fill(
        MACOS_TAIL, setup_parts=flow(['setup', *ids]), parts=flow(ids), checkout=LINUX_CHECKOUT,
        verdict=joined('thinlto-verdict'), base=joined('thinlto-base'),
        tree=folded(last_set(ids, 'tree-sha256'), '||', 12), sign=LINUX_SIGN,
        trusted=TRUSTED, trusted_zelium=LINUX_TRUSTED, ci=CI, dmg=MACOS_DMG,
        gate=gate(after, "!cancelled() && needs.package.result == 'success'",
                  '${{ env.RELEASE_BUILD }}'),
        # Not after the package job: the archive is published while the image is made.
        thinlto=thinlto(['setup', *ids, 'thinlto_check'], LINUX_WRITE, 'macos', LINUX_MODE,
                        continue_on_error=True),
        delete=delete_tree('cleanup', ['package', 'thinlto_check'],
                           "!cancelled() && needs.package.result == 'success' &&\n"
                           "      needs.thinlto_check.result != 'failure'",
                           '"build-cache-$ARCH"')))
    return ''.join(text)


GENERATORS = {'linux': linux, 'windows': windows, 'macos': macos}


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
