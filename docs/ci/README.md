# How zelium is built

A short map of zelium's release builds: what runs where, and where the details are. The
development build is something else: it runs on a build machine, see
[development.md](../development.md).

## The pieces

| Repository | What it holds |
|---|---|
| [zelium](https://github.com/zeliumhq/zelium) (this one) | the browser: patches on top of Helium, new source files, docs; the cache proxy (`tools/reapi-trust-proxy`) and the Helium release watcher (`tools/helium-watcher`) |
| [zelium-linux](https://github.com/zeliumhq/zelium-linux) | the Linux build on GitHub Actions: AppImage, `.deb`, tarball |
| [zelium-windows](https://github.com/zeliumhq/zelium-windows) | the Windows build on GitHub Actions: installer and portable zip |

zelium-linux and zelium-windows pin a zelium commit (a submodule) and build it on top of
Helium's own Linux or Windows build.

## The whole path

```mermaid
flowchart LR
    helium[New Helium release] --> watcher[Release watcher]
    watcher --> warm[Cache warm-up<br/>parallel compile jobs]
    watcher -. optional webhook .-> port[zelium moved to<br/>the new Helium]
    warm --> cache[(Remote cache)]
    port --> build[Release build]
    cache --> build
    build --> release[Packages on<br/>GitHub Releases]
```

1. Helium publishes a release. The watcher notices it on its next ten-minute check
   ([new-helium.md](new-helium.md)).
2. The warm-up compiles the new Helium in many jobs at once and stores the results in the cache.
3. zelium's patches are moved to the new Helium.
4. The release build runs on GitHub's own runners, takes nearly all of its compiles from the
   cache, and packages the result ([builds.md](builds.md)). A smoke test starts every package
   before anything is published.
5. The cache server is not trusted: every result is checked, and only results that a `main` build
   of zelium-linux or zelium-windows signed are used ([cache.md](cache.md)).

Use [helium-update.md](helium-update.md) for steps 3 and 4. In warm-only mode the watcher
stops after dispatching the two warm-ups. Final releases are manual.

## Where things stand (December 2026)

| | |
|---|---|
| Linux release build with the shared cache | works |
| Linux cache warm-up | works; first run 2026-12-17 |
| Linux link cache (ThinLTO) with its automatic check | development builds only, fresh link for release |
| Windows release build | x64 installer and portable packages built |
| Windows warm-up | first run 2026-12-17 (Helium 0.23.3.1) |
| Windows link cache (ThinLTO) | development builds only, fresh link for release |
| Smoke test before every release (Linux, Windows) | added 2026-12-18 |
| Release watcher | warm-only, every 10 minutes |
| Moving to a new Helium and pre-releasing on its own | webhook off ([playbook](helium-update.md)) |
| macOS | not started |
