# Release builds

Release builds of both platforms run on GitHub-hosted runners only (4 cores, 16 GB, 6 hours per
job), never on self-hosted machines. A Chromium build does not fit in one such job, so it runs as a chain of
jobs, each handing the build tree to the next.

## Linux

[zelium-linux](https://github.com/zeliumhq/zelium-linux), workflow `build.yml`:

1. **Build, part 1 to 4**: part 1 prepares the tree first (Chromium's source, Helium's patches,
   then zelium's, the PGO profile, GN) and compiles in the same job. Each part compiles for up
   to about 5 hours and hands the tree on. With a warm cache, part 1 alone usually finishes it.
2. **Package**: AppImage, `.deb` and a tarball, each with a signed record of where it was built.
   Repacking the same tree with the same tools produced identical unsigned files in CI.
3. **Smoke test** (`smoke.yml`, about 3 minutes): the `.deb` installed, the tarball and the
   AppImage each start headless with the sandbox on a fresh Ubuntu runner, report the expected
   versions and zelium's name, load a page and run for 30 seconds without a crash.
4. **Release**, only when the smoke test passed: a pre-release by default.

With a warm compile cache, allow about an hour and a half including a fresh release link.
Without any cache, compiling alone is about 13 hours of runner time (measured by the first
warm-up, see [new-helium.md](new-helium.md)).

## Windows

[zelium-windows](https://github.com/zeliumhq/zelium-windows), workflow `main.yml`:

1. **Check the sources** on Linux in a few minutes: every patch is tried against the real
   Windows sources before hours are spent compiling.
2. **Stage 1, 2, …**: each stage builds for about 5¼ hours and hands the tree on as an artifact.
3. **Package**: installer, mini installer and portable zip, signed when the signing secrets are
   set.
4. **Smoke test** (`smoke.yml`, about 3 minutes): the portable zip and the installer, run
   silently, each start headless on a fresh Windows runner and pass the same checks as on Linux.
5. **Publish**, only when the smoke test passed: always a pre-release.

Both platforms skip restored ThinLTO objects for a release. See [cache.md](cache.md) for the
separate link check and independent build comparisons.

## Versions

`<Helium version>-z<n>`, for example `0.23.0.1-z1`. A build of a zelium commit other than the
pinned one gets `.g<commit>` appended and is never released.

## Checking a download

Every published package has a signed record of which workflow, on which commit, built it:

```sh
gh attestation verify zelium-0.23.0.1-z1-x86_64.AppImage --repo zeliumhq/zelium-linux
```

Details: the READMEs of [zelium-linux](https://github.com/zeliumhq/zelium-linux#readme) and
[zelium-windows](https://github.com/zeliumhq/zelium-windows#readme).
