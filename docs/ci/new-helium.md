# A new Helium release

zelium follows every stable Helium release. A new Helium usually means a new Chromium, and the
first build on it would find almost nothing in the cache: most of a day of compiling. The warm-up
does that work before zelium moves, in parallel.

## What happens

1. **The watcher notices.** [tools/helium-watcher](../../tools/helium-watcher/README.md) is a
   small Cloudflare Worker that checks Helium's releases every 10 minutes. On a release newer than
   the one zelium is on, it starts the warm-up in zelium-linux (and in zelium-windows once Helium
   has the same release for Windows).
2. **The warm-up compiles.** `warm-helium-cache.yml` prepares the new Helium with zelium's patches
   (as far as they still apply) and splits the compiles between 12 Linux or 16 Windows jobs by default. Each job
   stores its results in the cache, and a job that runs none of the build's code signs its list.
3. **zelium moves to the new Helium.** Its patches are brought up to date and the pinned Helium is
   moved.
4. **The release build** of the new Helium loads the warm-up's lists next to its own and takes
   nearly every compile from the cache. Its packages are smoke-tested and published as
   pre-releases.

In warm-only mode, start steps 3 and 4 manually using [helium-update.md](helium-update.md).

## How long

The first warm-up, of Helium 0.23.3.1 on Linux on 2026-12-17:

| | |
|---|---|
| Warm-up, 8 jobs (measured) | 2 h 16 min, about 13 hours of runner time |
| Compiles the build then finds in the cache (estimated) | 99.4–99.5 % |
| Release build after it (as long as a warm build takes) | about 1.5 h |

With the default 12 jobs the warm-up should take about an hour and a half. All of zeliumhq's
repositories together run at most 20 jobs at a time, so jobs beyond that wait their turn.

Details: [docs/warm-up.md in zelium-linux](https://github.com/zeliumhq/zelium-linux/blob/main/docs/warm-up.md).
