# The shared cache

Builds share their compile results through a cache server that zelium runs. With it, a build
compiles only what changed since the last one, instead of about 47 000 files.

## Why the server is not trusted

Anyone who broke into the server could try to slip a tampered object file into a release. So the
builds treat it as a stranger's disk, through `reapi-trust-proxy`
([tools/reapi-trust-proxy](../../tools/reapi-trust-proxy/README.md)), which sits between the
compiler driver and the server:

- **Every file is checked by its hash** before the build gets it. A wrong file is refused, the
  step compiles locally, and the job fails with a security error.
- **Only signed results count.** The server's own list of "this compile gave that file" is never
  used. Builds use only lists (manifests) that GitHub signed for a workflow on the `main` branch
  of zelium-linux or zelium-windows,
  and only jobs that run none of the build's code may sign. A build checks the signature before
  it loads one.
- **Only main writes.** Pull requests and other branches read at most.
- **When in doubt, compile.** Anything that does not check out is built locally: slower, never
  wrong.

## The link cache

The last step, linking the browser into one binary, takes about 27 minutes on its own, mostly
generating machine code for thousands of modules. The linker can keep that code per module (its
ThinLTO cache) and reuse it when a module did not change. The builds carry it from one build to the
next as one signed archive, under the same rules as above.

The cache is scoped to the Helium release, upstream revision and link configuration. A release
or a reproducibility build skips the previous link cache. Ordinary incremental builds can reuse
it. Only a fresh link or a successful byte comparison can seed the next archive. After three
consecutive passes the automatic comparison runs weekly. An empty set of cold objects or a
missing entry fails the comparison, even if the browser binaries match.

## Reproducibility checks

Compare the same commits on separate runners. Use `repro: true` for the reference run: it builds
in a slot of its own, without a warm-up's lists or a previous link cache. Compare the unsigned
packages and their extracted files independently. A passing smoke test says nothing about byte
equality.

- On Linux, [repacking the same tree twice](https://github.com/zeliumhq/zelium-linux/actions/runs/50286748418/job/155106492654)
  produced identical tar, deb, AppImage, zsync and symbol archives. A separate
  [incremental link check](https://github.com/zeliumhq/zelium-linux/actions/runs/50382807199/job/155492687864)
  found a different binary and 26,945 different objects out of 42,908. The slot was reset.
- On Windows, the [regular](https://github.com/zeliumhq/zelium-windows/actions/runs/50257289671)
  and [reference](https://github.com/zeliumhq/zelium-windows/actions/runs/50257293647) builds
  of zelium `a2649e1` both linked without a previous build's ThinLTO archive. Only `chrome.dll`
  differed in both payloads (125 of 126 portable and 294 of 295 installed files matched).
  All three package hashes differed. See zelium-windows' reproducibility instructions.

The trust boundary includes the runners, CI workflows, signing identities and toolchain. A valid
attestation establishes origin, not correctness or freshness. A previously signed archive of
the same scope may be replayed. The link check and independent builds address different risks.
