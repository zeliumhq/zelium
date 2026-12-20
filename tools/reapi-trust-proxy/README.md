# reapi-trust-proxy

A local REAPI v2 endpoint for `siso` that uses our remote cache server
(bazel-remote behind strict mTLS) as **untrusted storage**. CI builds get
remote caching, but nothing the server sends can change what ends up in the
build.

```
siso ──plain gRPC, loopback──▶ reapi-trust-proxy ──mTLS──▶ bazel-remote (untrusted)
                                │
                                └─ ActionCache: in-process, from attested manifests only
```

## Threat model

**Trusted:** the CI runner and its siso, the workflow that signs manifests
(GitHub OIDC / Sigstore via `gh attestation verify`), our CA and client key.
**Untrusted:** the cache server, its disk, and whoever controls it.

| The server could… | What happens |
|---|---|
| send wrong bytes for a blob | Every CAS read is hashed (SHA-256 and size) **before** siso gets a byte. A mismatch returns `DATA_LOSS`, increments `cas_mismatch_count` and is logged as `SECURITY:`. siso then builds the step locally. |
| serve a poisoned action result | `serve` never reads the server's ActionCache. Results come only from manifests CI verified with `gh attestation verify`, or from this build's own siso. |
| replay a signed manifest of another slot | `serve -expected-slot` rejects any manifest whose embedded slot differs, e.g. a `win-x64-fast` manifest in a `win-x64-official` build. A manifest loaded with `-load-ac-slot SLOT=PATH` must carry exactly `SLOT`, and `SLOT` must be the expected slot or lie under it (`win-x64-official.…`). |
| lie in `FindMissingBlobs` or drop blobs | This costs an extra upload or a cache miss, never integrity. siso falls back to local execution (see below). |
| stall, or pad a zstd stream forever (e.g. with skippable frames) | A blob's compressed input is cut off at twice its size plus 1 MiB, and every upstream call has a deadline (below). The read fails and siso builds the step locally. |
| claim sizes the proxy cannot hold | `BatchReadBlobs` over 64 MiB in total and `GetTree` directories over 16 MiB are refused before anything is allocated or fetched. |
| go down | Capabilities are answered by the proxy itself, so siso still starts. Every lookup misses and the build runs locally. |

Out of scope: confidentiality, since the server sees every blob it stores. A
compromised signing workflow is also out of scope: protect the workflow that
runs `serve -allow-write` and the attestation step.

The server's address is treated as a secret, since CI logs are public. The
proxy never logs it, and it redacts host names, IPs and ports from upstream
errors before they reach the log or siso.

Where to look in the code:
- `verify.go`: the digest checks.
- `blobs.go`: how reads are buffered and verified before delivery.
- `actioncache.go`: the local ActionCache.
- `manifest.go`: the file format.

## CI flow

```sh
# 1. Fetch the slot's manifest from the cache server (untrusted transport).
reapi-trust-proxy pull-manifest -slot win-x64-official -out ac.zst -allow-missing $UPSTREAM
# 2. Verify origin: signed by the CI repository's workflow on main (zelium-windows'
#    build-steps.yml for this slot; zelium-linux's build-parts.yml for linux-* slots).
#    Skip -load-ac if the file is missing or this fails. zelium's
#    `python3 ci/zelium_ci attest verify ac.zst --repo zeliumhq/zelium-windows --workflow build-steps.yml`
#    runs the same check with retries and prints verified, rejected or unchecked.
gh attestation verify ac.zst --repo zeliumhq/zelium-windows \
  --cert-identity https://github.com/zeliumhq/zelium-windows/.github/workflows/build-steps.yml@refs/heads/main \
  --source-ref refs/heads/main --deny-self-hosted-runners
# 3. Serve. The control file means it is ready.
reapi-trust-proxy serve -expected-slot win-x64-official -load-ac ac.zst \
  -allow-write -save-ac ac.new.zst -summary-out "$GITHUB_STEP_SUMMARY" \
  -control-file proxy.json $UPSTREAM &
# 4. Build (flags below), then stop. This works on Windows too: no signals needed.
reapi-trust-proxy stop -control-file proxy.json
# 5. Check the new manifest, then attest it (actions/attest-build-provenance)
#    only if inspect exits 0, then publish it:
reapi-trust-proxy inspect -in ac.new.zst -expected-slot win-x64-official
reapi-trust-proxy push-manifest -slot win-x64-official -in ac.new.zst $UPSTREAM
```

`$UPSTREAM` is `-upstream grpcs://HOST:443 -upstream-ca ca.crt -upstream-cert
client.crt -upstream-key client.key`. The CA file is the only root trusted,
TLS 1.3 is required (the server speaks nothing older), and there is no plaintext
mode.

Jobs that only read the cache run `serve` without `-allow-write`. That
refuses all writes, not just action results: `BatchUpdateBlobs` and
`ByteStream.Write` return `PERMISSION_DENIED` without contacting the server.
The refusals are counted in `cas_writes_rejected`.

## siso flags

These flags were verified with siso v1.6.9 against this proxy. siso ran in
insecure mode with no credential lookup and made no Google calls:

```sh
siso ninja -C out/Default -project= \
  -reapi_address=127.0.0.1:9092 -reapi_instance=default_instance -reapi_insecure \
  -re_exec_enable=false \
  -re_cache_enable_write        # only in jobs that run serve -allow-write
```

- `-reapi_insecure` can instead come from `RBE_service_no_security=true`, and
  `-reapi_address` from `SISO_REAPI_ADDRESS` (both per siso's source).
- `-re_exec_enable=false` makes siso run a step locally after any cache-hit
  failure: a missing output, or `DATA_LOSS` from a tampered blob. This was
  verified end to end. A cold build wrote `cache-write:3`; tampered and
  evicted blobs ran `local:3` and the build succeeded.
- Keep the default `-output_local_strategy=full`. It downloads outputs at hit
  time, where the fallback applies. With lazier strategies, a blob that went
  missing fails a later step instead.
- `serve -verify-cas-on-hit` adds one `FindMissingBlobs` per hit and turns hits
  with evicted outputs into misses up front.
- Windows slots (`win-*`) fetch only the requested outputs. Windows siso
  uses both batch reads and streams, so prefetching related outputs on a
  stream can fetch a blob that the client already read in a batch.
- Only steps that siso's config marks `remote` consult the cache, so Chromium
  needs its remote-exec siso config enabled.

### siso in a Docker container

`-listen` takes loopback addresses only. If siso runs in a container without
`--network=host`, it cannot reach the host's loopback. In that case, bind
`serve` to the Docker bridge address and point siso at it:

```sh
reapi-trust-proxy serve -allow-private-listen -listen 172.17.0.1:9092 ...
siso ninja ... -reapi_address=172.17.0.1:9092
```

`-allow-private-listen` also accepts private (RFC 1918, `fc00::/7`) and
link-local IP addresses. Host names, `0.0.0.0`, `::` and public IPs are
always refused. The control endpoint (`-control-addr`) stays on loopback in
all cases. REAPI has no authentication, so every container on that bridge
can read the cache through `serve`. With `-allow-write`, they can write to it
too. Use the flag only on runners where every container is part of the
build.

## Commands

| Command | Purpose |
|---|---|
| `serve` | REAPI on `-listen` (loopback only, default `127.0.0.1:9092`; see `-allow-private-listen` above). `-load-ac` (repeatable) and `-save-ac` need `-expected-slot`. `-load-ac-slot SLOT=PATH` (repeatable) loads a manifest of another slot of the same family as well, see [Warm-up manifests](#warm-up-manifests). `-allow-write` accepts CAS uploads and `UpdateActionResult`; without it, both are refused. `-max-ac-entries` (default 250000) drops the least recently used entries first. |
| `stop` | `POST /shutdown` to the control endpoint with the bearer token from `-control-file`. It returns once the manifest and summary are written. Exit code 0 means saved. |
| `push-manifest` / `pull-manifest` | Store or fetch a slot's manifest in the cache server. The blob sits in CAS; the pointer is an AC entry under the reserved instance `__zelium_manifest_v1`, action `sha256("manifest-slot:" + slot)`. `serve` refuses it, and every other instance that starts with `__zelium_`, in every RPC. `pull` checks the bytes against the pointer's digest, streams them to disk and never leaves a stale `-out` file. It refuses manifests over `-max-size` (default 128 MiB). It exits 3 when the slot has none (0 with `-allow-missing`). |
| `push-file` / `pull-file` | The same for any other file CI keeps between builds, such as the linker's ThinLTO cache: pointer under the reserved instance `__zelium_file_v1`, action `sha256("file-slot:" + slot)`, so a file never stands in for a manifest or the other way round. `push` hashes the file first and then streams it, so it may be bigger than RAM. `pull` spools a big file next to `-out`, checks it against the pointer's digest, and refuses files over `-max-size` (default 16 GiB). Exit codes as for the manifests. The bytes are opaque here: CI runs `gh attestation verify` on the file before it uses it. |
| `stat-file` | Prints the digest a slot's file pointer names (`present slot=… size=… sha256=…`, or `missing`) without downloading the file. CI compares it before it replaces a file, so that a build only replaces the file it started from. Upstream is untrusted, so this only keeps honest builds from overwriting each other; it proves nothing. |
| `inspect` | `inspect -in FILE -expected-slot SLOT` checks a manifest as `serve -load-ac` would: format, slot, and every entry's action result. On success it prints `ok slot=… generation=… entries=… sha256=…` and exits 0. Any error or a slot mismatch exits 1. CI runs it before attesting a manifest. |

Counters are exposed by `GET /stats` on the control endpoint and printed by
`stop`. `cas_mismatch_count` > 0 means the cache server is corrupt or
tampered with; CI should alert on it.

## Warm-up manifests

A cache warm-up (zelium-linux's `warm-helium-cache.yml`) compiles a new Helium
in parallel jobs before zelium's own build of it. Each job keeps its manifest
in a slot of its own under the build's slot, e.g.
`linux-x86_64-official.helium-0.23.3.1-83f1451d2e01.shard-3`, so that the jobs don't
replace each other's manifests or the build's. The build then loads them next
to its own slot's manifest:

```sh
reapi-trust-proxy serve -expected-slot linux-x86_64-official -load-ac ac.zst \
  -load-ac-slot linux-x86_64-official.helium-0.23.3.1-83f1451d2e01.shard-3=warm-3.zst ...
```

- `SLOT` must be `-expected-slot` itself or begin with `-expected-slot` and a
  dot: a `linux-x86_64-official` build never loads a `-nopgo` or Windows
  manifest this way. The manifest must carry exactly `SLOT`, so the server
  can't hand one shard's or one Helium's manifest out as another's.
- CI checks each file's origin with `gh attestation verify` before it names it
  here, against the workflow that signs that kind of manifest.
- Entries merge as with several `-load-ac` files: on a key in both, the more
  recently used entry wins, and the run's generation is one past the highest
  loaded. The saved manifest carries `-expected-slot`. A warm-up's entries keep
  the low generation of its own run until a build hits them, so the
  `-max-ac-entries` cap drops the ones the build didn't use first.

## Behaviour notes

- siso sees SHA-256 only and no compression: the loopback hop gains nothing
  from compression, and the proxy hashes exactly what it delivers. Towards
  the server it uses zstd if the server offers it.
- `ByteStream.Read` buffers the whole blob, verifies it, then sends the
  requested `read_offset`/`read_limit` range. Blobs are held in RAM up to
  64 MiB each within `-mem-budget-mib`, otherwise in temp files.
  `GetTree` is rebuilt from verified directory blobs.
- Uploads are checked against their digest before they go upstream.
- The ActionCache refuses failed actions (exit code ≠ 0), malformed digests,
  and inline stdout/stderr/file contents that do not match their digests. It
  also refuses output paths that could leave the working directory: empty
  paths, NUL bytes, absolute paths (`/x`, `\x`, `C:\x`, `\\host\share`) and
  `..` segments with either separator. Symlink targets may use `..` but may
  not be absolute; capabilities advertise `SymlinkAbsolutePathStrategy`
  `DISALLOWED`. It drops execution metadata (timestamps, worker names).
- Upstream calls without a deadline from siso get one: 5 minutes for unary
  calls, and 2 minutes plus 1 second per MiB (at most 2 hours) for a blob
  transfer.
- A manifest is deterministic. The same entries always give the same bytes,
  sorted by (instance, action digest). Each entry records the run generation
  that last used it; the cap evicts by that.

## Build and test

```sh
CGO_ENABLED=0 go build -trimpath -ldflags='-s -w' .   # GOOS=windows|linux, GOARCH=amd64|arm64
go test -race ./...
# Live round trip against the real server, in the test slot "__selftest":
REAPI_LIVE_UPSTREAM=grpcs://HOST:443 REAPI_LIVE_PKI=/path/to/pki go test -run Live -v .
```

The unit tests run a fake bazel-remote behind mTLS with a throwaway PKI. They
cover:
- Round trips with and without zstd.
- Tampering by flipping, truncating or extending a blob in Batch, ByteStream
  and GetTree reads: zero bytes are delivered.
- CA pinning and the TLS 1.3 minimum.
- Isolation from the upstream ActionCache (zero upstream AC calls).
- Cross-slot rejection.
- Manifest determinism, merge and cap.
- The control-endpoint shutdown, run as separate processes.
- Hardening (`security_test.go`):
  - Read-only CAS and the reserved instance, in every RPC.
  - Oversized digests, directories, manifests and zstd windows.
  - Endless skippable zstd frames, and upstream deadlines.
  - Output path traversal, and `inspect` pass and fail cases.
  - The listen policy, including a real serve on a private interface.
  - Redaction of the upstream address from logs and errors.
