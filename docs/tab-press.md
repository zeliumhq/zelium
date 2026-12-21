# Tab press

A tab row gets a little narrower while the left button is held on it and eases back when the button
goes up, after Zen's press (2026-12-10).

| | |
| --- | --- |
| Scale | 0.98 of the row's width, about its middle; the height stays. Measured in the screenshots: 486 px at rest, 476 px pressed |
| Time | 180 ms each way, ease out. A click shorter than that turns the row back from where it got to |
| What narrows | the whole row with its favicon, title and close button, in the vertical strip only; tiles of the Essentials grid and collapsed rows too (2% of those is under a pixel) |

How it is done (`chromium/chrome/browser/ui/views/tabs/zelium/tab_press.{h,cc}`, hooks in
`TabView` and `TabDragHandler`, patch `patches/zelium/tab-ux.patch`, the `tab-press` patch until
2026-12-14):

- The row's transform does it, animated by the compositor (`views::AnimationBuilder` on the
  row's layer), so nothing is laid out or painted anew while it runs. The row paints to a layer
  meanwhile, the one the tab strip's other animations share (`AcquireViewLayer()`, not opaque),
  held from the press until the row is its full width again. `TabView` rounds that layer's
  corners in the vertical strip.
- The first version set the transform from the UI thread each frame (`gfx::SlideAnimation`,
  `View::SetTransform()`). The text snapped from pixel to pixel while the row narrowed
  (2026-12-10). The cause: a layer whose transform changes outside an animation is painted anew
  at each scale it gets (`cc::PictureLayerImpl::ShouldAdjustRasterScale()`), and glyphs painted
  at 0.995, 0.99, 0.985 of their width land on whole pixels each time. A layer with a transform
  animation on the compositor keeps what was painted and is drawn narrower, between pixels. The
  same would happen once the animation ends with the button still down, so a held row keeps a
  second animation that goes from the narrow transform to the same one, for a minute
  (`kHoldDuration`); a row held longer is painted anew once, at the narrow size, which moves
  its glyphs by under a pixel.
- The release's animation gives the layer back when it ends and when something else takes
  the transform over, from a posted task: the animator is the caller, and the layer may go
  with the hold on it. Only the transform's animation is stopped then; the strip's other
  animations of the same layer go on.
- Only in the vertical strip, for the left button of a mouse: the horizontal strip's tabs overlap
  their neighbours and have no rounded layer. Nothing moves for a user who asked for no animations
  (`gfx::Animation::ShouldRenderRichAnimation()`).
- The press starts in `TabView::OnMousePressed()` once the press is known to be taken: the path
  that returns false gets no release. It ends in `OnMouseReleased()` and in `OnMouseCaptureLost()`,
  which `TabView` did not have.
- The row is its full width at once, without easing, where nothing tells it of a release:
  - when a drag starts (`TabDragHandler::StartedDragging()`, before the drag measures the rows):
    the drag moves a row with that same transform, and a drag of all the window's tabs runs a
    nested loop that takes the release;
  - when the row leaves its widget, as a tab that is pinned or grouped while the button is held
    does (`TabView::RemovedFromWidget()`), and when its tab closes (`ResetCollectionNode()`);
  - when the strip starts to slide between workspaces: the slide moves the row with its
    transform too ([workspaces](workspaces.md)). A press on a row while it slides does not
    narrow it (`IsWorkspaceRowSliding()`).
- The transform is about the row's middle, so it follows the row's width while the button is held
  (`OnViewBoundsChanged()`): the strip may expand under the pointer.
- A click on a parent's favicon, which folds its branch, and a click on the close button are not
  presses of the row.

Not there: a press by touch or by the keyboard, and the split tab as one row. Each half of a split
row narrows by itself; in a split tile of the Essentials grid only the favicons do, the tile's
fill being the split view's.

A review on 2026-12-10 found the need for the hooks at the drag's start and at the row's removal,
the shared layer and the vertical-only rule above.

The compositor's animation was verified under sway on 2026-12-10 with frames taken 16 ms
apart: the row's edge moves by parts of a pixel, the text is drawn narrower and a little soft
while the button is held, and is sharp at its full width after the release. A second review
found the aborted release, the posted task and the transform's animation alone being stopped.
Not verified: a press held for more than a minute, a press while the strip expands, a drag
started from a pressed row with the new animation.

## A press away from the tabs drops the selection

With several tabs selected (Ctrl+click, Shift+click), a press anywhere else in the window leaves
only the active tab selected: the strip's empty part, a workspace's header, the toolbar, the page.
This holds since 2026-12-13. Chromium keeps the selection until another tab is clicked.

`chromium/chrome/browser/ui/views/tabs/zelium/tab_selection_reset.{h,cc}`, set up with the
vertical strip in `SetUpVerticalTabStrip()`, is an event handler on the window's own aura window
before its targets, so it sees presses on the page too (macOS has no aura: a monitor of the
window's events sees them there). It finds the view under the press and leaves it alone when that
is in a tab, an Essential, a tab group's header or a split, which handle the selection
themselves. A press with Ctrl or Shift keeps the selection, since it builds one, and on macOS
also one with Command, which builds it there.
Menus and bubbles are windows of their own, so choosing "Close 3 tabs" in a tab's menu still acts
on all three.

Verified on 2026-12-13 on a headless screen: three tabs selected, then a click in the
strip's empty part, in the page, and on the workspace's header each left only the active one.
