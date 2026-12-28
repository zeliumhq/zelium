# Damage to the browser window

The compositor needs the old and new positions of a layer when its stacking
order changes. A later update to an unrelated view should leave both regions
alone. A static tab and a blinking caret in the powerbar are enough to check
this distinction.

## Reordering children

In `cc::Layer::ReorderChildren`, setting the subtree flag directly skipped
the request to push the child's general properties. The next property tree
build propagated the flag to descendants, including the surface of the page.
Those descendants pushed their properties and cleared their flags. The parent
could keep its flag, so the next build propagated it all over again. On a
static page, typing in the powerbar could damage the whole page on every
keystroke.

Patch `reorder-damage` uses `SetSubtreePropertyChanged()`. The normal push
clears the flag after the reorder. `LayerTest.ReorderChildren` starts with
the initial insertion committed so it can detect a missing push.
Keep the whole reorder dirty. A child removed and added back may have
been behind a blurred sibling in the previous frame. Its new position
doesn't describe the area where it contributed to that backdrop.

To check the window, trace `viz` with a static tab, the sidebar docked and
a fresh profile. Open the powerbar, wait for the opening animation and type
without changing the number of suggestions. Inspect `root_damage_rect` in
`DirectRenderer::DrawFrame ProcessForOverlays`. Compare its bounds to those
of the page and the card. Include the shadow in the card's extent. Repeat
without glass, then scroll the page and resize the window to check that the
larger regions still redraw. Damage describes the region that could change.
GPU time and presentation latency need separate measurements.

### Checking the graphics backend

On Linux or Windows, check the active adapter, compositing and rasterization
in `chrome://gpu`. Leave the default graphics flags in place. Record a single
window with `--trace-startup=viz,cc --trace-startup-format=json
--trace-startup-duration=20 --trace-startup-file=trace.json`. Keep other
windows closed since the trace can include draws from several displays.
Use a continuous interval of typing after the opening animation settles.
For example, to examine seconds 6 through 10 from the first draw, run

```sh
python3 scripts/shell_damage.py trace.json --start 6 --end 10
```

The script counts swaps by renderer and lists the most common damage
rectangles. Skia can submit GPU commands to a software implementation such
as SwiftShader. The script flags known software adapters when the trace
contains the renderer name. An empty name leaves the adapter unknown.
For timing comparisons use the same hardware, refresh rate, scale and
workload. During continuous motion, compare the median and 95th percentile
of the gaps between distinct `Display::FrameDisplayed` timestamps. Viz
records these from presentation feedback, which can be estimated by the
backend. Both timestamps of a gap must fall inside the selected interval.
These gaps include idle time. Use a sustained scroll or a slide for this
check. Pauses between keystrokes or caret blinks would dominate the result.

## Native windows

Patch `window-reorder` skips the Aura window ordering pass with fewer
than two native children. With one child the only possible operation,
`StackChildAtBottom`, would immediately return. This count is independent
of the number of tabs. A second native child still requires a traversal
to determine the stacking order.
