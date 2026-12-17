# Release builds

Release builds of both platforms run on GitHub-hosted runners only (4 cores, 16 GB, 6 hours per
job), never on self-hosted machines. A Chromium build does not fit in one such job, so it runs as a chain of
jobs, each handing the build tree to the next.

## Linux

[zelium-linux](https://github.com/zeliumhq/zelium-linux), workflow `build.yml`:

1. **Prepare the tree**: Chromium's source, Helium's patches, then zelium's, the PGO profile, GN.
2. **Build, part 1 to 10**: each part compiles for up to about 5 hours and hands the tree on.
   With a warm cache, part 1 alone usually finishes it.
3. **Package and release**: AppImage, `.deb` and a tarball, each with a signed record of where it
   was built.

With a warm cache a build takes about an hour and a half; 27 minutes of it is the final link.
Without any cache, compiling alone is about 13 hours of runner time (measured by the first
warm-up, see [new-helium.md](new-helium.md)).

## Windows

[zelium-windows](https://github.com/zeliumhq/zelium-windows), workflow `main.yml`:

1. **Check the sources** on Linux in a few minutes: every patch is tried against the real
   Windows sources before hours are spent compiling.
2. **Stage 1, 2, …**: each stage builds for about 5¼ hours and hands the tree on as an artifact.
3. **Package**: installer, mini installer and portable zip, signed when the signing secrets are
   set.

## Versions

`<Helium version>-z<n>`, for example `0.23.0.1-z1`. A build of a zelium commit other than the
pinned one gets `.g<commit>` appended and is never released.

## Checking a download

Every package has a signed record of which workflow, on which commit, built it:

```sh
gh attestation verify zelium-0.23.0.1-z1-x86_64.AppImage --repo zeliumhq/zelium-linux
```

Details: the READMEs of [zelium-linux](https://github.com/zeliumhq/zelium-linux#readme) and
[zelium-windows](https://github.com/zeliumhq/zelium-windows#readme).
