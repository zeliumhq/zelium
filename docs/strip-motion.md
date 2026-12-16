# Strip motion

Patch `tab-ux` (the `strip-motion` patch until 2026-12-14). The rows of the vertical tab strip move
as on a spring when a tab opens,
closes, changes its level or a branch folds: they are under way within a frame, fastest after 40 ms and
come to rest softly, without going past their place. The user asked for it on 2026-12-10 with a
recording of Sidebery closing and restoring a tab, and separately whether the animations could
be springs "as Apple does".

## What was there

`TabCollectionAnimatingLayoutManager::AnimationCoordinator` runs one `gfx::SlideAnimation` for
all the layouts of a strip, 200 ms with `gfx::Tween::EASE_IN_OUT` in the vertical strip (the
horizontal one sets `EASE_OUT`). Frame by frame in the VM, a row that had 32 DIP to go moved 1,
2 and 4 DIP in its first three frames: the slow start is what read as sluggish beside the
recording, where the row covers a quarter of its way in the first 33 ms.

## The spring

`AnimationCoordinator::SetSpring(duration)` makes the animation's time linear and maps it in
`AnimationProgressed()` through the step response of a critically damped spring,
`x = 1 - (1 + wt) e^-wt` (`SpringProgress()`), which is what Apple's springs without bounce are.
The time given ends at `wt = 7.5`, where less than half a percent of the way is left; the
result is divided by that so it ends at 1. `TabStripCollectionController` asks for it in the
vertical strip with 320 ms: 90 % of the way is done after 166 ms, the rest is the landing.

- Chromium has no spring: `gfx::Tween` is a list of fixed curves, and the compositor's keyframe
  curves are cubic Béziers, steps and `linear()` points. A tween type of its own would have
  meant `ui/gfx/animation/tween.h`, which most of the browser includes.
- No bounce. The rows are clipped by the strip and stacked against each other; a row that goes
  past its place shows a gap behind it or runs over its neighbour.
- It is the spring's shape, not a simulation: a layout that changes while the rows move starts
  from where they are (the coordinator's own re-baselining), not with the speed they had. In the
  strip the changes are single steps, and nothing follows the pointer.
- The opacity of a row that comes or goes follows the same progress, so a closed row is gone
  after about 60 ms and the rows below don't slide over its text.
- Reduced motion is as before: `gfx::Animation::RichAnimationDuration()` gives no time.

## Closing tabs in a row

A closing row takes no events and the rows below slide up by their bounds, but views updates the
hover only when the pointer moves. Chromium synthesizes one move when the closed row is removed,
at the end of the animation. Until then the row that had slid under a still pointer showed no
close button, and a click there made it the active tab instead of closing it. The user asked on
2026-12-13 to be able to close several tabs quickly, the next close button lighting up at once.

While a container has closing rows, each of its layouts calls `zelium::RefreshHoverAfterLayout()`,
which posts one task per window for after the layout pass. The task synthesizes a mouse move,
lays the window out, so the newly hovered row shows its close button, and synthesizes a second
move, which reaches that button and lights it up. It does nothing when the pointer is not on the
container. This holds for every strip that uses the coordinator, the horizontal one included.

Verified on 2026-12-13 on the container's virtual screen at scale 1.25, drawn on the CPU: four
clicks 200 ms apart on a close button closed two tabs and made two active before, and closed all
four after. The row that slid up showed its lit close button in the first shot after the click.
Clicks 150 ms apart still made one of four tabs active there. Not verified on a GPU.

## Rows of other workspaces

The rows of the workspaces out of sight stay in the container, not shown and with no height. Each
lies where the rows shown before it end, which leaves out the room of the column's header and line,
so it may lie between two rows of the column in sight, and it moves up with any row that closes
before it. `MoveClosingRowTarget()` took such a row as the row above a closing one: the closing row
then slid up with it, over the row above, while it shrank. The user saw it on 2026-12-16 in a
workspace with a tab of a later workspace after its own, closing a tab between two others with a
middle click ("вкладка налазит на верхнюю"). Rows that aren't shown at the start of the animation now count for nothing there.

## Verified

In the VM's sway, 1400x900, bursts of screenshots 16 ms apart: closing the first of four tabs,
the next row moved 2, 10, 4, 4, 3, 2, 2 DIP and then 1 DIP a frame to its place, and the closed
row was gone by the fourth frame; a child tab opened from a page pushed the rows below down
the same way and came in under its parent, indented.

Not verified: a real 120 or 144 Hz screen (the VM's is 60 Hz), folding a branch, dragging tabs,
tab groups, pinned tabs and Essentials (they use the same coordinator), the horizontal strip.
