# Tree tabs

Sidebery-style tree tabs on top of Chromium's native vertical tab strip. This is the design for
the first milestone; line numbers refer to the patched Chromium 159 tree (Helium 0.23.0.1) and will
drift.

## On and off

The tree is optional and off by default (since 2026-12-12). `zelium.tree_tabs` (`zelium::kTreeTabsPref`,
`chrome/browser/ui/tabs/zelium/tree_tabs_prefs.h`) is a boolean pref of the profile, false by
default, in `settings_private`'s list.

Off, the strip is a flat list as in Zen, but the tree is not thrown away: each window's
`TabTreeModel` keeps every tab's parent and fold, keeps them valid and saves them with the session,
and nothing shows them or acts on them. The public queries (`GetParent`, `GetDepth`,
`HasChildren`, `GetDescendantCount`, `IsCollapsed`, `IsHidden`, `IsDragged`) report a flat strip;
the model's own code works on the kept tree through private twins (`ParentOf`, `DepthOf`,
`CountDescendants`, `IsFolded`, `IsInFoldedBranch`).

- `PlaceNewTab` leaves the index and group to Chromium and Helium, so a link opens where Chromium
  puts it and Ctrl+T where Helium's next-to-active pref says. `OnTabInserted` makes the new tab a
  root.
- No indentation, guide lines, chevron or count badge: they all follow the queries, which see
  neither parents nor folds. Folding is refused (`SetCollapsed`), dragging moves single tabs
  (`AddBranchesToDrag` adds nothing and carries no tree to another window, no level from sideways
  travel), a right click on the close button closes the tab alone (`SetClosesWithBranch` is
  refused), closing a folded parent closes only it, and Chromium's openers are left alone, so
  Chromium picks the next active tab. Activating a tab inside a kept fold doesn't unfold it.
- A tab that closes or leaves for another window takes no branch along: its children move up to its
  parent (`OnTabRemoved`), so no tab keeps a parent that is gone. Its history entry keeps its
  parent, fold and children, so Ctrl+Shift+T, on or off, puts it back where it was in the tree and
  makes it their parent again while they are still right below it (`AdoptRestoredChildren`).
- Normalization keeps running, so the kept tree always holds the invariants below. A tab opened,
  moved, pinned or grouped meanwhile is marked (`Node::changed_while_off`), and the next pass fits
  it in where it stands: under its own parent if that is still above it, or under the parent of the
  tab below its branch if that one is deeper, so a tab landing inside a branch joins it instead of
  cutting it in two; with neither, at the top level. The children a moved tab left behind go to the
  closest of its old ancestors still above them, as if it had closed. Tabs nobody moved keep their
  parents, so a branch moved as a whole (a workspace's tabs rearranged, a tab group moved) stays
  intact. The pass doesn't unfold the active tab's branch and notifies nobody, as nothing shows.
- The session and history get the tree keys as when on (`GetExtraData`, `SaveToSession`), and a
  restored tab takes its stashed id, parent and fold back. So the tree survives a restart with the
  pref off, and no row is hidden then: hiding goes through `IsHidden`.

Turning it off or on goes through `TabTreeModel::OnEnabledChanged`, which keeps the tree. Turned
off, the views lay the strip out flat, and a folded branch's rows come back with the unfold
animation. Turned on, the tabs changed since the last pass are fitted in first, then the folded
branches holding the active or a selected tab unfold, so the tab the user is on never vanishes
under a fold, and the strip shows the tree again with its folds; rows of other folded branches
fold away with the fold animation. Off and on again without changing anything else gives the same
tree, parents and folds.

Before 2026-12-14 turning the tree off or on made every tab a root, unfolded, and the tree was not
saved while off. A session saved then simply has no tree keys, and its tabs come back as roots.

Seen on 2026-12-14, tree R > A > (A1 > A11, A2), B: with A folded, off showed all six
tabs flat, and a favicon click there folded nothing; on brought back A folded with its count and,
unfolded, every level. With A11 active (activated while off) inside the folds of A and A1 and B > B1
folded, on unfolded A and A1 and left B folded. Off: closing A1 lifted A11 to A, and Ctrl+Shift+T
made A1 its parent again; a link opened from A (Chromium put it right below A) came back as A's
child; B moved up into A's branch with Ctrl+Shift+PgUp came back as A's child and B1, left behind,
as R's. Folded, set off, closed and restored with `--restore-last-session`, the strip came back flat
with every tab shown, and on gave back the fold and the levels. Both exits were Normal.

## What the native vertical strip already gives us

- The view tree mirrors the `tabs::TabCollection` tree one to one (`RootTabCollectionNode`,
  `root_tab_collection_node.h`). Each row is a direct child of `UnpinnedTabContainerView`: a
  `TabView`, `SplitTabView` or `TabGroupView`; grouped rows are children of their `TabGroupView`.
- Rows are placed by `UnpinnedTabContainerViewVerticalLayout::CalculateProposedLayout` and, inside
  groups, by `TabGroupViewVerticalLayout`. The unpinned layout can already give a row zero height and
  hide it, driven by `UnpinnedTabContainerView::IsChildVisibleInContainer`.
- Both orientations share `TabStripView`; only the `*_vertical_layout.cc` files are vertical-only, so
  hooks placed there leave the horizontal strip alone.

## Model

The tree lives outside `TabStripModel`: every tab has a parent pointer, and the strip order is
always the depth-first order of the tree (a subtree is a contiguous index range).

The alternative, nested `TREE` tab collections like Stedding's folders, was rejected:

- `TabStripModel` CHECKs against re-entrant mutation (`ReentrancyCheck`). With nested collections,
  closing a node's head or inserting a child has to restructure collections inside the model; with
  parent pointers it is bookkeeping in an observer.
- Ordinary paths would land inside a node and hit CHECKs: `DetermineInsertionIndex` returns
  `active_index() + 1` for foreground links, and `ToDirectIndex`, `FindMovePositionRecursive` and
  `GetInsertionDetails` refuse interior indices. Splits already needed four contiguity helpers
  (`tab_strip_model.cc:6692-6780`); trees would need them at arbitrary depth.
- Cost: `tab_collection.h` is included through `tab_strip_model.h` (about 2000 direct includers),
  the node type enum is LINT-coupled to `tab_collection_node.h`, and about 20 files switch over it.
  Stedding's folder patch alone is about 1,900 lines in 50 files, without parent-is-a-tab semantics.

What parent pointers keep for free: extension tab indices (already depth-first), session order,
multi-tab drag of a contiguous subtree, and Argon's workspace reorder (a stable partition that keeps
a subtree contiguous). Nested collections would only buy unit drags and native nested views;
`TabCollectionAnimatingLayoutManager` already animates indentation and hiding.

Invariants, restored by a coalesced posted normalization pass (a stack walk over unpinned tabs):

- A child sits after its parent, inside the parent's contiguous subtree.
- Parent and child are in the same group; the walk resets at group boundaries.
- A split is one node; its two tabs share one record.
- Pinned tabs are never in the tree.

## Where the parent comes from

Chromium's opener (`TabModel::opener()`) is reliable only at the moment of insertion. It is
forgotten on typed navigation and on switching to an unrelated tab (`ForgetAllOpeners`), rewired on
close and discard (`FixOpeners`), and `kInserted` notifications carry no transition, so an observer
cannot tell a link child from Ctrl+T.

So the tree picks the parent and the index itself, in a placement hook called from
`TabStripModel::AddTab` (after Helium's next-to-active block, before the group clamp), where the
transition, the navigator's source tab and the active tab are all known:

- LINK without `ADD_FORCE_INDEX`: parent is the navigator's source tab, else the active tab; pinned
  parents are ignored. The child goes at the end of the parent's subtree.
- Ctrl+T with Helium's next-to-active pref: a sibling after the active tab's subtree.
- Everything else (duplicate, extensions, restored tabs without a live parent, links dropped on the
  strip, Alt+Enter): takes the parent of the row that follows it, which never breaks the invariant.

The tree then owns the relation; Chromium's opener is not used afterwards.

## Persistence

Session IDs change on restore, so each tab gets a stable `base::Token`. Per-tab session extra data:

| Key | Value |
| --- | --- |
| `zelium.tree_id` | this tab's token |
| `zelium.tree_parent` | parent's token, empty for a root |
| `zelium.tree_collapsed` | `"1"` or empty |

Mirrors Helium's persistent pins (`helium/core/pins/pin-state.patch`):

- Write-through with `SessionService::AddTabExtraData` when a parent or collapsed state changes.
  Compare the parent's token and the fold state before formatting the strings. A restored
  child keeps its pending parent token until the parent arrives. Resolving the same token
  to a live tab does not require another write.
- `SessionServiceBase::BuildCommandsForTab` re-emits extra data only for pinned tabs (Helium's hook,
  "Tab extra data is otherwise lost when commands are rebuilt"). Re-emit the tree keys for every tab
  there, or the tree disappears after the first rebuild of the session file. Argon's generic
  extra-data cache makes this hook redundant once ported.
- On restore, `CreateRestoredTab` (next to Helium's call in `browser_tabrestore.cc`) stashes the keys
  on the WebContents as `WebContentsUserData`; the tree consumes the stash on `kInserted`. Session
  restore, tab restore and Helium's lazily restored tabs all pass through there.
- Ctrl+Shift+T: add the keys in `BrowserLiveTabContext::GetExtraDataForTab`. `OnTabWillBeRemoved`
  runs before the historical tab is created, so children may be promoted there, but the closing
  tab's own record must survive until `kRemoved`.
- Restore inserts the selected tab first and applies splits last, so parent tokens resolve lazily
  (a child keeps a pending token until its parent appears) and normalization runs only after the
  window is rebuilt. The saved order is already depth-first, so nothing moves.
- A folded branch closes root first, one history entry per tab, all marked with
  `zelium.tree_closed_branch` (the root's token). The tabs below the root keep their parents'
  tokens for their entries, since those parents are already gone when they close. Ctrl+Shift+T
  restores the newest entry, then `BrowserLiveTabContext::AddRestoredTab` posts a task that
  restores the following entries of the same branch at their indices and activates the root, which
  comes back folded. Normalization is suspended until then: the first tab back is the deepest one,
  at the top level until its parents return, and must not re-parent the tabs around it.

## Views

| Need | Where |
| --- | --- |
| Indentation, folded rows hidden | `UnpinnedTabContainerViewVerticalLayout::CalculateProposedLayout` (x offset by depth, narrower width); `IsChildVisibleInContainer` returns false for folded rows; `GetMinimumSize` skips them |
| The same inside groups | `TabGroupViewVerticalLayout`; it currently adds height for invisible rows, so folded rows are skipped explicitly |
| Which tab a row is | `TabView::GetTabInterface()`; for a `SplitTabView`, the first tab among its collection's children (not `GetTabAtIndexRecursive`, which crashed while a split was being made or undone and the collection was briefly empty) |
| Guide lines | a `views::Background` on `UnpinnedTabContainerView` and each `TabGroupView`, painted in the indent gutter from the laid-out rows, so it follows animations and Argon's `SetVisible` |
| Child count, toggle | `TabView::PaintChildren` draws a count badge on a folded parent's favicon; `TabView::OnMousePressed` toggles on a favicon click. A real chevron view needs a `TabViewVerticalLayout` entry; later |
| Icon-only strip | no indentation or lines unless `GetTabStripCollapseState() == kExpanded`. The strip is never collapsed since patch `sidebar-hide` (part of `frame` since 2026-12-14), so this no longer happens |
| Invalidation | `TabTreeViewController`, created in the `TabStripView` constructor when vertical: observes the tree, invalidates layout and paint, keeps scroll-to-active working after auto-expand |

Activating a hidden tab (Ctrl+Tab, extensions, closing the active tab) expands its ancestors.

## Milestone 1

Tree from link openers, indentation, guide lines, collapse with a count badge, persistence.

Drags move branches (added after M1, `TabTreeModel::AddBranchesToDrag` and friends):

- Dragging a tab takes its whole branch along, folded rows included; after the drop only the tabs
  the user selected stay selected.
- The rest of the tree is not touched while the drag moves tabs around: normalization waits for the
  drop, so passing a branch on the way never re-parents it.
- The dragged branch takes the level of the tab above it (first child when the tab below is that
  tab's child), or its own level back at the place it came from. Moving the pointer sideways by a
  tree indent moves it a level in or out, between the level of the tab below it and a child of the
  tab above; a folded branch above stays closed. Escape puts the old parents back.
- Folding and unfolding animate: the rows below slide, the folded rows shrink and fade.
- Folding animates also when the active tab is inside the folded branch: the tree changes before
  its root is activated, so the activation's layout runs inside the fold animation.
- A row has the guide lines of the levels it is seen at: how far the layout has indented it so
  far (`TabTreeGuides`, from the row's x), not its depth in the tree. The tree changes at once
  and the rows follow over some frames, so by the tree's depth a line was gone before anything
  had moved: closing the head of a branch dropped the deepest line at once while its rows were
  still sliding left, and a closing row, which is no tab of the strip any more, lost the lines
  beside it while it was still shrinking (seen twice on 2026-12-10). A row between two levels
  has the line between them in part, so the line fades as the row moves over it. A closing row
  is put among the rows it is seen between and keeps its lines for as long as it has a height.
  A line is painted a row at a time, each piece down from where the one above ended.
  Frame by frame: the head of a three-level branch closed (the second line fades
  over the slide, the first stays whole beside the rows that keep it), the last row of a
  branch closed and a branch folded (the line's end follows the shrinking rows). Not tried:
  rows inside a tab group, the strip on the right, drags after this change.
- While tabs are dragged, the guide lines run into the empty slot where they will drop, at the
  level the drop gives them, and the whole line of their new parent is drawn stronger. The floating rows
  only carry the lines inside the dragged branch; nothing connects them to the tree.
- Drags into another window keep the branch's shape and folds and the user's selection: the drag
  session (process-wide, keyed by `TabHandle`) carries parents, folds and the selection across
  strips. In the new strip sideways travel counts from where the tabs arrived, and while the
  pointer keeps moving the way it came in, the level doesn't change, so a branch dragged in from
  the right isn't outdented on the way (for 300 ms, until it turns back).
- A branch that fills a tab group drags the group, header included.
- Escape during a strip drag releases the mouse capture the drag took (Chromium kept it until the
  button went up, so the next click went to the finished drag).
- Strip animations (fold, chevron, smooth wheel scrolling) step on compositor frames
  (`views::AnimationDelegateViews`), so they run at the display's refresh rate, not 60 Hz.

Behaviour (Sidebery's defaults; all of it becomes settings later):

- A link opened in a new tab becomes the last child of the tab it was opened from.
- With Helium's "new tabs next to the active tab", Ctrl+T opens a sibling after the active branch.
- Closing an expanded parent: its first child takes its place and adopts its siblings. Its history
  entry keeps its children (`zelium.tree_children`), so Ctrl+Shift+T makes it their parent again
  while they are still right below its place as that left them. Closing a collapsed parent closes
  the whole branch.
- The next active tab after a close is the closed tab's first child, else a sibling, else its
  parent: Chromium's own choice once its openers mirror the tree (synced in `OnTabWillBeRemoved`,
  before `FixOpeners` and `DetermineNewSelectedIndex` run).
- A duplicate becomes a sibling after its original's branch.
- Collapsing a branch that holds the active tab activates its root; activating a hidden tab expands
  its ancestors.
- The tree is at most 6 levels deep (`kTabTreeMaxDepth`). A link opened from a tab at the deepest
  level becomes its sibling, after the ones opened from it before; deeper trees from older
  sessions are lifted to that level. (Indentation alone stopping at 6 made deeper tabs look like
  siblings while a drag still took them along as a branch.)
- A click on a parent's favicon folds or unfolds its branch; hovering a parent shows a chevron there,
  and a collapsed parent shows the number of hidden tabs.
- A right click on a tab's close button (on release, over the button, like a left click) closes the
  tab with its branch, folded or not. The vertical strip's close buttons take the right button as
  a click, and `TabView::CloseButtonPressed` marks the tab `closes_with_branch` before closing it
  the usual way, so tab group, last tab and pin handling stay the same for it; its removal then
  works as for a folded root: the tabs below close after it, and Ctrl+Shift+T brings the whole
  branch back. (Closing from the button's mouse callback instead would run before
  `Button::OnMouseReleased`, on a button the close may already have deleted.) Pinned tabs, split
  rows and tabs without children close as usual. A close canceled on the beforeunload dialog, or
  refused by the strip, clears the mark and the closing marks of a folded branch
  (`TabTreeModel::OnCloseCanceled`, called from `UnloadController::BeforeUnloadFired` and
  `CancelWindowClose`). The closing marks only go into history entries
  (`GetHistoryExtraData`); the session gets the tab's live parent and empty marks.
- A branch closes in one go: the root's removal only queues its descendants, and the queue is
  flushed (`TabTreeModel::CloseBranches`) right after the close button's handler, or by a posted
  task when the root closed some other way. Normalization waits for the queue (it would lift and
  unfold the waiting tabs and save that first). The rows then animate out together: in the vertical
  strip the closing rows collapse onto the place of the row after them, so the rows below slide up
  against the shrinking stack instead of over it (`TabCollectionAnimatingLayoutManager` computes
  the closing targets along y too, as it does along x for the horizontal strip).

Files:

| File | Purpose |
| --- | --- |
| `chromium/chrome/browser/ui/tabs/tree/tab_tree_model.{h,cc}` | the tree: `TabStripModelObserver` keyed by `TabHandle`, placement, collapse, normalization, session extra data, a registry from `TabStripModel` to its tree |
| `chromium/chrome/browser/ui/views/tabs/tree/tab_tree_views.{h,cc}` | row indent and hiding, favicon chevron and count badge, the guide lines background, and a controller that relayouts the strip on changes |
| `patches/zelium/tree-tabs.patch` | hooks in 11 existing files, about 85 lines |

Hooks: `TabStripModel::AddTab` calls `TabTreeModel::PlaceNewTab` before the group clamp.
`BrowserTabStripModelDelegate` owns the tree and creates it in `WillAddWebContents`, which precedes
every insertion. Session code calls the tree like Helium's pins (`BuildCommandsForTab`,
`CreateRestoredTab`, `GetExtraDataForTab`). The vertical layouts and
`UnpinnedTabContainerView::IsChildVisibleInContainer` indent and hide rows. `TabView` paints the
favicon decorations and takes favicon clicks. `TabStripView` installs the view controller as an
owned class property, so no views header changes. The controller finds its tree through a creation
callback, because trees are created with the first tab, after the strip's views.

Headers deliberately not touched, to keep incremental rebuilds small: `tab_strip_model.h` (about 2000
direct includers), `tab_strip_model_delegate.h` (about 500 through `browser_commands.h`),
`browser_window_features.h` (401), `tab_features.h` (115), `chrome/common/pref_names.h`. The only
changed header is `browser_tab_strip_model_delegate.h` (4 includers). Context-menu commands need
`tab_context_menu_command.h` (a full rebuild), so they wait and land together with Argon's commands.

Known gaps:

- Duplicating a tab that isn't active: Chromium makes the active tab its opener, so the copy takes
  the level of the tab below it instead of becoming the original's sibling.
- The tabs below a root that closes with its branch close straight through `TabStripModel`, not
  through the browser's close checks: a saved group made only of the branch is deleted without
  asking, and a branch that fills the window closes the window. A cancel on the saved group or
  close-the-window dialogs leaves the root marked, and so does a canceled window close that
  Helium's persistent pins start for the last unpinned tab of the branch.
- Closing an active top-level root with its branch briefly activates its first child, which closes
  right after.
- A split in a branch that closes with its root comes back as two separate tabs, and the tabs
  below it may lose their parent.
- No unit tests yet; `unit_tests` is too big a target to build casually.

## Milestone 2 and later

- Context menu: close branch (now only a right click on the close button), fold all, new child
  tab.
- Argon workspaces: replace `IsTabHiddenByWorkspace` with one `IsTabHiddenInStrip` predicate
  (hidden by workspace or folded) at Argon's call sites (`ExtendSelectionTo`,
  `GetNextExpandedActiveTab`, `GetIndicesClosedByCommand`, `DetermineNewSelectedIndex`), treat a root
  and its descendants as one Argon unit, and keep normalization deferred so Argon's sequential moves
  are not repaired halfway. A child sent to another workspace becomes a root there.

## Risks

- Moves from outside the tree (`tabs.move`, `ShiftTabNext`, split creation, pin and unpin, dragging a
  parent into a group) promote children instead of moving the branch until each gets a hook.
- `InsertTabAtImpl` overrides the navigator's source with the active tab, so `window.open` from a
  background tab and an `openerTabId` set by an extension after creation are not captured in M1.
- Range selection includes folded tabs; Ctrl+Tab skipping them needs the shared hidden predicate.
  Accessibility needs hierarchical level and expanded state.
- Quilt conflicts: the `AddTab` hook region is also changed by Helium's
  `open-new-tabs-next-to-active-tab-option.patch`, `tab_view.cc` by three Helium patches, the
  vertical layouts by `vertical.patch`, and upstream renamed these layout files between 156 and 159.
  Every hook is kept to a single call into our files.
- Guide lines may need an explicit `SchedulePaint` during layout animations (not verified).
