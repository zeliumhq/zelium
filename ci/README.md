# Shared CI code

`ci/zelium_ci` is the code that the Linux, Windows and macOS builds
([zelium-linux](https://github.com/zeliumhq/zelium-linux),
[zelium-windows](https://github.com/zeliumhq/zelium-windows), zelium-macos) share. Each checks out
zelium, so each runs it from here instead of keeping copies in step. It needs Python 3.10 or newer
and nothing outside Python's standard library, and it behaves the same on Linux, Windows and
macOS.

```sh
python3 ci/zelium_ci COMMAND ...       # from a checkout of zelium
python3 -m zelium_ci COMMAND ...       # with ci/ on PYTHONPATH
python3 ci/zelium_ci COMMAND --help    # one command's subcommands and flags
python3 ci/smoke.py ...                # the smoke test, with the flags it always had
```

| Command | Module | What it does |
|---|---|---|
| `retry` | `retry.py` | Runs a command until it succeeds, with exponential (or linear) backoff. `call()` does the same for a Python function. |
| `attest verify` | `attest.py` | `gh attestation verify` with a verdict: `verified`, `rejected` or `unchecked` (exit 0, 1, 2). `--revoked-file` turns down the digests a list names (see "Revoking cache files"). |
| `artifact` | `artifact.py` | SHA-256 digests of a file or a set of files (`hash`), and their checks (`verify`, `verify-set`). `delete` deletes a run's artifacts by name once nothing needs them; it warns, and never fails a job, when GitHub refuses. |
| `slot` | `slots.py` | Builds, takes apart and checks the remote cache's slot names. |
| `siso-flags` | `siso.py` | siso's flags for the remote cache: look up, never execute remotely. |
| `proxy` | `proxy.py` | Builds reapi-trust-proxy from this checkout (`proxy build`), and finds `SECURITY:` lines in its logs (`proxy scan`). `ProxySession` runs it around a build. |
| `cache` | `cache.py` | The remote cache around a build (`cache run -- COMMAND`): fetches, verifies and loads the manifests, runs the build against the proxy, and decides what may be published. It reports what the link started from (`thinlto-base`) from what it verified itself, never from the build, and hands it on with `--thinlto-base-in`. `inspect-manifest`, `publish-manifest`, `publish-file` and `reset-file` are the publishing jobs' side; each requires `--mode write`. |
| `thinlto` | `thinlto/` | The linker's ThinLTO cache from one build to the next: `salt`, `mark`, `note`, `pack` and `restore` in the build; `check` (format, slot, and that the archive is whole) and `verify` (its attestation); `aside` (with `--from-release-file` and `--require-all`: every binary a release ships), `targets`, `put-back` and `verdict` to compare a link with one without the cache; `plan`, `stage-plan`, `publish-action` and `gate` decide when to check, what to publish and whether a release may ship the link; `reset-marker` writes a slot's reset marker for the publishing job to attest. |
| `warm` | `warm/` | The remote cache's warm-up for a new Helium: `apply` and `revert` zelium's patches file by file, `pick` one shard's share of the compiles, `shard` an output's shard. |
| `gn-args` | `gn_args.py` | Merges GN args files; a later file's value wins. |
| `smoke` | `smoke.py` | Starts a packaged browser headless and checks that it works. |
| `release` | `release.py` | A release's `tag` and its `anchor` ref, `verify-packages` (the exact file set, signatures, checksums bound to the producing job, provenance attestations by the exact signer), `publish` with tag reuse and prefix-scoped pruning, `dev-assets` and `notes`. |
| `chain` | `chain.py` | Writes the build-chain workflow of a platform (`--platform linux`: zelium-linux's `build-parts.yml`, `windows`: zelium-windows' `build-steps.yml`, `macos`: zelium-macos' `build-parts.yml`), with the action pins taken from the caller's own workflows (`--pins`); `--check` exits 1 with a diff when the file is not what it writes. |
| `platform` | `platforms/` | A platform's data (slot prefix, siso instance, release targets) as JSON. |

`gha.py` has no command: it writes step outputs, the step summary and masks for the others, and
builds the environment of untrusted code.

## The build chain

A GitHub-hosted job ends after 6 hours, so each platform builds in a chain of jobs that hand the
tree on; GitHub Actions has no loops, so `chain` writes that chain out. A platform repository
keeps the generated file and checks it in CI:

```sh
python3 zelium/ci/zelium_ci chain --platform linux --output .github/workflows/build-parts.yml \
    --pins '.github/workflows/*.yml' --pins '.github/actions/*/action.yml' --check
```

The jobs of the chain that run no build code call `thinlto plan`, `proxy build`, `cache
inspect-manifest`, `cache publish-manifest`, `thinlto publish-action`, `artifact verify`, `thinlto
check`, `thinlto reset-marker`, `cache publish-file`, `cache reset-file`, `thinlto gate`,
`artifact verify-set`, `artifact hash` and `artifact delete`.
`tests/test_chain.py` takes every one of these lines from both generated workflows, puts realistic
values in place of the expressions and shell variables, and parses each with the command's own
parser, so a renamed command or flag fails the tests, not a build. The steps' outputs that later
steps read are checked against what the commands write, and actionlint checks both workflows.

The jobs that sign a release run in the environment `release`, the jobs that write the cache in
`cache-write`; neither runs build code, and each checks what it signs against the digest the job
before reported. `chain.py`'s docstring lists who may do what, and what the chains expect of the
platforms' composite actions.

## Revoking cache files

A file in the remote cache stays trusted as long as its attestation holds: an action-cache
manifest, a warm-up manifest, a ThinLTO archive or a ThinLTO reset marker. Two ways turn such files
down after the fact:

- **One file:** add its SHA-256 to [revoked.txt](revoked.txt), one digest a line (`#` starts a
  comment). Every job that verifies or replaces a cache file is given it (`--revoked-file`), so a
  revoked file is never loaded again, and a ThinLTO slot that holds one
  counts as empty: the next cold link replaces it. A line that is not a digest fails those jobs, so
  a typo cannot let a file back in.
- **Everything:** raise the repository variable `ZELIUM_CACHE_MIN_EPOCH` of zelium-linux,
  zelium-windows and zelium-macos. Empty or `0` changes nothing; a number N above 0 gives every slot name the suffix
  `_e<N>`, so the builds start from empty slots, and `cache run --min-epoch N` turns down every
  file of an older epoch. Every workflow that names a slot, the warm-ups included, adds the same
  suffix.

A ThinLTO check that finds a difference resets the slot with a reset marker that the publishing
job attests, bound to the slot's name: a build links cold only for a marker it verified as its own
workflow's, of that slot. A marker it cannot verify counts as no cache at all, and the slot heals
with the next archive that `cache publish-file` may put in its place.

## Rules the modules keep

- **Only `verified` lets a file in.** `attest.py` checks the signer with `--cert-identity`, the
  exact workflow file and ref, and on a GitHub-hosted runner by default. With `--run-id` it also
  requires that the attestation was made in that workflow run. `rejected` means GitHub answered
  and the file is not that; `unchecked` means nobody could tell, so a cache neither loads nor
  replaces such a file.
- **Untrusted code gets no way to talk to the runner.** A build, or the browser it built, runs
  with `gha.untrusted_env()`: without `GITHUB_OUTPUT`, `GITHUB_ENV`, `GITHUB_PATH`,
  `GITHUB_STATE`, `GITHUB_STEP_SUMMARY`, the job's tokens and the cache credentials.
  `gha.stop_commands()` makes the runner ignore workflow commands that such a process prints.
- **A value cannot forge an output.** `gha.set_output()` and `gha.set_env()` write a multi-line
  value between random delimiters, and refuse names that are not plain.
- **The cache publishes only what a clean build wrote.** `cache run` decides after the build
  has exited, in the trusted parent: a `SECURITY:` line in any proxy or pull log, a CAS mismatch,
  or a count it cannot read fails the job and publishes nothing. The truth table of
  `cache.decide_publish()` is tested in full.
- **An artifact is checked before it is used.** The job that makes a file reports its SHA-256 as
  a job output; the job that downloads it runs `artifact verify` (or `verify-set`, which also
  refuses missing and extra files, links and paths outside the directory) first.
- **A ThinLTO archive is attested only when it is whole.** `thinlto check` reads all of it: the
  metadata of the platform's format and the slot, only lld's cache entries, as many and as big
  as the metadata says, tar's end with nothing but padding after it, and a zstd stream that
  decompresses to its end with its checksums. A cut or extended archive is refused.
- **Same bytes as before.** `gn-args --platform linux` and `--platform windows` write args.gn
  exactly as the platforms' own mergers did, so an unchanged build does not run `gn gen` again.

## Platforms

`platforms/base.py` defines `PlatformAdapter`, the data that differs between the builds;
`platforms/linux.py` and `platforms/windows.py` hold it. The shared modules take the platform's
values from there. Another platform is a new module with its adapter, registered in
`platforms/__init__.py`.

## Tests

```sh
python3 -m unittest discover -s ci/tests -v
```

[ci-tests.yml](../.github/workflows/ci-tests.yml) runs them on `ubuntu-latest` and
`windows-latest` with Python 3.10 and the newest Python, along with reapi-trust-proxy's Go tests
under the race detector and actionlint on every workflow. The smoke test's end-to-end tests start
`tests/fake_browser.py`, a stand-in for the browser's DevTools endpoint, and run on Linux only.
