# Tab strip layout cost

Opening, closing or hovering a tab slowed down with the number of tabs in the window, those of the
workspaces out of sight included. With 200 tabs in four workspaces every frame of a closing tab's
animation took about 9 ms of the browser's UI thread, where a frame at 180 Hz has 5.6 ms, and a
switch between workspaces held the thread for 35 ms at a time.

Patches `strip-layout` and `layer-reorder`, and `zelium_layer_reorder.{h,cc}` in
`chromium/ui/views/`.

## Row sizes

`TabCollectionAnimatingLayoutManager` keeps the layout its rows go to, worked out each time the
strip is invalidated. When it was asked for its preferred size it had that layout computed again,
because `LayoutManagerBase::GetPreferredSize()` keeps no answer for a bounded width. The region,
the strip and the scroll view ask several times in one pass, on every frame of an animation. Each
answer laid out the icon, title and buttons of every row to learn a height that is a constant.

- `TabCollectionAnimatingLayoutManager::GetPreferredSize()` answers from the target layout when the
  width is the one it was made for. While a drag runs it asks as before, since only then the
  available height changes the answer, and so does a tab group's own manager, whose target follows
  its parent's.
- `TabViewVerticalLayout::GetPreferredSize()` gives a row's size without laying out what is in it.
  `CalculateProposedLayout()` takes its size from the same `GetRowSize()`.

A state that changes a row's height has to invalidate the layout, as it already had to for the
rows to move.

## Layers of a workspace slide

The slide between workspaces gives each row of both columns a layer (workspaces.md). Every layer a
view gets or loses makes `View::ReorderLayers()` walk all the views inside the parent layer, so a
hundred rows walked two hundred rows and their children a hundred times, once as the slide started
and once as it ended. `views::ScopedLayerReorder` puts the ordering off to the end of its scope and
does it once. `WorkspaceStrip::UpdateSlideTransforms()` and `ReleaseSlidingRows()` hold one.

## Colors while painting

`Widget::GetColorProvider()` reads several prefs to find the window's colors. The Essentials' and
the tab tree's paint hooks run for every row and asked for it first, before they saw that the row is
no Essential or has no children. They look at the row first now. In the profiles of 20
tabs closing that took the look-up from 65 to 78 ms down to 29 to 36 ms, of 1.2 to 1.9 s in all.

## Verified

On a desktop on 2026-12-27 (Ryzen 5 9600X, AMD GPU, a headless screen set to 180 Hz at scale 1.25),
with traces of the development build before and after all three changes. Four workspaces of 50 tabs,
three runs each, medians of the browser's UI thread:

| | Busy | Layout | Longest task | Tasks over 5.6 ms |
| --- | --- | --- | --- | --- |
| 20 tabs open in the background | 2380 to 1515 ms | 936 to 292 ms | 13.5 to 11.9 ms | 210 to 27 |
| 20 tabs close | 2236 to 1410 ms | 1007 to 358 ms | 16.7 to 10.0 ms | 207 to 37 |
| 12 tabs open in front | 2017 to 1412 ms | 658 to 230 ms | 19.1 to 14.0 ms | 133 to 56 |
| 24 switches to tabs, some in other workspaces | 2201 to 1554 ms | 325 to 144 ms | 34.0 to 14.6 ms | 56 to 53 |
| 6 workspace switches | 800 to 597 ms | 82 to 43 ms | 35.5 to 12.1 ms | 18 to 18 |
| the pointer over the rows | 649 to 344 ms | 248 to 72 ms | 7.4 to 3.0 ms | 4 to 0 |

With 10 tabs the same steps took 9 to 26 % less of the thread. The sidebar's slide, resizing the
window, the powerbar and Ctrl+Tab stayed within the runs' spread.

Screenshots of both builds at rest, after tabs opened, closed and were dragged, with the rows
scrolled, the card floating and the tab tree on differ by no more than two runs of one build do. In
recordings of the workspace slide the rows of a column stay together from the first frame to the
last.

Not checked: tab groups and splits, Windows, macOS, the horizontal strip.
