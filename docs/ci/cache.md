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

Chromium warns that this cache can make a build differ from one without it. So it is checked
automatically: until three checks in a row have passed, and once a week after that, the build links
again without the cache and compares the two results byte for byte. On any difference the cache
is thrown away and the next builds link from scratch.

Whether two whole builds of the same commit give identical packages is being measured:
`build.yml` in zelium-linux can build from nothing (`repro`) to compare with a cached build.

Details: [zelium-linux's README](https://github.com/zeliumhq/zelium-linux#build-cache-and-verifying-releases).
