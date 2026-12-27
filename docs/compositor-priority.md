# Compositor priority

Switching to a workspace whose tab isn't loaded still stalled the window after
[`surface-sync`](surface-sync.md): the workspace slide stopped for 50 to 90 ms and then jumped. It
was seen again on 2026-12-18: after a restart every tab is unloaded, and switching workspaces lagged
badly.

Patch `compositor-priority`, in `content/browser/compositor/viz_process_transport_factory.{h,cc}`
and, for macOS, `content/browser/browser_main_loop.cc`.

## What happened

Zelium's shell is drawn by the browser's own compositor, `ui::Compositor`, and that compositor
works on the browser's UI thread. Viz sends it a BeginFrame, it ticks the animations, lays out and
paints the views, rasterizes the changed tiles and submits the frame. Each of those steps is a task
on the UI thread's default queue.

A page that is loading sends its subresource requests through the browser when an extension
watches them with `webRequest`, as uBlock Origin does: `WebRequestProxyingURLLoaderFactory`,
`TrustedHeaderClient` and `WebRequestHost` run on the UI thread, a few messages for each request.
Those land on the same default queue. A trace of a switch to a Work workspace, whose tab
is a GitHub pull request, counted 3230 tasks on the UI thread in the 180 ms after the page
committed, 160 ms of work in all, and 16758 calls of `KeyedServiceFactory::GetServiceForContext`
among them. The thread was never busy for long at a time, but each step of the compositor waited
in line behind hundreds of those messages. One frame was ready to draw 40 ms after its commit
(`SingleThreadProxy::NotifyReadyToActivate` to `NotifyReadyToDraw`), while the GPU process sat
idle.

A tab that is loaded doesn't load anything when it's shown, so only unloaded tabs did this, and
the heavier the page, the longer the stall. It was worst right after a restart, when every tab but
the active one is unloaded.

## The change

`VizProcessTransportFactory::GetCompositorTaskRunner()` returns the UI thread's task runner of
`BrowserTaskType::kUserInput` instead of the default one. Every compositor of the browser takes its
task runner from there (`WindowTreeHost::CreateCompositor()`), and so does the frame sink that
receives viz's BeginFrames (`params.compositor_task_runner`). That queue has the highest priority
of the UI thread's queues, so the compositor's tasks run before anything waiting on the default
queue, and input events still share the queue with them in order.

Android's compositor has run on that queue all along (`CompositorImpl::InitializeVizLayerTreeFrameSink()`).
Chromium tries the same on the desktop only during startup, behind
`kPrioritizeCompositorTaskRunnerOnStartup`, off by default.

`--disable-features=ZeliumCompositorPriority` gives Chromium's queue back. The feature is declared
in `viz_process_transport_factory.h`, which only two files include.

### macOS

Until 2026-12-27 the change did nothing on macOS. A window there has a `ui::RecyclableCompositorMac`,
which asks `WindowResizeHelperMac` for its task runner and never calls `GetCompositorTaskRunner()`.
The helper wraps a runner of the UI thread, so that a window being resized can run the
compositor's tasks from inside AppKit, and Chromium gives it the default queue. So every window's
frames went through the queue that a loading page floods.

`BrowserMainLoop::PreCreateThreads()` now gives the helper the input queue, behind the same feature.
Viz's messages to the browser (`VizProcessTransportFactory`'s resize runner) and the metadata of the
pages' frames (`RenderFrameMetadataProvider`) take the helper's runner too and move with it. Chromium
has the frame metadata on the input queue on the other platforms already, and moves the whole helper
to another queue during startup with `kPrioritizeResizeTaskRunnerOnStartup`, off by default.

## What it costs

While the shell animates, the default queue gets the UI thread only between frames. A page that
loads during an animation sees its requests through the extension's proxy a few milliseconds later.
The traces below show no change in when the page finished loading. A compositor that had more work
per frame than the frame lasts would starve the default queue; a window that busy is janky either
way.

## Verified

On a desktop on 2026-12-18 (Ryzen 5 9600X, AMD GPU, its screen 180 Hz), in a sway session with
its output set to 180 Hz, on a copy of a long-used profile with Frosted glass and the transparent
window on. Each run restarted the browser, so the Work
workspace's GitHub tab came back unloaded, switched to it with a click on its dot, then to Space,
to Work again and back. Traces with `--trace-startup`, frames counted from `Display::DrawAndSwap`
on `VizCompositorThread` in the 300 ms after the click, the same build with and without the
feature, two runs each:

| | Frames | Longest gap | Page stopped loading |
| --- | --- | --- | --- |
| Feature off, unloaded tab | 10 and 14 | 89 and 71 ms | 467 and 329 ms |
| Feature on, unloaded tab | 17 and 19 | 28 and 24 ms | 378 and 382 ms |
| Either, loaded tab | 16 to 23 | 19 to 31 ms | |

With the feature on, the switch to the unloaded tab drew as many frames as a switch to a loaded
one. The headless sway output didn't draw faster than about 70 frames a second in any run, so the
gaps of 16 to 25 ms are its own. A recording at 60 frames a second showed the slide stop in the
middle with the feature off and run through with it on.

At 60 Hz and without the glass the stall was shorter (the longest gap 33 ms), as each frame of the
shell costs less and fewer of them are due.

Not checked: Windows, X11, a profile without extensions that use `webRequest`. The macOS part
compiles, but its effect has not been measured.
