# LevelDB block cache

Chromium's LevelDB databases share two block caches of 8 MiB each (a single shared 1 MiB cache on
low-end devices):
`leveldb_chrome::GetSharedBrowserBlockCache()`, which extension storage and the browser's own
databases use, and `GetSharedWebBlockCache()`, for IndexedDB and notifications. LevelDB splits a
cache into 16 shards, 512 KiB each at 8 MiB, and a block read from a table goes into the shard its
key hashes to. A block is at least as large as the largest value in it.

## What went wrong

A block larger than its shard does not fit, and LevelDB cached it anyway. `LRUCache::Insert()`
evicted every entry of the shard that nobody held, and once the reader released the block, it
stayed in the shard, over the shard's capacity, until the shard's next `Insert()`. A shard sees
another insert only when a block hashes to it, which in a browser that reads little else from
LevelDB, Startup boost's background process for one, can be hours away.

uBlock Origin, which Helium bundles, keeps its compiled filter lists (its "selfie") in
`chrome.storage.local`, a LevelDB database, and reads them within the first seconds of every
start. On a fresh profile with uBO's default lists, the browser block cache then held 28.8 MiB:
four blocks of 21.0 MiB (the selfie, 22 MB), 3.9, 1.8 and 1.7 MiB, and six small ones (0.3 MiB)
that had survived them. No other database had a block in it, the web cache was empty, and nothing
changed once a window opened.

## The fix

`patches/zelium/leveldb-cache-oversized.patch` changes `LRUCache::Insert()` in
`third_party/leveldatabase/src/util/cache.cc`: an entry whose charge is larger than its shard's
capacity is handed to the caller uncached, as LevelDB already does for a cache of capacity 0. It
evicts nothing that a cache within its capacity would keep, is freed when the caller releases it,
and replaces an older entry with the same key (including a pinned entry left by `SetCapacity(0)`).
Blocks up to the shard's size are cached as before.

The cost: an oversized block that is read again comes from the file (the kernel's page cache) and
is decompressed again. uBO reads its blocks once per start. When Chromium shrinks the caches under
memory pressure (`SharedBlockCaches::OnReleaseMemory()` and `OnUpdateMemoryLimit()` call
`SetCapacity()`), blocks larger than the smaller shards stop being cached as well, which is what
the pressure asks for.

The patch also adds `CacheTest.OversizedEntryIsNotCached` to `cache_test.cc`: an oversized entry
evicts none of 200 small ones, is not found by `Lookup()`, is freed on `Release()`, and replaces a
cached entry with its key, held or not. zelium does not build `leveldb_unittests`: its
`//base/test:test_support` needs the test fonts Helium prunes from the tree. On 2026-12-17 the
suite's objects were built in a buildbox tree and linked with a `main()` of their own (a
`base::SingleThreadTaskExecutor` and the thread pool, then gtest). With the patch all 224 tests
pass but one compression test that skips for want of zstd; with the unpatched `cache.cc` the new
test is the only one to fail.

## Measured

On the buildbox, 2026-12-17: `out/Dev` headless with Startup boost on, on a copy of one profile
whose uBO had written its selfie, made fresh for each run. The browser process 45 s after a
windowless start, and 30 s after a window opened; medians of 3 runs of each build, the unpatched
one being the shared main build.

| browser process | before | after |
| --- | --- | --- |
| block cache (`TotalCharge()`) | 28.8 MiB in 10 blocks | 0.8 MiB in 12 blocks |
| `Private_Dirty`, windowless | 66.3 MiB | 38.4 MiB |
| `Private_Dirty`, with a window | 71.6 MiB | 43.6 MiB |

The 27.9 MiB that leaves the cache leaves the process: PartitionAlloc maps an allocation over
960 KiB on its own and unmaps it when it is freed. The 12 small blocks after the fix are uBO's
too; nothing evicts them now.
