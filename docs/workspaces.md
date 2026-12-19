# Workspaces

Patch `workspaces`, code in `chrome/browser/ui/tabs/workspaces/` (the model, the tab menu's items),
`chrome/browser/ui/views/tabs/workspaces/` (the strip, the workspace menu, the creation form) and
`chrome/browser/ui/views/frame/zelium/workspace_switcher.{h,cc}` (the dots and the plus).

Zen's spaces in the vertical strip. The user asked for them on 2026-12-12 with two screenshots of
Zen: the dots in the middle of the sidebar's foot ("вот такие точки снизу как в зене по центру и
справа плюсик для нового воркспейса") and a space with its name, pinned tabs, the line with
"Clear", "New Tab" and the tabs ("цель - полностью повторить этот лейаут"). Pinning, renaming
tabs, creating and editing workspaces were to follow Zen's flows; Ctrl+number switches; the
switch slides as in Zen, a touchpad drags it, and every animation was to be checked frame by frame.
Profiles per workspace are left out on purpose.

Zen's behaviour and sizes come from its source at `8236fd1` (2026-12-12): `ZenSpaceManager.mjs`,
`ZenSpace.mjs`, `ZenSpaceIcons.mjs`, `ZenSpaceCreation.mjs`, `ZenSpacesSwipe.mjs`,
`ZenPinnedTabManager.mjs`, `zen-workspaces.css` and `vertical-tabs.css`.

## The model

- The workspaces are the profile's: the list pref `zelium.workspaces` (`kWorkspacesPref`), each
  entry `{id, name, icon}` and `pins_collapsed: true` while its pinned tabs are collapsed, in
  the order of the dots. An empty list stands for one workspace named
  "Space" with the id `default`, so a profile from before has its tabs in it. Every window shows
  the same list, and each window shows a workspace of its own choosing.
- `WorkspaceModel` is one per normal window, over its `TabStripModel`, created with the first tab
  next to the tab tree in `BrowserTabStripModelDelegate::WillAddWebContents()`. It knows each
  unpinned tab's workspace, whether the tab is pinned in it, its home URL and a title of the
  user's. Chromium's pinned tabs are the Essentials and belong to no workspace.
- The tabs of a workspace are one range of the strip, its pinned tabs first. A new tab is put
  into the range of the workspace shown (`PlaceNewTab()`, after the tree's placement in
  `TabStripModel::AddTab`), and a pass posted after other changes moves stray tabs back, whole
  tab groups and splits at a time. So a tree branch or a tab group never spans two workspaces,
  and the tree resets its path where the workspace changes (`TabTreeModel::Normalize()`).
- Activating a tab of another workspace, by any means, shows that workspace.
- Showing a workspace activates the tab it showed last, else its first unpinned tab, else a
  loaded pinned tab. With nothing to show the window shows its empty tab (`docs/empty-tab.md`), unless
  an Essential is active: that stays. The tab shown last doesn't count when it is a pinned tab
  that has been unloaded since. A pinned tab closed while it shows is unloaded, and when the empty
  tab took its place it stayed the last one, so until 2026-12-13 coming back to the workspace
  loaded it again.
  The user asked for the empty tab there ("для этого и существует пустое состояние, чтобы не надо
  было подгружать никакую вкладку").
- Closing a workspace's last tab shows the empty tab instead of switching to another workspace.
  Creating a workspace shows it too. Until 2026-12-12 both opened a New Tab page.
- Tab cycling (Ctrl+Tab, Ctrl+PgDn) and the choice of the tab after a close stay in the workspace
  shown (`IsHiddenByWorkspace()` in `TabStripModel`).
- Session: each tab's workspace, pinned state, home URL and title are tab extra data
  (`zelium.workspace`, `zelium.workspace_pinned`, `zelium.workspace_home`,
  `zelium.workspace_title`), the workspace a window shows is window extra data
  (`zelium.active_workspace`). Both are rebuilt with the session file and come back with
  Ctrl+Shift+T.

## The strip

Each workspace is a column of the unpinned tabs' container (`WorkspaceColumns`, called from
`UnpinnedTabContainerViewVerticalLayout`):

| Part | Size | Notes |
| --- | --- | --- |
| Header | 44 DIP, none with one workspace | the emoji (16 DIP) and the name, 13 DIP semibold at 70 %, aligned with the favicons; a plate on hover, 4 DIP in from top and bottom |
| Pinned tabs | tab rows | |
| Line | 22 DIP, none while hidden | 1 DIP at 10 % of the text colour. Only while the workspace has unpinned tabs, and with one workspace only under pinned tabs of its own. Zen's "Clear" at its end was taken out on the user's request on 2026-12-12 |
| "New Tab" | a tab row | Chromium's vertical New Tab button, styled as a row; the one under the tabs is hidden in normal windows. Here, or under the tabs, or nowhere (below) |
| Tabs | tab rows | |

The header, line and "New Tab" are views of the container, one set per workspace, laid out with
the rows. The rows of the workspaces not shown have no height. The container is as wide as the
headers even with no rows in it: `ScrollView` ignores a preferred size of zero width and keeps the
contents' last size, so after the last tab of a workspace closed, the old height overflowed the
viewport and the strip's overflow fade lay over the "New Tab" row.

With one workspace the header takes no room and hides (`WorkspaceColumns`, `header_height_`): the
name "Space" over the tabs said nothing, and the user asked for it to go then ("давай сделаем
так, чтобы индикатор спейса не показывался, когда спейс один", 2026-12-13). Pinned tabs a header
collapsed unfold while it is hidden, as nothing would open them. With a second workspace the
headers come back. Seen in the VM with one workspace.

The line hides with one workspace too, unless that workspace has pinned tabs of its own
(`WorkspaceColumns::Column::line_shows`): under the Essentials alone it parted nothing their grid
and the gap don't, and the user asked for it to go ("а еще если нет спейсов то пусть не показывает
этот сепаратор", 2026-12-13). Pinned rows look like the tabs, so over them it stays. Hidden, it
takes no room either, and the first tab is as close under the Essentials as a first pinned tab is
("при отсутствии сепаратора здесь сделай меньше отступ", the same day; it kept its 22 DIP at
first). A tab dragged into the top 11 DIP of the first row, the "New Tab" row when it is over the
tabs, is pinned, and the line comes with its room as it is.

The "New Tab" row shows while Helium's New tab switch of the side panel's toolbar list is on
(`prefs::kShowDynamicNewTabButton`, which upstream only shows the top toolbar's New Tab button,
hidden in the strip): the switch did nothing in the strip before. It is over the tabs, after the
line, or under the last tab with `zelium.new_tab_at_bottom` (`kNewTabAtBottomPref`, off by
default). Its menu (`WorkspaceNewTabRow`, `NewTabRowMenuModel`) has Chromium's items, then "Show
above tabs" and "Show below tabs", and "Hide this button", which turns the switch off; in
sentence case, as Chromium's items above them. The strip
lays its columns out again when either pref changes. The user asked on 2026-12-13 ("кнопка New
Tab не отключает New Tab", "чтобы её можно было поставить вначало или в конец").

- While the pointer is on the header, Zen's "..." shows at its end and opens the workspace's menu
  under it. Its plate (24 DIP, on hover) is 6 DIP from the top, the bottom and the end of the
  header's plate, with a concentric corner: the user found the first version, 5 DIP from top and
  bottom and 12 from the end, badly spaced.
- The header's hover, the plate with the "..." and the chevron, follows the header's enter and
  exit events rather than where the cursor is when it paints. A tab dragged over the header
  holds the mouse, so no exit comes, and a repaint under the cursor left the plate on for good.
  A closing menu takes the hover away until the pointer enters again: the menu held the mouse
  too, and the cursor position seen after it is stale.
- In a workspace with pinned tabs a click on the header collapses them or opens them again, as in
  Zen 1.26 (`collapsiblePins` in `ZenSpace.mjs`, the "Pinned tabs collapse styles" of
  `zen-workspaces.css`). The header then shows a chevron where the icon goes: without an icon the
  name moves 25 DIP aside for it while the pointer is on the header, with an icon the chevron
  fades in over the icon. Both over Zen's 100 ms. The chevron points down while the pinned tabs
  show and turns to point along the text when they are collapsed, and it stays while they are.
  Collapsed pinned tabs fold away, shrinking on the strip's spring and fading over Zen's 180 ms,
  but the one the workspace showed last, which stays (`WorkspaceStrip::IsRowFolded()`). The rows
  leave the layout only once the spring is done (320 ms), else the rows below would jump the
  last few DIP. The state is the workspace's, kept in the pref, so every window follows it;
  pinning a tab into collapsed pinned tabs opens them. The user asked for it on 2026-12-12 with screenshots of Zen.
- A double click on the header of a workspace without pinned tabs renames it in place: Enter
  keeps the name, Escape and losing the focus cancel, an empty name keeps the old one. With pinned
  tabs Zen's clicks collapse instead, and the name changes through the menu.
- Its context menu, and the dots', have Zen's items: Change Name…, Change Icon… (a grid of emoji
  and "No icon"), the list of workspaces (the header's menu only), Unload Space, Unload All Other
  Spaces, Create Space, Delete Space. Delete asks first, then closes the workspace's tabs, pinned
  ones too, as Zen does.
- The emoji grid has a search field on top, which has the focus when the grid opens. Every word
  typed has to start one of an emoji's English words (`kIcons` in `workspace_menu.cc`: its name
  and a few more, "uni" finds the graduation cap), and Enter picks the first emoji shown. The
  grid keeps its size while it shows fewer, and says "No emoji found" for none. The words are
  written out by hand: Chromium's ICU data leaves out the character names (`unames` in
  `third_party/icu/filters/common.json`). The user asked for the search on 2026-12-12.
- The emoji grid is a bubble that turns to the other side of its anchor when it doesn't fit and
  is moved into the window (`set_adjust_if_offscreen()` with the window's bounds as the available
  ones). Linux leaves bubbles where they are put, and on Wayland a bubble is drawn inside its
  window: the grid of Change Icon… from the dots opened below the window's foot and wasn't seen,
  and the form's ran off the window's edge.

With the toolbar in the strip the dots and the plus are two of its items, `spaces` and
`new_space` ([`toolbar-zones.md`](toolbar-zones.md)): by default in the foot, the dots in its
middle and the plus at its end, and wherever the user drags them. From 2026-12-13 they were in
the middle of a row of their own above the foot by default; the user asked for them to be one row
up, in the middle, and draggable ("кнопочку create space (+) и space switcher сделаем возможность
перенести чуть выше в центр … чтоб drag n drop можно было. и сделаем это по умолчанию. потому
что много расширений люди устанавливают"). On 2026-12-18 they asked for the one-row foot as the
default again ("сделай вот это дефолтным лейатом вместо этого двухэтажного"). The row above the
foot is still there to drag them into.

With the toolbar on top of the window (`zelium.toolbar_on_top`) the strip has no toolbar and so
no foot. The dots and the plus then have a foot of their own (`CreateWorkspaceFoot()`), added as a
direct child of `VerticalTabStripRegionView` (before `resize_area_`, not inside `content_area_view_`)
and placed by `LayOutStripAroundToolbar()` as a bar of `GetBarHeight()` (`sidebar_metrics.h`) at
the strip's bottom edge, as tall as the strip's foot is with the toolbar in it: the `+` is a toolbar
button's size (`kToolbarButtonHeight`, 28 DIP, 32 with spacious density), 8 DIP from the bottom
edge, 4 DIP below the tabs (`kSidebarInnerGap`), and 8 DIP from the side, docked or floating — the
same 4/8 split as the toolbar's own foot. On the page's side that is from the page's own edge when the page has no card (the
rounded frame off and no split): the strip keeps the room there itself, as at the window's edge
(`GetStripRoomAtPageSide()`); the `+` was 6 DIP from the page until 2026-12-13. It watches the region's children and hides while the toolbar is among them. Until
2026-12-12 there were no dots in that layout, and until 2026-12-13 `WorkspaceFoot` lived inside
`content_area_view_` and stacked its own bottom inset on top of `interior_margin_.bottom()` (14 or
20 DIP instead of 8).

The user hides the plus with the Create Space switch of the side panel's toolbar list (Customize
toolbar), after New tab: the profile's pref `zelium.show_workspace_create`
(`kShowWorkspaceCreatePref`), on by default. Patch `sidebar-toolbar` (the `toolbar-spaces` patch
until 2026-12-14). The switch has no action of
Chromium's, so the handler answers its own `kCreateSpace` id: it sets the pref, and a watch on the
pref moves the switch. The plus watches the pref and hides; an empty row above the foot takes no
room, and the foot of their own with the toolbar on top hides while neither the dots nor the plus
show. Reset to default clears the pref with Helium's buttons' prefs, and it counts in whether the
list is customized. The icon is Chromium's plus in a circle. The dots have no switch: they show
whenever there are two workspaces or more, and with one there are none to hide. A Spaces switch
for them came first on 2026-12-13 ("сделай еще так чтоб я мог убрать спейсы через toolbar edit
mode"), then the plus apart from it ("сделай тогда так, чтобы можно было в тулбаре убрать кнопку
Create Space"); the same day the user took the Spaces switch out again ("может быть, имеет смысл
не добавлять иконку Spaces в кастомайз Zelium? оставить только Create Space"), and dropped a
switch in the settings that would turn workspaces off. Seen in the VM: the switch hides the plus,
the row closes when it is gone with one workspace, and it comes back. Not seen: the reset, the
foot with the toolbar on top.

Dragging a dot sideways moves its workspace in the list, the way a tab dragged in the strip
moves: the dot follows the pointer, the others slide aside to the places they will have, and on
release every dot glides into the new order (`MoveWorkspace()`). Each frame moves a dot by
`1 - e^(-dt / 45 ms)` of the way left, so they settle in about 150 ms. A press that doesn't pass
the drag threshold is a click and shows the workspace. The user asked for it on 2026-12-12.

## Switching

- Ctrl+1 to Ctrl+9 show the first to the ninth workspace (`chrome::SelectNumberedTab()` and
  `SelectLastTab()`). Zen binds Alt+number by default; the user asked for Ctrl. Alt+1 to Alt+9
  run the same commands on Linux and select the first to the eighth tab and the last one, of
  those the strip shows: `BrowserView::AcceleratorPressed()` marks an Alt accelerator's command
  with `SelectTabsWithNumberKeys()`, and the count skips the tabs of other workspaces. The user
  asked for that split on 2026-12-12 ("alt должен переключать вкладки, а ctrl воркспейсы").
- The dots, a mouse's horizontal wheel or its vertical wheel with Ctrl (one step per 200 ms),
  activating a tab of another workspace.
- The slide: the column shown and the one coming in move sideways together, a whole width,
  the new one from the right when it comes after in the list. Zen's spring without bounce over
  250 ms, `x = 1 - (1 + wt) e^-wt` normalized at `wt = 9.23`. A switch during a slide completes
  the running one first, as Zen does. The layout offsets the columns along x on every frame; the
  container's own spring is not involved, since it animates only inside model changes.

## Dragging a tab to another workspace

A tab dragged in the strip goes along when the window switches workspaces. The user asked for it
on 2026-12-13 ("сделай чтобы можно было drag the tab и во время этого переключить воркспейс и tab
перенесся на этот воркспейс"). Three ways switch during a drag:

- Over a dot of the switcher the window shows that workspace at once, and the dot shows as
  hovered, as Zen's `handle_spaceIconDragOver` does. The drag holds the mouse, so the strip asks
  the switchers which dot is under the pointer at every step of the drag
  (`HoverWorkspaceDotInDrag()`). Dropped there, the tab goes to the end of that workspace's tabs.
- Half a second with the pointer within 20 DIP of the strip's side edge shows the workspace on
  that side, and every further half second the next one, as Zen's
  `zen.tabs.dnd-switch-space-delay` and `zen.workspaces.dnd-switch-padding`. Zen's band reaches
  as far outside the sidebar; here the drag would take the tab out into a window of its own there,
  so the band is inside the strip only. A drag that starts in the band, with the pointer on a
  favicon, has to leave it once first. Not while the strip is collapsed.
- Ctrl+1 to Ctrl+9. Chromium ends a tab drag at any key; in a window with workspaces Ctrl alone
  and Ctrl+1 to Ctrl+9 leave it running (`KeepsTabDragAtKey()` in `tab_drag_controller.cc`'s
  `EventTracker`).

While the columns slide, the dragged tab touches neither of them: it stays under the pointer
rather than going along with its column (`WorkspaceColumns::XOffset()`), the column going away
keeps its gap and the one coming in has none. Only once the columns are still do the rows under
the pointer part for the tab. The user asked for that on 2026-12-13 ("эта вкладка не должна влиять
на лейаут пока идёт анимация вообще. только под конец вкладки должны раздвинуться под курсором").
The first version moved the tab into the new workspace at once: the row slid in with its column,
the arrange pass put it at one end of the column, and since Chromium springs every layout change
during a drag, the rows of the column coming in sank into place from where they lay hidden.

So `WorkspaceModel::Activate()` during a drag switches without activating another tab and leaves
the dragged tabs where they are. The strip keeps them as its carry while it slides: the drag moves
no tabs then (`DraggedTabsContainer::HandleTabDragInContainer()`), and the strip's layout doesn't
spring (`TabStripCollectionController::ShouldAnimateLayout()`). When the slide ends,
`WorkspaceModel::CarryDraggedTabs()` moves the tabs and their splits to the new workspace,
unpinned, and a step of the drag at the pointer puts them there, on the strip's spring like any
dragged tab. A switch during the slide only sends them further: they change their workspace once,
after the last slide. Until 2026-12-13 a switch that cut a slide short moved them into that
slide's workspace from inside the model's notice of the new switch, which told the observers of
the move while they were still being told of the switch. `base::ObserverList` forbids that, and
switching fast over the dots with a few tabs crashed the browser. The tabs never move while the
model tells its observers of a change now: a slide cut short leaves them to a task of their own
(`ScheduleCarryFlush()`). Meanwhile their row keeps its room only in the column going away when
it came from there, and takes none elsewhere.

Letting go during the slide drops the tabs there too. `TabDragHandler::EndDrag()` holds the drop
(and the loss of capture that follows the release) while the strip slides
(`DeferWorkspaceDrop()`): the row stays where it was let go, and once the columns are still the
step at the pointer places it and the drop ends the drag. Anything that would act on the tabs
meanwhile lands the drop first, with the slide ended at once: any mouse press in the window (a
handler on the window's aura window, ahead of the views), any switch
(`WorkspaceModel::SetSettleDragCallback()`) and any other end of the drag. A drag that ends some
other way during the slide, by a key, still takes its tabs to the workspace shown, but no later
switch sends them further. The step that places the tabs only places them: it neither hovers a
dot nor starts the edge's timer, and a drag that has not started yet is not carried at all. Before, the drop landed in the workspace
going away, the row snapped to one end of the new column when the slide ended, and the arrange
pass then moved it again. Essentials stay
Essentials. A drag holding tabs of a tab group keeps the window where it is.

The dots lie outside the strip's draggable bounds, where the drag would leave the strip and open
a window. `BaseTabStripRegionView::GetTabDragTarget()` keeps the drag in the strip over the box
around the strip and the dots (`IsInWorkspaceDragArea()`). The hooks are in
`patches/zelium/workspaces.patch` (the `drag-to-workspace` patch until 2026-12-14).

## Touchpad

Two fingers sideways on the strip move the columns with them: the neighbour in the direction of
travel comes in beside the column shown. Past the first and the last workspace the column holds
back (12 % of the width at most) and returns. When the fingers lift, the workspace switches if
the columns went a quarter of the width, or 12 % at more than 1200 DIP a second; otherwise they
spring back. The rest of the way is the same spring as the switch.

Chromium on Wayland sends each touchpad scroll as a `ui::ScrollEvent` (a fling at the end, whose
offsets are its velocity) and then again as a wheel event without the precision flag. The wheel
copy is ignored for 200 ms after a scroll event; before that fix it switched a step at every
scroll, like a mouse wheel. Touchpads that only send precise wheel events end the swipe 160 ms
after the last one.

## Creating a workspace

The plus at the foot's end, or Create Space in a menu. As in Zen, a workspace named "Space" comes
after the one shown and slides in, its column holding the form instead of a header and tabs:
"Create a Space", the line under it, the name with the icon's button before it, and Create Space
(disabled without a name) and Cancel at the foot. Enter creates, Escape cancels. Create shows the
empty tab in the new workspace; Cancel slides back and the half-made workspace goes once the columns are
still. Any switch away cancels too. Zen's Profile row and Theme button are left out.

## Pinned tabs

- The tab menu has Pin (Unpin) for the workspace before Add to Essentials, for a pinned tab with
  Reset Pinned Tab and Replace Pinned URL with Current (enabled when it left its home, the
  fragment ignored), and Rename… at the end of that group; Move to Space with the other
  workspaces stands with groups and windows (`docs/menus.md`, "A tab's menu").
- Move to Space moves every selected tab when the menu belongs to one of them, as Chromium's own
  items do, in their order and with their splits and tab groups (`MoveTabsToWorkspace()`).
  Selected Essentials stay. The user asked for it on 2026-12-16 ("сделай чтоб можно было несколько
  вкладок перемещать на другой воркспейс"). When the active tab goes, an unpinned tab that stays
  takes its place, else a loaded pinned tab, else the empty tab.
- The submenu's items have command ids from 3301 (`kWorkspaceMoveToFirstCommandId`). Views' menu
  looks a command up by its id in the whole menu, and until 2026-12-16 the items were numbered
  from 0, so the first workspace's item ran Chromium's New Tab Below (command 0) instead.
- Pinning moves the tab to the end of the pinned tabs and keeps its URL as its home.
- Dragging pins too, as dropping a tab among Zen's pinned tabs or onto its empty pinned section
  does. While the pointer is above the middle of the workspace's line the dragged tabs are pinned
  in it, and the row moves above the line at once; below it they are unpinned again
  (`UpdateWorkspaceDrag()`, called by `TabDragHandler::ContinueDrag()` after each step). Without
  pinned tabs that means onto the header. Where the line takes no room, without unpinned tabs or
  hidden under the Essentials alone, its middle is 11 DIP into the row after it. A tab pinned
  there is above the line that comes, and one dragged below the middle of a line that goes is
  below those 11 DIP, so neither flips back. Tab groups,
  Essentials and drags during a slide or the creation form are left alone.
- Closing a loaded pinned tab (Ctrl+W, the close button, a middle click) unloads it instead,
  Zen's default `reset-unload-switch`: another tab of the workspace becomes active first, or the
  empty tab when there is none, and the tab loads its home the next time it shows. An unloaded
  pinned tab closes.
- A pinned tab that left its home has Zen's reset button at the start of its row, below.
- Rename… and a double click on the row put a field over the tab's title; an empty name gives
  the page's title back. Zen calls the item Change Label; the user asked for Rename… on
  2026-12-12. The row's title stays where it is with no text while the field is over it, since
  the row's layout shows it again whenever it runs; at first the field hid it, and the title came
  back under the typed text. The row takes its text from the tab's data, which has no title of
  the user's, so the strip sets the new title on the row itself: before that a rename showed only
  after switching away and back. Enter hands the focus to the page; hiding the focused field had
  handed it to the "New Tab" row.

## The reset button

The user asked for it on 2026-12-12: "сделай такое же поведение закрепленных вкладок как в зене.
слева иконка чтобы перейти на изначальную страницу которую закреплял, она должна запоминаться",
and "вид тоже такой же как в зене, сравнишь запустив настоящий зен". Zen 1.26b ran beside the
build on the testbox for the comparison; the measures come from its `vertical-tabs.css`
(`.tab-reset-pin-button`, `zen-pinned-changed`) and its screen.

A tab pinned in its workspace whose page isn't its home (the fragment ignored, as for Reset
Pinned Tab) shows a slash after its favicon, and its title starts 6 DIP further than on other
rows. The slash is 2.5 by 16 DIP, tilted 15°, in the title's colour at 30 %, and its middle
stands halfway between the favicon and the title. Zen's own measures put it 8.8 DIP after the
favicon, which left it closer to the title than to the favicon; the user asked for it in the
middle on 2026-12-13. The area from the row's start to the slash is a button
(`chrome/browser/ui/views/tabs/workspaces/pin_reset_button.cc`) that reaches past Zen's 8 DIP
plate to hold the slash, and its plate stops where Zen's does:

- Under the pointer it gets a plate of the title's colour at 10 % (20 % pressed) with the row's
  corners at its start, the slash goes, and the favicon gives way to the home page's. The title
  moves up 6 DIP and "Back to pinned URL" comes up under it at 10 DIP and 60 %, over 100 ms, as in
  Zen.
- A click loads the home URL in the tab and activates it. With Ctrl the current page first goes on
  in a duplicate, and while Ctrl is held the caption says "Separate from pinned tab".
- The home favicon is the tab's own, kept while it was at home, or else the one history has for
  the home URL. A home without a favicon shows none, as in Zen.
- The home favicon is a view of its own over the plate, with the bounds and insets of the row's
  `TabIcon` and its uniform scaling, so it lands on the same pixels as the favicon it replaces.
  Painted by the button, it moved a pixel up and to the left under the pointer at a scale of 1.25,
  and its filter wrapped the bottom row of the image to the top, a line of pixels over the icon
  (the user, 2026-12-17).
- A pinned tab unloaded by a close comes back at its home, so it has no button meanwhile.

A loaded pinned tab also has Zen's "−" where its close button would be, and when it would show:
a 12 by 1.5 DIP line in the title's colour, on the close button's plate under the pointer
([tab rows](tab-rows.md)). A click unloads
the tab, as closing it does. An unloaded pinned tab shows the close button again, which closes
it, as in Zen. The user asked for the "−" on 2026-12-12 ("надо доделать -").

Hooks: `TabView`'s constructor adds the button and its caption, `UpdateTabData()` shows or hides
them, and the vertical layout places them and moves the title (`patches/zelium/workspaces.patch`,
the `pin-reset` patch until 2026-12-14).
The strip updates every row's button when tabs change their home or pinned state.

## Fields in the strip

Right after a text field in the strip takes the focus, the browser hands it back to the page, and
the first versions of the rename fields and the form's name lost every key to the page (Ctrl+A
selected the page's text). `StripTextfield` takes the focus back when it loses it within half a
second of getting it, up to three times; a later blur counts. It also drops Chromium's hover ink
drop, a darker plate that began exactly where the text does and made the form's name touch its
edge.

## Verified

On the CPU-rendered virtual screen of the T3 container (1400x900, sway, grim every 16 ms):

- Ctrl+1 from the second workspace: the columns moved 31, 87, 140, 180, 209, 228, 243, 250, 255
  DIP of 262 in consecutive frames and came to rest; nothing flashed before the slide. A first
  version invalidated the layout before it set the slide up, and as the container computes its
  target at once, the final state showed for a frame.
- A touchpad swipe (wlr virtual pointer, finger axis events): the next column followed and
  switched at 144 DIP, sprang back from 48 DIP, and at the first workspace the column moved 5 DIP
  and returned.
- Dragging into an empty pinned section (`pin-drag-demo.mp4`, burst `drag1`): Hacker News
  dragged from the fourth row onto the header followed the pointer over it and settled under it,
  above the line, with nothing flashing. Wikipedia went under it, Hacker News to the top, and
  Lobsters dragged back below the line came out unpinned between the other tabs.
- Reordering (burst `ord`): with three workspaces the first dot, dragged right over 900 ms,
  followed the pointer; the second slid left once the dragged dot passed its middle, taking three
  to four frames, then the third; the drop left nothing to jump. The pref then listed Reading,
  Music, Home, and Ctrl+1 showed Reading.
- Creating with the plus, typing a name in the form and Enter; pinning, Reset Pinned Tab, a new
  tab placed under the line, Ctrl+W unloading a pinned tab; a restart restored both workspaces and
  the one shown.

- Dragging a tab to another workspace, on the same screen on 2026-12-13 with three workspaces:
  Charlie dragged from Home onto the third dot came along to Read at once, still active, and
  dropped there; Home kept Alpha and Bravo. Bravo held at the strip's right edge for 800 ms
  switched to Work with it. Ctrl+1 during a drag kept the drag and carried the tab. Frames taken
  every 16 ms of a drag held at the left edge over Charlie's row: Alpha stayed in place through
  the slide, Work slid out with its gap, Home came in with Charlie under Alpha, and once still,
  Charlie went down 43 DIP over five frames. Let go 60 ms into the slide over Bravo's row, Alpha
  stayed where it was let go until the columns were still, then Bravo moved down and Alpha took
  its place, with no jump. Three selected tabs swept over the dots of three workspaces every
  40 and 90 ms, and let go during a sweep: no crash, the three ended together in the workspace
  shown and the others kept their tabs. The test's
  keyboard, `wtype`, makes a virtual keyboard of its own, and while it is created or removed
  during a drag the drag stops getting the pointer, with or without a key; a real keyboard
  doesn't.

Not verified: a real touchpad and its scale, 120 Hz screens, the strip on the right, tab groups
and splits moving between workspaces, drags across windows, several windows at once.

## Known gaps

- A drag cancelled with Escape keeps the pinned state it reached, and the workspace it was
  carried to. Dragging a tab of the tree with its branch pins the whole branch.
- A tab of a tab group can't be dragged to another workspace: the window doesn't switch.
- There are no folders. Ctrl+Tab still visits the pinned tabs collapsing hides.
- No themes per workspace, no profiles, no wrap-around from the last workspace to the first.
- Workspace pins are a window's own tabs, not Helium's persistent pins: a new window doesn't get
  them.
- The icon's button in the form has a solid ring where Zen's is dashed.
