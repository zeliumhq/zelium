# Surface sync

Switching to a tab that isn't loaded used to stall the whole window: the workspace slide, the tab
strip's spring and every other animation of Chromium's UI and zelium's sidebar stopped for a
moment and then jumped. The user asked for it to be fixed with as small a patch as possible on
2026-12-17: "во время переключения на незагруженную вкладку (например, во время переключения
воркспейса) лагает очень сильно анимация нативной юишки хромиума и нашего shell поверх".

Patch `surface-sync`, one line in `components/viz/common/switches.cc`.

## What happened

The browser's compositor draws the page as a surface of the renderer's, and when it shows a new
surface it can ask viz to hold its own frame until the renderer's frame for that surface arrives,
so the page and the UI around it change in the same frame. `DelegatedFrameHost::WasShown()` asks
for that with the default deadline, `viz::kDefaultActivationDeadlineInFrames`, four frames. Until
the renderer draws or the deadline passes, viz shows no new frame of the browser at all.

A tab that isn't loaded has no renderer yet, so nothing can arrive in time and the window waits
the whole deadline. Its page then commits, the view embeds a surface of the new page, and the
window waits again for the page's first frame.

A trace of a workspace switch to a session-restored Hacker News tab on the desktop's GPU, from
the key press:

| | Frames in the first 140 ms | Longest gap between frames |
| --- | --- | --- |
| Before | 3 | 80 ms, then 39 ms |
| `--deadline-to-synchronize-surfaces=0` | 9 | 21 ms |

The 80 ms ends in viz's `Surface deadline passed`, the 39 ms in the page's first frame after its
commit. The browser's main thread was busy for 10 ms of it. The slide's spring does most of its
travel in that first stretch, so the column jumped across instead of sliding.

## The change

`GetDeadlineToSynchronizeSurfaces()` returns 0 instead of 4 when `--deadline-to-synchronize-surfaces`
is not given, so viz never holds a frame for a surface that hasn't arrived. It shows the newest
frame it has for that view instead: the tab's last frame, the old page during a navigation
(Chromium hands it to the new view), or the page's background where there is none. The switch
still sets any other deadline, `--deadline-to-synchronize-surfaces=4` gives Chromium's behaviour
back, and Chromium's own deadlines given in frames, such as the WebUI toolbar's, are untouched.

On Linux, Windows and macOS Chromium already doesn't wait on a resize
(`DelegatedFrameHostClient::GetResizeDeadlinePolicy()` returns 0) for the same reason.

A narrower fix would set a zero deadline only on the view of a tab that isn't loaded, through
`RenderWidgetHostView::SetForceSpecifiedDeadline()`, before the tab is shown. That has to happen
inside `BrowserView::OnActiveTabChanged()`, ahead of `SetWebContents()`, and has to follow the
view through the navigation and clear the deadline after the first frame. It also leaves the shorter
waits of loaded tabs, whose renderer needs a frame or two to draw again after being hidden. The
one line covers both.

## What it costs

Where viz waited before and the page then drew within the deadline, the window now shows the
fallback for those frames. For a tab shown recently that is the same picture. For a tab whose
saved frame was evicted (Chromium keeps a few) it is the page's background for a frame or two,
which it also was before whenever the renderer took longer than four frames. Cross-site iframes
inside a page can likewise show empty for a frame when they appear or resize.

## Verified

On the desktop's GPU on 2026-12-17, with traces of a workspace switch to a session-restored tab
(`--trace-startup` with the `viz`, `cc` and `ui` categories). The table's rows come from the
installed build of main with and without the switch. The patched build without the switch, twice
in a row: no `Surface deadline passed`, a frame every 12 to 21 ms from the first frame after the
key press to the end of the slide. Screenshots taken in a burst while switching back and forth
between two loaded workspaces showed the new page in every frame of the slide, with no frame of
background between.

Not checked: Windows, X11, a tab whose saved frame was evicted, a dark theme.

A switch to an unloaded tab with a heavy page still stalled after this, for a reason of its own:
[`compositor-priority.md`](compositor-priority.md).
