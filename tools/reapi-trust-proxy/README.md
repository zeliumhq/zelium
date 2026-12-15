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
| replay a signed manifest of another slot | `serve -expected-slot` rejects any manifest whose embedded slot differs, e.g. a `win-x64-fast` manifest in a `win-x64-official` build. |
| lie in `FindMissingBlobs` or drop blobs | This costs an extra upload or a cache miss, never integrity. siso falls back to local execution (see below). |
| go down | Capabilities are answered by the proxy itself, so siso still starts. Every lookup misses and the build runs locally. |

Out of scope: confidentiality, since the server sees every blob it stores. A
compromised signing workflow is also out of scope: protect the workflow that
runs `serve -allow-write` and the attestation step.

Where to look in the code:
- `verify.go`: the digest checks.
- `blobs.go`: how reads are buffered and verified before delivery.
- `actioncache.go`: the local ActionCache.
- `manifest.go`: the file format.

## CI flow

```sh
# 1. Fetch the slot's manifest from the cache server (untrusted transport).
reapi-trust-proxy pull-manifest -slot win-x64-official -out ac.zst -allow-missing $UPSTREAM
# 2. Verify origin. Skip -load-ac if the file is missing or this fails.
gh attestation verify ac.zst --repo zeliumhq/zelium --signer-workflow <workflow>
# 3. Serve. The control file means it is ready.
reapi-trust-proxy serve -expected-slot win-x64-official -load-ac ac.zst \
  -allow-write -save-ac ac.new.zst -summary-out "$GITHUB_STEP_SUMMARY" \
  -control-file proxy.json $UPSTREAM &
# 4. Build (flags below), then stop. This works on Windows too: no signals needed.
reapi-trust-proxy stop -control-file proxy.json
# 5. Attest ac.new.zst (actions/attest-build-provenance), then publish it:
reapi-trust-proxy push-manifest -slot win-x64-official -in ac.new.zst $UPSTREAM
```

`$UPSTREAM` is `-upstream grpcs://HOST:443 -upstream-ca ca.crt -upstream-cert
client.crt -upstream-key client.key`. The CA file is the only root trusted,
TLS is at least 1.2, and there is no plaintext mode.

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
- Only steps that siso's config marks `remote` consult the cache, so Chromium
  needs its remote-exec siso config enabled.

## Commands

| Command | Purpose |
|---|---|
| `serve` | REAPI on `-listen` (loopback only, default `127.0.0.1:9092`). `-load-ac` (repeatable) and `-save-ac` need `-expected-slot`. `-allow-write` accepts `UpdateActionResult`. `-max-ac-entries` (default 250000) drops the least recently used entries first. |
| `stop` | `POST /shutdown` to the control endpoint with the bearer token from `-control-file`. It returns once the manifest and summary are written. Exit code 0 means saved. |
| `push-manifest` / `pull-manifest` | Store or fetch a slot's manifest in the cache server. The blob sits in CAS; the pointer is an AC entry under the reserved instance `__zelium_manifest_v1`, action `sha256("manifest-slot:" + slot)`. `pull` checks the bytes against the pointer's digest and never leaves a stale `-out` file. It exits 3 when the slot has none (0 with `-allow-missing`). |
| `inspect` | Print a manifest's slot, generation and entry count. |

Counters are exposed by `GET /stats` on the control endpoint and printed by
`stop`. `cas_mismatch_count` > 0 means the cache server is corrupt or
tampered with; CI should alert on it.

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
  drops execution metadata (timestamps, worker names).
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
- CA pinning.
- Isolation from the upstream ActionCache (zero upstream AC calls).
- Cross-slot rejection.
- Manifest determinism, merge and cap.
- The control-endpoint shutdown, run as separate processes.
