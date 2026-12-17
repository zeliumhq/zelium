# Extension memory reducer

V8's memory reducer runs memory-reducing full GCs once an isolate has stopped allocating, to give
back what a burst of work left behind. In an extension's process it waits half a minute before the
first one, and uBlock Origin, which Helium bundles, holds 30 MiB of garbage from its start until
then. Zelium starts it after two seconds there.

## What happens

Blink starts the main-thread isolate of an extension's process in background mode
(`v8::Isolate::Priority::kBestEffort`):
`ChromeContentBrowserClientExtensionsPart::AppendExtraRendererCommandLineSwitches()` adds
`--init-isolate-as-foreground` only for MIME type handlers such as the PDF viewer. `Isolate::SetPriority(kBestEffort)` activates the memory reducer
(`Heap::ActivateMemoryReducerIfNeeded()`), and in V8 15.9 (Chromium 159) its state machine
(`v8/src/heap/memory-reducer.cc`) then goes:

- **Wait.** A timer of `--gc-memory-reducer-start-delay-ms` (30000). A full GC in the meantime
  moves the earliest start to `--memory-reducer-delay-ms` (8000) after it, but only the timer
  looks: the first reducer GC comes at 30 s, or 8 s after the last full GC if that is later. In
  a background isolate the timer doesn't wait for a low allocation rate
  (`Heap::ShouldOptimizeForMemoryUsage()`).
- **Run.** A memory-reducing incremental mark-compact, then a second one 500 ms later
  (`--memory-reducer-gc-count=2`, `kShortDelayMs`).
- **Done.** No timer runs. The next round starts when a full GC finds the committed memory (V8's
  old generation, embedder and external memory) up by 10 % and at least 10 MB since the last
  round, or when something reports possible garbage (a context disposed). There is no periodic GC
  while the process idles.

uBlock Origin reads its compiled filters (its selfie) at every start and is ready about 1.5 s
after its first script runs, 3 s after a windowless Startup boost launch on the buildbox. Its own
first full GC, when its heap first reaches its limit, comes while it is still loading and frees
little. The memory of its start then stays: the process's `Private_Dirty` is 86 MiB from about
4 s on and 54 MiB after the reducer's GCs at 31 to 32 s. Almost all of it is outside V8's own heap,
which holds 8.0 MiB before those GCs and 7.9 MiB after them; it goes with the objects that held it.

## The change

`patches/zelium/extension-memory-reducer.patch` appends
`--js-flags=--gc-memory-reducer-start-delay-ms=2000,--memory-reducer-delay-ms=2000` to the
command line of every extension process that `AppendExtraRendererCommandLineSwitches()` doesn't
start in the foreground. The reducer then runs 2 s after the isolate starts, or 2 s after the last
full GC: in uBlock Origin's process 2 s after its own GC at the end of the load. Both flags are
needed. With the first alone, the GC after the load moves the start to 8 s after it; with the
second alone, the timer still fires at 30 s.

- V8 flags are per process, and an extension's process holds that extension only. This includes
  worker isolates in the same process (such as MV3 service workers), which start as
  `kUserBlocking` and therefore still wait for a low allocation rate. Web pages, MIME handler
  processes and the rest of the browser keep V8's defaults.
- The browser's own `--js-flags`, when given, wins:
  `RenderProcessHostImpl::AppendRendererCommandLine()` copies it to every renderer after
  `AppendExtraCommandLineSwitches()` (`PropagateBrowserCommandLineToRenderer()`), the last switch
  wins, and so the patch adds nothing then. Flags another part of the browser put on the renderer's switch before it go after these,
  and V8 takes the last value of a flag. `--jitless` and `--disable-optimizing-compilers`, which
  content appends later for sites without JIT, are added to the same switch.
- The file is the same on Linux, Windows and macOS; nothing is platform-specific.

What stays the same:

- **The work.** At most two reducer GCs a round, as before. Rounds start on the same events but
  coalesce over 2 s instead of 30 s (and 8 s after a full GC): each main-frame context the process
  disposes (closing the extension's popup, options page or tab) starts its own round 2 s later,
  where the defaults run one round for all of them within 30 s. While it waits, the timer polls
  every 2 s rather than 8 s, which samples a few counters.
- **Code.** V8 15.9 flushes bytecode by time: a full GC ages each function that has not run since
  the previous one by the seconds in between (the first GC by nothing), running it resets the age,
  and a function goes at 180 s (`--bytecode-old-time`). Earlier GCs flush nothing that has run in
  the last three minutes; a function that ran only at the start can go about 25 s sooner, three
  minutes after it. Baseline (Sparkplug) code is not flushed at all (`--flush-baseline-code` is
  off). uBlock Origin's request handlers run with every request, and in a waiting process they
  have not run yet.
- **Memory afterwards.** What is left once the reducer has run is the same; only when it runs
  changes. The reducer at 31 s also takes the garbage of whatever the extension did until then,
  as a first page loaded in a new window: with the patch that waits for uBlock Origin's next GC.

## Measured

On the buildbox, 2026-12-17: `out/Dev` with Startup boost on, a windowless launch
(`--no-startup-window`, headless ozone) on a copy of a profile whose uBlock Origin had written its
selfie, made fresh for each run, with every host name but the test's mapped away. One binary: with
`--js-flags=` (empty) the patch adds nothing, so those runs have V8's defaults; three runs of the
main build without the patch matched them. uBlock Origin's process, medians of 6 runs each, times
after the launch:

| `Private_Dirty` | V8's defaults | 2 s |
| --- | --- | --- |
| 3 s | 75.9 MiB | 82.4 MiB |
| 5 s | 86.2 MiB | 87.3 MiB |
| 10 s | 86.2 MiB | 56.0 MiB |
| 35 s | 54.2 MiB | 56.0 MiB |
| under 70 MiB from | 31.8 to 32.0 s | 5.25 to 5.75 s |
| uBlock Origin ready (its own count) | 1493 ms | 1430 ms |

`RssAnon` falls by the same 30 MiB (108 to 77 MiB). At 3 s uBlock Origin is still loading, and
how far it has come varies from run to run. At 35 s the patched runs were 1.8 MiB higher in this
set and level in another (55.9 and 56.0 MiB, 3 runs each with `--expose-gc` and the patch's flags
given by hand), and a forced full GC there (`gc()`) changed neither: what is alive is the same.

A first page at 10 s (a new window opened through DevTools; 60 images and two scripts on hosts
that uBlock Origin's default lists block, served by a local server that logs every request): both
ad requests were blocked in all 12 runs and never reached the server, and the page's times were
within the runs' spread (`loadEventEnd` 231 and 245 ms, an image request 116 and 119 ms, medians
of 6). At 35 s uBlock Origin's process held 55.1 MiB with the defaults and 59.7 MiB with the
patch: the reducer at 31 s had taken that page's garbage as well. Twenty pages 1.5 s apart from
10 s on (3 runs each, 3600 image requests, `--trace-gc` and the patch's flags given by hand): 87 ms
an image request with the defaults and 70 ms with the patch (p90 172 and 101 ms),
`loadEventEnd` 162 and 123 ms; the slowest pages with the defaults came around their reducer GCs
at 31 s and with the buildbox busy, so this says no slower, not faster. uBlock Origin's process ran
3 to 4 full GCs in those 45 s either way, with 84 to 104 ms of main-thread GC pauses with the
defaults and 63 to 74 ms with the patch.
