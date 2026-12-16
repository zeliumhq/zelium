# Essentials

Zen-style Essentials for zelium: a grid of favicon tiles at the top of the vertical sidebar, tabs
that are always there, persist with a home URL, unload instead of closing, and later show in every
workspace. This is the architecture step; no code yet.

References:

- Chromium files: the pristine Helium 0.23.0.1 / Chromium 159 tree, `.src` at `da94048` (before
  `tree-tabs.patch`).
- Helium overlay files: `helium-linux/helium-chromium/chromium/chrome/browser/ui/tabs/helium_pins_*`
  and `.../views/tabs/common/helium_pinned_tab_container_view_vertical_layout.cc` (called "the grid
  layout" below). Helium patches: `helium-linux/helium-chromium/patches/helium/...`.
- Argon: `github.com/Act0r1/helium`, branch `ws`, `patches/helium-ws/workspaces-core.patch`
  (`argon-core:N`) and `workspaces-vertical-ui.patch` (`argon-ui:N`); N is a line in the patch file.
- Includer counts are direct `#include` lines under `chrome/` and `components/` in the buildbox
  tree.

Anything marked (inference) was reasoned from code, not run.

## 1. Helium pins already are most of Essentials

Helium's "persistent pins" landed on 2026-11-18 (commits `43e86468` share pins between windows,
`e726bcc4` hibernate instead of close, `74bf3f79` grid layout, `2a83af3f` drag to pin) and are on
by default (`helium.browser.persistent_pins`, registered `true` in
`core/pins/persistent-pins-pref.patch`).

| Capability | Where |
| --- | --- |
| Profile-wide pin list `{id, url, split, split_visual_data}` in pref `pinned_tabs` | `helium_pins_list.h:21-28`, `helium_pins_list.cc:39-101`; saved and committed on every change, `helium_pins_service.cc:579-588` |
| Every normal window has its own copy of every pin; missing copies are added hibernated (`chrome::AddDeferredTab`) with a title from history | `Reconcile`, `helium_pins_service.cc:899-1043`; `InsertHibernatedPin`, `:1203-1227` |
| Per-tab state (pin id, pinned URL, `return_on_activation`) kept on the tab, so it survives discards | `HeliumPinsTabController`, `helium_pins_tab_controller.h:30-105` |
| Session persistence: extra data `helium.pinned_tab_id/_url/_return`, re-emitted when the session file is rebuilt, stashed on restore | `helium_pins_tab_controller.cc:34-36, 237-264`; hooks in `core/pins/pin-state.patch` (`BuildCommandsForTab`, `CreateRestoredTab`, `GetExtraDataForTab`) |
| Close = hibernate: user closes of pins go through `HandleUserClosingTabs`, which respects beforeunload and DevTools, then discards through the performance manager | `helium_pins_util.cc:200-233, 331-388, 188-194`; wired in `tab_strip_model.cc:1467, 1529, 3967` and `browser_tab_strip_model_delegate.cc:492-493` (`core/pins/hibernate-on-close.patch`) |
| The tab that replaces a closed one is never a hibernated pin (no accidental loads) | `FindReplacementTab`, `helium_pins_util.cc:94-118`; `tab_strip_model.cc:6560` |
| "Hibernated" = discarded or restored-but-not-loaded; such favicons are drawn at 50 % opacity in grayscale | `helium_pins_util.cc:282-284`; `tab_data.cc:59-61`, `tab_icon.cc:55-56, 66-92` (`ui/tab-icon.patch`) |
| Home URL: activating a hibernated pin returns it to its pinned URL; a pin taken while redirecting follows the first commit | `helium_pins_tab_controller.cc:158-189`, `helium_pins_navigation_throttle.cc:73-93` |
| Context menu "Return to pinned URL" / "Use current URL as pinned URL" (single pin or its split) | `tab_menu_model.cc:539-552`, `helium_pins_util.cc:435-487` |
| Cross-origin HTTP(S) navigations with a user gesture leave the pin in a new foreground tab; same-origin ones stay | `helium_pins_navigation_throttle.cc:45-61, 114-146`; omnibox: `core/pins/open-links-outside.patch` |
| Drag into / out of the pinned area pins / unpins; reorders sync to all windows; cross-window drag rules | `tab_drag_handler.cc:358-366` (`ui/drag-to-pin.patch`); `helium_pins_service.cc:349-363, 644-701, 767-797` |
| Pinned splits, kept as split in the pin list and in every window | `helium_pins_service.cc:1045-1143` |
| Incognito and guest get their own in-memory pin list | `core/pins/pin-sync.patch` (`PinnedTabServiceFactory`) |

Vertical UI today:

- The pinned container is already a grid. Helium replaced upstream's vertical pinned layout with the
  grid layout (`ui/pins-ui.patch` swaps the `.cc` in `views/tabs/common/BUILD.gn`): uniform slot
  width of at least 42 DIP (`pinned_tab_container_view.h:61-64`), as many slots per row as fit, rows
  balanced so the last row isn't short (`:97-133`), splits take two slots (`:75-78`), one tile per
  row when the strip is collapsed (`:102-104`).
- Tile height is `kVerticalTabPinnedHeight`, which `ui/layout/vertical.patch` sets to
  `kVerticalTabMinWidth` (30 compact, 32 spacious). At the default strip width (200/220,
  `vertical.patch`, `GetVerticalTabStripDefaultUncollapsedWidth`) this gives 4 tiles of 44x30
  (compact) per row, growing to 8 per row at the 400 DIP maximum (computed from `:97-111` and the
  insets in `pins-ui.patch`).
- A pinned `TabView` shows only its centred favicon: no title, no close button
  (`tab_view_vertical_layout.cc:53-55, 64-65, 148-152, 173-176`). An audio or recording alert
  replaces the favicon (`:166-171`). Attention and loading are drawn by `TabIcon`.
- Inactive tiles have no fill of their own (`vertical_tab_style_views.cc:187-211`,
  `tab_view.cc:1334-1342`); the whole grid is outlined by the container instead
  (`pinned_tab_container_view.cc:83-92`).

### Gap to the target

| Target | Helium today | Gap |
| --- | --- | --- |
| 3-4 tiles per row | 4 at default width, up to 8 when wider; rows rebalance when a pin is added | cap columns, fixed columns |
| Squarish tiles | 44x30 slabs | taller tiles when expanded |
| Distinct active / loaded / unloaded / audio / attention | active fill, dimmed unloaded, attention dot; audio hides the favicon; idle tiles have no fill | idle tile fill, audio as a badge |
| Persist, home URL, click loads, close unloads, reset, drag in/out/reorder | all there | reset is menu-only; no "navigated away" state |
| Above regular pinned tabs, in every workspace | every pin is a tile; no workspaces | category per pin (M3) |

### Recommendation: Essentials are Helium pins

Build Essentials on Helium's persistent pins, not beside them:

- An Essential has to be a pinned tab (pinned block at the start of the strip, its own scroll view,
  outside our tree, no close button), and in a normal window every pinned tab is owned by
  `HeliumPinsService`: `Reconcile` matches unknown pinned tabs to pins by URL or makes them new
  pins, re-adds missing copies, and forces the pin-list order (`helium_pins_service.cc:913-1035`).
  A second model would fight it.
- Helium already maintains the hard parts in about 3,000 lines of overlay code (`helium_pins_*`)
  and 1,000 lines of pins patches: window sync, hibernation with beforeunload and DevTools,
  restore, splits, cross-window drags, history titles. It keeps changing them (23 commits touched
  the pins code since 2026-09-01), so a copy would mean re-chasing them.
- What is left is mostly visual, plus one category field once workspaces exist.

Consequences we accept: Essentials share Helium's choices (cross-origin links leave the Essential,
pins are profile-wide). With Helium's "Keep pinned tabs across windows and sessions" turned off,
tiles are plain per-window pinned tabs without home URL or hibernation. "Essential" in code means
`helium_pins::IsPersistentPin(tab)` in the vertical strip.

## 2. Argon

Argon's Essentials predate Helium's pins: its last port is to Chromium 156 (2026-10-22), a month
before persistent pins landed, and its patches never mention `helium_pins`.

How it works:

- `WorkspaceController` (one per window) maps each tab to a workspace id; Essentials are pinned
  tabs with the id `"essentials"` (`argon-core:900, 1183-1190`). Pinned tabs default to Essentials
  (`GetWorkspaceIdOf`, `argon-core:1501-1508`); "Add to Essentials" retags and pins
  (`argon-core:528-534, 1341-1347`).
- Pinned tabs of a workspace are shown as rows below the tiles (`IsWorkspacePinned`,
  `IsPinnedTile`, `argon-core:1187-1190, 1731-1735`); `TabView` and `SplitTabView` take their tile
  style from `IsPinnedTile` instead of `IsPinned` (`argon-ui:1235, 1423`).
- `ArrangeTabs` keeps the pinned block ordered Essentials first, then workspaces
  (`argon-core:1579-1625`). Tags are saved as tab extra data `helium_workspace_id`
  (`argon-core:355, 1627-1652`); workspaces themselves are window extra data.
- The pinned container lays out tiles, the workspace header, and collapsible rows between two
  bands (`PinnedTabsBandView`, `argon-ui:638-760, 944-1110`); `TabStripView` hides other
  workspaces' tabs with `SetVisible` (`argon-ui:1324-1345`).
- Context menu `CommandToggleEssential` through new `TabStripModelDelegate` virtuals
  (`argon-core:234-248, 448-453, 775-786, 2574`).

Worth porting (M3, with workspaces): the `IsPinnedTile` predicate for the tile/row style, the
tiles-then-rows container layout with the collapse band, and its unit-test cases
(`EssentialsAreSharedAndComeFirst`, `argon-core:2086-2130`).

Avoid:

- The per-window `"essentials"` tag. Helium copies every pin into every window, and a copy has no
  tag, so `GetWorkspaceIdOf` makes it an Essential: a workspace pin in one window comes back as an
  Essential in the others (inference). The category belongs in the pin list (section 3).
- `ArrangeTabs` moving pinned tabs: `Reconcile` also orders them, and each move feeds back through
  `ReorderPins` (`helium_pins_service.cc:349-363`) (inference: converges, with redundant moves).
- New `TabStripModelDelegate` virtuals: `tab_strip_model_delegate.h` has 36 direct includers and
  reaches about 500 TUs through `browser_commands.h` (tree-tabs doc). Call zelium helpers directly,
  as Helium does with `helium_pins::CanReturnToPinnedUrl` in `tab_strip_model.cc:3164`.
- A new `TabContextMenuCommand` value: `tab_context_menu_command.h` is included by
  `tab_strip_model.h` (2003 includers). Batch it with tree-tab and workspace commands.
- Copying its view code: it targets 156's single-file `PinnedTabContainerView` layout, which 159
  split into `pinned_tab_container_view_vertical_layout.*` and Helium then replaced; `TabMenuModel`
  also changed from `Build(int)` to `Build(tabs::TabHandle ...)`. Port the ideas, not the hunks.

## 3. Data model and persistence

M1 and M2 add no persisted state. An Essential is a persistent pin; its home URL is `Pin::url`,
mirrored as `HeliumPinsTabController::pinned_url()`. Restarts, window sync and incognito work as
they do for pins today.

M3 (workspaces) adds one field to the pin list entry:

| Field | Pref key | Meaning |
| --- | --- | --- |
| `Pin::workspace` | `"workspace"` in each `pinned_tabs` entry | empty or absent: Essential, shown in every workspace; otherwise the pinned tab of that workspace, a row |

- Backward compatible: lists saved by Helium have no key, so every existing pin becomes an
  Essential. `FromPref`/`ToPref` (`helium_pins_list.cc:39-101`) read and write it.
- No new session key: the session already stores the pin id, and the category is looked up in the
  pin list by id. That also fixes Argon's lost-tag problem across windows.
- This assumes profile-wide workspace ids (every window knows every workspace), which the
  workspaces design must decide. With Argon's per-window workspaces, workspace pins could not be
  Helium pins and would need a "window-local pin" mode in `HeliumPinsService`, a much larger change.
- Order: keep Essentials as a prefix of the pin list (a stable partition after `ReorderPins` and
  `InsertNewPin`), so strip indices (Ctrl+1..8, drag targets) match the grid (inference: the view
  could separate them anyway, but indices would not).
- Visibility: Essentials are never hidden by a workspace; Argon's `IsTabVisible` already returns
  true for them (`argon-core:1383-1391`).

With tree tabs:

- Pinned tabs are never in the tree (`tab_tree_model.cc:169-171, 645-647`), so Essentials need
  nothing from it.
- A link opened from an Essential gets no parent (`tab_tree_model.cc:190-192`) and becomes a root;
  so do Helium's "leave the pin" tabs, which are opened as `kNewForegroundTab`.
- Removing an Essential unpins the tab; the tree schedules normalization
  (`tab_tree_model.cc:362-365`) and the tab becomes a root where it lands (inference).

## 4. View layer

No widely included header changes in M1. New code goes into
`chromium/chrome/browser/ui/views/tabs/essentials/essentials_tile.{h,cc}` (namespace `zelium`),
included only by the hooked `.cc` files.

| Need | Hook | Size |
| --- | --- | --- |
| Column cap, fixed columns, tile height for `GetMinimumSize` | the grid layout: `:45` (row height), `:84-90` (slot width), `:97-133` (columns) call `zelium::GetEssentialsGrid(collapse_state, row_width)` | ~8 lines |
| Taller tiles when expanded, square when collapsed | `tab_view_vertical_layout.cc:53-55`: pinned height from `zelium::GetEssentialTileHeight(TabView().collapsed_)` | ~3 |
| Audio/recording as a corner badge, favicon kept | `tab_view_vertical_layout.cc:64-65, 166-171`: for expanded pinned tiles keep the icon and place `alert_indicator_` at `zelium::GetEssentialBadgeBounds()` | ~8 |
| Idle tile fill under the normal active/hover painting | `TabView::OnPaint` (`tab_view.cc:893`): `zelium::PaintEssentialTileBackground(*this, canvas)` before `tab_styling()->PaintTab` | ~3 |
| "Away from home" dot (M2) | the existing tree-tabs call in `TabView::PaintChildren` (`tab_view.cc:880`), generalized to `zelium::PaintTabDecorations` | 0 new hook lines |
| No outline around the grid | `pinned_tab_container_view.cc:83-92`: an empty border with the same insets, so drag clamping and the collapsed padding in `tab_strip_view_layout.cc` keep working | ~3 |
| Drag in, out, reorder; link drops | nothing: `drag-to-pin.patch`, the squash drag layout and Helium's row-aware `GetLinkDropIndexForExpanded` already handle a grid | 0 |

Grid behaviour I would ship: fixed columns, `min(4, what fits at 42 DIP)`; fewer Essentials than
columns stretch to fill one row; more start a new row left-aligned. This deliberately drops
Helium's row balancing: with balancing, adding a fifth Essential turns 4 into 3+2 and moves every
tile, which breaks muscle memory, the main point of Essentials. Tiles 40 DIP tall (44 spacious)
when expanded, square `kVerticalTabMinWidth` when collapsed; favicon stays 16 DIP (most favicons are
16/32 px bitmaps; 20 DIP blurs them).

| State | Look | Source |
| --- | --- | --- |
| Unloaded | idle fill, favicon 50 % grayscale | existing dimming, `tab_data.cc:59-61` |
| Loaded, inactive | idle fill, full-colour favicon | new fill |
| Hover / selected | Chromium's hover and selection fill on top | `vertical_tab_style_views.cc:131-145` |
| Active | active-tab fill | existing |
| Audio, muted, recording | favicon plus a 12-14 DIP badge in the top-right corner, click toggles mute | moved `AlertIndicatorButton` |
| Attention, blocked, loading, crashed | `TabIcon` dot, throbber ring, sad favicon | existing |
| Away from home URL (M2) | small dot at the bottom centre | new decoration |

Colours: existing ids at reduced alpha (for example the inactive-hover tab colour); no new ids in
`chrome_color_id.h` (314 includers). The glass path (`ShouldUseNativeFrameMaterials`,
`vertical_tab_style_views.cc:78-84, 187-195`) paints no inactive fill, so the idle fill is painted
by our helper in both paths and has to be checked on glass.

Headers deliberately untouched: `tab_view.h` (38 includers), `pinned_tab_container_view.h` (17;
`kUncollapsedTabMinWidth` stays, our minimum lives in our header), `layout_constants.h` (193),
`chrome_color_id.h` (314), `chrome/grit/generated_resources.h` (1464, new strings), and
`tab_strip_model.h` (2003).

## 5. Interaction

| Action | Behaviour | Status |
| --- | --- | --- |
| Click an unloaded Essential | activates and loads it; after a hibernation it loads the home URL | exists (`helium_pins_tab_controller.cc:158-189`) |
| Click a loaded one | activates | exists |
| Middle-click, Ctrl+W | hibernates; the most recently used loaded tab takes its place, a New Tab if none | exists (`tab_view.cc:732` → delegate `CloseTab` → `CloseWebContents(CLOSE_USER_GESTURE)` → `HandleUserClosingTabs`; Ctrl+W: `browser_commands.cc` hunk in `hibernate-on-close.patch`) |
| Close button | none on tiles | exists (`tab_view_vertical_layout.cc:173-176`) |
| Unload without switching | the Essential's context menu "Unload" | exists; Helium's "Hibernate" left the menu of normal tabs on 2026-12-16 (`docs/menus.md`, "A tab's menu") |
| Reset to home URL | context menu "Return to pinned URL"; M2 adds a hover reset button on "away" tiles, hit-tested in the existing zelium `TabView` mouse hooks | menu exists |
| Make the current page the home URL | context menu "Use current URL as pinned URL" | exists |
| Navigate away | cross-origin with a gesture: new foreground tab (a tree root); same-origin: stays, tile shows "away" (M2) | throttle exists |
| Add / remove | drag into / out of the grid; context menu Pin / Unpin; dropping a link on the grid adds one | exists; M2 relabels to "Add to Essentials" / "Remove from Essentials" in the vertical strip, batched with other strings |
| Reorder | drag inside the grid, synced to all windows | exists |
| Drag to another window | onto its grid: moves; elsewhere: becomes a normal tab and the Essential is removed everywhere | exists (`helium_pins_service.cc:644-701`) |
| Duplicate | today makes a second pinned tab, i.e. a new Essential (`browser_commands.cc:412-420`); M2: a normal tab | change |
| Keyboard | Ctrl+1..8 address strip indices, Essentials first (inference) | exists |

## 6. Plan

**M1, tiles (visual only, no model change).** Fixed-column grid capped at 4, taller tiles, idle
fill, audio badge, no grid outline. Useful on its own: the sidebar gets Essentials-looking tiles on
top of the pins that already persist and hibernate.

**M2, Essentials behaviour.** "Away" dot and hover reset button, duplicates as normal tabs, repaint
when a home URL changes (`HeliumPinsTabController::SetPinnedUrl` only persists today), strings and
menu labels batched with tree-tab context menu commands.

**M3, with workspaces.** `Pin::workspace`, Essentials prefix order, `IsPinnedTile` for
`TabView::pinned_` (`tab_view.cc:1219`) and `SplitTabView`, tiles-then-rows container layout and
collapse band ported from Argon, Argon's tests.

| File | Milestone | Change | Lines |
| --- | --- | --- | --- |
| `chromium/.../views/tabs/essentials/essentials_tile.{h,cc}` | M1 | new: grid metrics, tile height, fill, badge bounds, decorations | ~50 + ~200 |
| grid layout (Helium overlay `.cc`) | M1 | metrics call, fixed columns | ~15 |
| `tab_view_vertical_layout.cc` | M1 | tile height, badge | ~11 |
| `tab_view.cc` | M1 | `OnPaint` fill | ~3 |
| `pinned_tab_container_view.cc` | M1 | border | ~3 |
| `views/tabs/common/BUILD.gn` | M1 | two sources | 2 |
| `chromium/.../tabs/essentials/essentials_util.{h,cc}` | M2 | `IsEssential`, `IsAwayFromHome`, `ResetToHome` | ~30 + ~90 |
| `tab_view.cc` (existing zelium hooks) | M2 | reset button hit test | ~6 |
| `browser_commands.cc` | M2 | duplicate unpinned | ~2 |
| `helium_pins_tab_controller.cc` (overlay) | M2 | invalidate the tab on home URL change | ~3 |
| `tab_menu_model.cc`, `generated_resources.grd` | M2 | labels, with the strings batch | ~10 |
| `helium_pins_list.{h,cc}` (overlay; 3 includers, reaching 5 TUs through `helium_pins_service.h`) | M3 | `workspace` field and key | ~15 |
| `helium_pins_service.cc` (overlay) | M3 | section on insert, prefix order | ~25 |
| `tab_view.cc`, `split_tab_view.cc` | M3 | `IsPinnedTile` | ~4 |
| grid layout | M3 | tiles then rows | ~120 |

M1 totals about 35 hook lines in five existing files.

### Risks and quilt hot spots

- Helium's pins are young and moving (23 commits since 2026-09-01; the grid layout is three weeks
  old). Our hooks in its overlay files must stay single calls; re-check the grid layout and
  `HeliumPinsService` on every Helium bump. Overlay files are plain copies in our tree
  (`mount.py:114` copies by default; regular files on the buildbox), so patching them is safe, and
  `sync_patches.py` reverses our patch before applying the new one.
- Shared files: `tab_view.cc` (5 Helium patches plus our tree hook), `tab_view_vertical_layout.cc`
  (`vertical.patch`, ungoogled's close-button flag), `tab_menu_model.cc` (6 Helium patches),
  `browser_commands.cc` (7), `pinned_tab_container_view.cc` (`pins-ui.patch`), the views
  `BUILD.gn` (3).
- Dropping row balancing reverses a deliberate Helium choice; if Helium reworks the grid, our
  column rule has to be re-applied.
- The pinned area is capped at half the strip height unless the unpinned tabs need less
  (`tab_strip_view_layout.cc:29-33`); with 44 DIP tiles that is about 3 rows of Essentials in a
  short window before the grid scrolls (inference).
- With the pin-sharing pref off, Essentials lose hibernation and home URL silently; consider hiding
  that toggle in zelium.
- Open questions: whether Ctrl+Tab (Helium's MRU cycling) should load hibernated Essentials; a cap
  on the number of Essentials; accessibility role/description for tiles.

## 7. M1 as built

M1 follows [essentials-behaviour.md](essentials-behaviour.md) ("Layout", "Tile states", "Limit and
overflow") and the Lumen variant of `design/essentials-mockup.html`. Where they differ from §4 and
§6, the spec wins: balanced rows of 3 to 5 columns instead of fixed columns capped at 4, 44 DIP
tiles in both densities, and the drag limit of 12.

### Files

| File | What |
| --- | --- |
| `chromium/chrome/browser/ui/views/tabs/essentials/essentials_grid.{h,cc}` | Grid metrics (columns, rows, height, gap, minimum height), the container's insets, its background (drop slot, full-grid outline, icon-only separator), drag refusal |
| `.../essentials/essentials_tile.{h,cc}` | Tile height and radius, the favicon layout, Lumen fills, dark-favicon plate, active glow, attention dot, equaliser and alert glyphs, Up/Down focus, unread-count parsing |
| `.../essentials/essentials_tab_icon.{h,cc}` | The favicon treatment that `TabIcon` reads: hibernated opacity and saturation, attention indicator off. In the `tab` target, because `TabIcon` can't see `common` |
| `.../essentials/essentials_grid_unittest.cc` | Every integer sidebar width of the spec's width table, breakpoints, squeezed widths, balancing, splits, height, gap, unread counts |

### Hooks

Patch `patches/zelium/essentials.patch` (the `essentials-tiles` patch until 2026-12-14), stacked on
`tree-tabs.patch`.

| File | Hook | Lines |
| --- | --- | --- |
| `tabs/common/helium_pinned_tab_container_view_vertical_layout.cc` | gap from `GetEssentialsGridGap` instead of `kTabPadding`; Helium's row balancing replaced by `GetEssentialsColumns`; drop slots recorded and passed to `OnEssentialsGridLaidOut`; minimum height from `GetEssentialsGridMinimumHeight` | +29 / -36 |
| `tabs/common/tab_view.cc` | `OnPaint` → `PaintEssentialTile`; `PaintChildren` → `PaintEssentialTileBadges`; `OnKeyPressed` → `HandleEssentialTileKey`; `UpdateEssentialTile` from `UpdateTabData`, `UpdateColors` (hover) and `OnCollapseStateChanged`; `GetCornerRadius` | +23 / -1 |
| `tabs/common/tab_view_vertical_layout.cc` | pinned height from `GetEssentialTileHeight`; `LayOutEssentialTile` before returning | +9 / -3 |
| `frame/base_tab_strip_region_view.cc` | `GetTabDragTarget` asks `AcceptEssentialsDrag` before using the pinned container | +8 / -2 |
| `tabs/tab/tab_icon.cc` | attention indicator off and favicon flags from `GetEssentialIconFlags` | +7 / -2 |
| `tabs/common/vertical_tab_style_views.cc` | `GetCornerRadius` | +5 / -1 |
| `tabs/common/split_tab_view.cc` | `OnPaint` → `PaintEssentialSplitTile` | +4 / -1 |
| `tabs/common/pinned_tab_container_view.cc` | `InstallEssentialsGrid` after Helium's border | +3 |
| `tabs/common/tab_strip_view_layout.cc` | the container's insets go into the side padding while expanded too; the padding below it from `GetEssentialsBottomPadding` | +9 / -3 |
| `tabs/common/BUILD.gn`, `tabs/tab/BUILD.gn` | sources and the test | +5, +2 |

No header outside `essentials/` changed. `essentials_grid.cc` includes
`chrome/browser/ui/essentials/essentials_constants.h` for `kMaxEssentials`; that header is not in any
gn target yet, which `gn check` accepts. When the behaviour milestone adds a target for it, add it to
the deps of `//chrome/browser/ui/views/tabs/common:impl`.

### Layout

- Columns: `clamp(floor((inner + 8) / 56), 3, 5)`, then `rows = ceil(n / columns)` and
  `columns = ceil(n / rows)`; splits take two cells and never break across rows. Below three
  24 DIP columns, which only happens while the strip animates its width, fewer columns fit.
- The grid container has 6 DIP insets on all sides, and the tab strip moves it into its side
  padding by as much, so tiles line up with the tab rows. The spec's `inner = W − 16` holds for the
  spacious density (8 DIP padding); compact (6 DIP) has 4 DIP more, so its breakpoints come 4 DIP
  earlier. Tiles to tabs is 8 DIP while expanded (`kEssentialsTabsGap`): the 6 DIP inset and
  2 DIP of padding below the container, where Helium has 6.
- The expanded grid never scrolls: its minimum height is all of its rows, which overrides Helium's
  cap at half the strip.
- The icon-only strip keeps Helium's single column of square pins, 2 DIP apart, its radius and its
  indicators (alert in place of the favicon, `TabIcon`'s attention dot), with the Lumen fills and a
  1 DIP separator under the column instead of Helium's outline.

### Painting

- Fills: hibernated (`TabData::should_dim_favicon`) is a well with a 1 DIP inset hairline and a wash
  on hover; loaded is a plate with a 1 DIP edge (light) or a top highlight (dark); active and
  selected use the tab style's own `PaintTab`, so the card is exactly the active tab row's, plus a
  glow tinted from the favicon's average saturated colour. Dark/light comes from the tab foreground.
- A hibernated favicon is 70% opaque (75% on hover) and 60% saturated, replacing Chromium's
  discard fade. A dark monochrome favicon gets a 20 DIP light plate in dark themes; the favicon
  analysis is cached per favicon and theme.
- Badges: attention dot (accent, 3 DIP radius, 6 DIP inset, hidden while active), equaliser (66 ms
  timer, static under reduced motion), other alerts with `tabs::GetAlertIcon` at 10 DIP. Glic and
  AI Mode keep their underline and get no glyph.
- Drag: the cells of dragged tiles show the dashed accent slot. Dragging tabs over a grid that
  would then hold more than 12 is refused: the grid draws the dashed outline in
  `kColorAlertHighSeverity`, and the tabs stay in the tab list, at its top while the pointer is over
  the grid. Reordering and moving an Essential out and back in are always allowed.
- Keyboard: Up and Down move focus to the nearest tile in the row above or below.

### Known gaps

- No "Essentials are full · 12 of 12" line under the outline: it needs a string (strings batch).
- The favicon stays 16 DIP, not the mockup's 20 DIP: 16/32 px bitmaps blur at 20; sharp 20 DIP
  icons need `LargeIconService`.
- Expanded tiles hide `AlertIndicatorButton`, so a click on the audio glyph doesn't mute; the
  context menu still does. The icon-only strip keeps Helium's alert indicator button as it is.
- Painting is clipped to the tile, so there is no outside shadow on the light plate (the mockup's
  0.5 DIP ring and drop shadow are an inside 1 DIP edge here) and the focus ring is inside the tile,
  not 1 DIP outside it.
- No pressed state: mouse-down selects the tile, which shows the card at once.
- Split tiles share one fill: no glow and no dark-favicon plate per half.
- Link drops onto a full grid are not refused yet (they go through `GetLinkDropIndex`, not drag
  targets); the limit in the model belongs to the behaviour milestone.
- The refusal outline goes away when the pointer leaves the grid, or within 100 ms of the drag
  ending, which nothing reports to the grid.
- The drag limit also applies with persistent pins turned off, where pins aren't Essentials.
- Glass frames (`ShouldUseNativeFrameMaterials`): the well and plate alphas were tuned on opaque
  backgrounds and need a look on glass.
- Accessibility: no grid role and no Essentials-specific names yet (strings batch).
