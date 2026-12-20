# Shared CI code

`ci/zelium_ci` is the code that the Linux and Windows builds
([zelium-linux](https://github.com/zeliumhq/zelium-linux),
[zelium-windows](https://github.com/zeliumhq/zelium-windows)) share. Both check out zelium, so
both run it from here instead of keeping copies in step. It needs Python 3.10 or newer and nothing
outside Python's standard library, and it behaves the same on Linux and Windows.

```sh
python3 ci/zelium_ci COMMAND ...       # from a checkout of zelium
python3 -m zelium_ci COMMAND ...       # with ci/ on PYTHONPATH
python3 ci/smoke.py ...                # the smoke test, with the flags it always had
```

| Command | Module | What it does |
|---|---|---|
| `retry` | `retry.py` | Runs a command until it succeeds, with exponential (or linear) backoff. `call()` does the same for a Python function. |
| `attest verify` | `attest.py` | `gh attestation verify` with a verdict: `verified`, `rejected` or `unchecked` (exit 0, 1, 2). |
| `slot` | `slots.py` | Builds, takes apart and checks the remote cache's slot names. |
| `siso-flags` | `siso.py` | siso's flags for the remote cache: look up, never execute remotely. |
| `proxy` | `proxy.py` | Builds reapi-trust-proxy from this checkout (`proxy build`), and finds `SECURITY:` lines in its logs (`proxy scan`). `ProxySession` runs it around a build. |
| `cache` | `cache.py` | The remote cache around a build (`cache run -- COMMAND`): fetches, verifies and loads the manifests, runs the build against the proxy, and decides what may be published. `publish-manifest`, `publish-file` and `reset-file` are the publish jobs' side. |
| `artifact` | `artifact.py` | SHA-256 digests of a file or a set of files (`hash`), and their checks (`verify`, `verify-set`). |
| `gn-args` | `gn_args.py` | Merges GN args files; a later file's value wins. |
| `smoke` | `smoke.py` | Starts a packaged browser headless and checks that it works. |
| `platform` | `platforms/` | A platform's data (slot prefix, siso instance, release targets) as JSON. |

`gha.py` has no command: it writes step outputs, the step summary and masks for the others, and
builds the environment of untrusted code.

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
