# Toolbar zones

Patch `sidebar-toolbar` (the `toolbar-buttons` patch until 2026-12-14), code in
`chrome/browser/ui/views/frame/zelium/sidebar_toolbar.cc`.

The buttons of the toolbar in the tab strip can be dragged to another place in it. There is no
edit mode: a button is pressed, dragged and dropped, as a pinned extension or action is in
Chromium's toolbar. The user asked for it on 2026-12-10 ("и Drag-and-drop кнопок тулбара делай
тогда"), and pointed out that Chromium has drags of toolbar items without a mode already.

Chromium's own drags (`PinnedToolbarActionsContainer` and the extensions container are each a
`DragController`) reorder within one container and go through the system's drag and drop. The
first version built on them; on 2026-12-11 the user found that dragging History took Downloads
along and that a drag under KDE ended the browser. The drag is now the window's own, as a tab's
in the strip, and keeps what Chromium's has: no mode, a press that moves is a drag, buttons act
on the release.

## Six zones

The strip's toolbar has three rows of buttons: the first row, above the address field, the foot,
under the tabs, and the row above the foot. The first row has two zones, one at each end; the
foot has three, one at each end and one in its middle; the row above the foot has one, its items
in the middle:

| Zone | Pref key | Where |
| --- | --- | --- |
| `kTopNear` | `top_start` | the first row's end at the window's edge; the app menu, the strip's toggle and the profile button by default |
| `kTopFar` | `top_end` | the first row's other end; back, forward and reload by default |
| `kFootStart` | `foot_start` | the foot's start; pinned buttons and extensions by default |
| `kFootCenter` | `foot_center` | the middle of the foot; the workspaces' dots by default |
| `kFootEnd` | `foot_end` | the foot's end; the workspaces' plus by default |
| `kAboveFoot` | `above_foot` | the middle of the row above the foot; empty by default |

However full a row is, the items of two zones beside each other stay at least 12 DIP apart
(`kZoneGap`), so the groups read as separate: the near zone gets the room the far one leaves but
the gap. In a full row
the extensions give way first, into the puzzle button's menu, as in Chromium's toolbar. In the
first row the near zone gets the least room its items need first (the app menu and the toggle
don't shrink) and the far zone's give way: forward, then reload, then back, as they did before
the app menu and the toggle were items.

The near zone's list in the pref goes from the window's edge, whichever side the strip is on:
`["app_menu", "collapse"]` is the app menu at the edge and the toggle beside it, on the left as on
the right, and a change of sides keeps the buttons in their order from the edge. The other lists
go from left to right: back stays before forward. A near zone's list saved before this
(2026-12-11) went from left to right too: with the strip on the right it comes back the other
way round, once; nothing migrates it, as the zones were a day old.

Every zone has its items at its very ends: its flex layout leaves out the default margins there
(`SetIgnoreDefaultMainAxisMargins(true)`), and the strip's layout gives it the room of its items
(`SetItemsBounds()`), with an item's own margin, as the profile button has, past the room's end.
The outermost items are then at the strip's edge inset, `kSidebarEdgeInset` (8 DIP) from the
window's edge, in the foot as in the first row. Until 2026-12-13 the foot's start kept its 2 DIP
of spacing at its ends, where its buttons had been before there were zones, and its first button
(an extension in the user's window) was 10 DIP from the window's edge against the app menu's 8
above it ("Only sidebar" with uBlock at the foot's start).

A zone (`SidebarZone`) is a view with a flex layout of its own, a child of the toolbar. The
toolbar's buttons become children of the zones while the toolbar is in the strip
(`AdoptItems()`), and go back to their places in the toolbar when it moves to the top of the
window (`ReturnItems()`): an `ItemPlace` left at a button's index in the toolbar remembers where
it was. Before this the strip's layout placed the toolbar's children one by one, by what they
were; now it places six zones and the address field (`LayoutSidebarToolbar()`).

What can be in a zone is named: `app_menu`, `collapse` (the strip's toggle), `back`, `forward`,
`reload`, `home`, `avatar`, `spaces` and `new_space` (the workspaces' dots and plus, see below),
`extensions` (the
extensions container, with the pinned extensions and the puzzle button), `action:<name>` for each
pinned toolbar action (`action:kActionShowHistoryCluster`, by `actions::ActionIdMap`), `actions`
(Chromium's container of those, which keeps only what shows for a while, as the button of an
open side panel), and `view:<ClassName>` for any other child of the toolbar, so a button that
Helium or Chromium adds later has a name and a place. A second child of one class is
`view:<ClassName>:2`, by its turn among them in the toolbar: no two items have one name, or a
drag of one would move the other with it.

The arrangement is a dictionary pref of the profile, `zelium.toolbar_zones`
(`zelium::kToolbarZonesPref`): the six keys above, each a list of names in their order. A
button no list has is where it is by default, so the default arrangement is an empty pref and
new buttons need nothing. A pinned action no list has is just before the `actions` container,
wherever that is: an arrangement from before the actions were items of their own keeps them
where the block was. Every window of the profile rearranges from the pref
(`ToolbarPlaceWatcher::UpdateZones()`).

## Pinned actions, one by one

Chromium keeps the pinned actions (History, Downloads, Reading list, ...) in one container,
`PinnedToolbarActionsContainer`. The first version moved that container as one item, and
dragging History took Downloads with it. Now each pinned button is an item. As the toolbar moves
into the strip, `AdoptItems()` takes the pinned ones out of the container into the container's
zone in one go, as it makes the zones, and `ReturnItems()` puts them back in the model's order
when the toolbar leaves the strip. The container itself stays in its zone for the buttons that
pop out for a while; with nothing to show it takes no room (`PrepareSidebarToolbarLayout()` has
the zone's layout ignore it).

A button the user pins while the toolbar is in the strip never enters the container. Patch
`sidebar-toolbar` has `AddPinnedActionButtonFor()` hand the button it made to
`zelium::AddPinnedToolbarButton()` instead of `AddChildView()`: on top that adds it to the
container as before, and in the strip it adds it straight to the zone it goes to (see below for
where) and returns it for the container's list. An action whose button already showed for a
while in the container (popped out, as that of an open side panel) keeps that button:
`zelium::PinPoppedOutToolbarButton()` moves it from the container to its zone once the container
lists it as pinned. The zones are arranged at the next layout, when the container lists the new
button too (`ArrangeZones()` goes by that list).

The container still thinks of them as its children. Patch `sidebar-toolbar` teaches it the rest:
`ReorderViews()` leaves alone a pinned button that is not its child, and
`RemovePinnedActionButtonFor()` removes an unpinned button synchronously without fading it out
while the toolbar is in the strip (or returns it to the container when it stays popped out). A
pinned button gets the press, the drag and the release through ItemDragger, never
Chromium's own drag of it, which is the system's drag and drop.

When the window closes with the toolbar in the strip, the toolbar leaves the zones before any of the
window's views is deleted (`TearDownSidebarToolbar()`, from `BrowserView`'s destructor): its items
go back to their places and the pinned buttons into the container, as when the toolbar moves to the
top, and Chromium's views then go as they do upstream, each pinned button with the container that
lists it. A destructor is too late to hand anything back. A button added to the container has the
layouts above it laid out; the toolbar's asks the toolbar (`ToolbarView::IsCompactLayout()`), and
the flex rules of the zones' items point into that layout. Until 2026-12-14 the zones gave the
buttons back as `View::~View()` told them the toolbar was going, after `~ToolbarView()` had run, and
a window closed with the toolbar in the strip crashed there (SEGV in `IsCompactLayout()`, the user's
"Only sidebar" window, every time). `~SidebarZone()`, which gave them back too, runs after the
toolbar's layout is gone; the zones now give nothing back themselves.

Taking a button out of the container while its layout animates is what upstream avoids. A view
tells its layout of a child that goes before the child is gone, and the container's animating
layout recalculates then: its flex layout keeps a layout with the button for the container's size,
and the `ResetLayout()` after the move took it up again, a layout that placed a view the container
no longer had (`Check failed: host_view_ == child_layout.child_view->parent()`). Every action the
user pinned from the side panel's list crashed the browser that way, Print and Bookmarks among
them (2026-12-13). `AdoptItems()` now invalidates the container's layout after the move, before
the reset. Until 2026-12-14 a button pinned in the strip went into the container first and the
strip took it out on the toolbar's next layout, while the container still animated it in; now
only two moves take buttons out of the container, the strip's entry and a popped-out button's
pin, each with the container's layout at rest before and after (`MoveToSidebar()` and
`PinPoppedOutButton()` reset it first, `SettleActionsLayout()` invalidates and resets it after).

An action pinned again while its old button still fades out has two buttons in the container for a
while: the old one, whose removal the container has queued for the fade's end, and the new one.
Both said their action was pinned, and the strip took both; the container's queued removal then
took the old button out of a zone, not of itself, and crashed the browser (the user's report,
2026-12-13). With the toolbar in the strip, `RemovePinnedActionButtonFor()` now removes unpinned
buttons synchronously without starting a fade or queueing `RemoveButton()` (preventing the
duplicate-button race for permanent actions like Downloads, the fade teleport into the hidden
container, and queued raw-pointer hazards); buttons that stay popped out return to the container
through the single `ReleaseFromStrip()` / `ReturnToolbarButtonToActionsContainer()` helper that
clears transform, drag state, zone motion, flex, clip, layout-ignore, and visibility.
`RemoveButton()` removes directly from the button's current parent via
`ReleaseToolbarButtonFromStrip()`, `IsOverflowed()` checks zone visibility/bounds when a button is
adopted out of the container, `AdoptItems()` takes only `AsPinnedButton()`, and `MoveToSidebar()`
resets the container's animating layout before adopting.

In a zone a pinned button gives way in a row too narrow for all its items, after the extensions
and before back, reload and forward (`GetPinnedButtonFlex()`, order 4); in the container it has
no rule of its own again. Without one, a row with more buttons than room drew the last ones past
the strip over the page, and the other zone's navigation buttons went. A button the user pins
while the toolbar is in the strip goes to the end of the foot when the container is in the first
row, and the pref keeps it there as after a drop (`MoveItem()`): the first row of a strip of usual
width is full with the navigation buttons, and a new button would have given way at once, pinned
and nowhere to see. One the pref already has a place for, from an earlier pin or another window,
goes there; otherwise it is before the container. The pinned buttons the container has as the
toolbar moves into the strip are all before the container, and `ArrangeZones()` puts those the
pref lists where it has them.

A pinned button its zone hid for lack of room says it is overflowed
(`PinnedToolbarActionsContainer::IsOverflowed()`). Chromium anchors such a button's bubbles to
the toolbar's overflow button, which the strip hides, and otherwise to the button itself, with no
bounds to point at. Patch `sidebar-toolbar` has `GetBubbleAnchor()` ask
`zelium::GetHiddenToolbarButtonAnchor()` first: in the strip that is the zone that hid the
button, while it shows the rest of its items, or else the app menu. The container's
`GetBubbleAnchor()` is the place, not `ToolbarView::GetBubbleAnchor()`, which asks it: the
Downloads bubble, Cast and Send tab to self call the container's `GetBubbleAnchorAsync()`
directly.

## The row above the foot

The workspaces' dots and plus ([`workspaces.md`](workspaces.md)) are the strip's own items: the
top toolbar has none, so `AddZones()` makes them with the zones and `ReturnItems()` deletes them
rather than giving them back. By default they are in the foot, the dots in its middle and the
plus at its end, so the strip ends in one row and the row above the foot stays closed. The profile
button is in the first row by default, after the app menu and the strip's toggle, which leaves the
foot room for pinned extensions beside four workspaces' dots in a strip of the default width. From 2026-12-13 to 2026-12-18 their default was the middle of the row above the foot
(34 DIP), which left the foot to the extensions and the pinned buttons: the user asked for that
for people with many extensions, then on 2026-12-18 asked for the one-row foot back as the default
("сделай вот это дефолтным лейатом вместо этого двухэтажного"). A profile whose pref lists the
dots or the plus keeps them where it lists them, so the row above the foot stays for anyone who
dragged them there.

- The row takes room only while it has something to show: an item with a width, or the slot of
  an item dragged there (`IsAboveFootShown()`, which `GetSidebarToolbarInsets()` adds to the
  foot's room, so the tabs, the strip's targeting and the creation form go by it). The dots hide
  with a single workspace, so with both dragged there a profile with one workspace has the plus
  alone in the row.
- An empty row is still laid out where it would be, so a dragged item finds it: the slot goes to
  the row nearer to the item's middle, the empty row counted a quarter of its height farther so
  an item that strays just above the foot doesn't open it, and the row opens for the slot.
- The dots narrow when a row is short of room, down to half their width, as Zen's do: they have
  a flex rule down to that minimum, and the plus none, so with many workspaces the plus stays.
  Their rule comes last in the row's order, so in a full foot they narrow before forward, whose
  rule lets it go, loses its place.
- A dot dragged sideways moves its workspace among the others, as before; a drag that starts up
  or down lifts the dots as one item (`ItemDragger`, like back and forward and their history
  menu). Lifted, the dots forget their press and their hover. The plus moves like a button.

## The foot's middle

The foot has a zone in its middle, `kFootCenter` (`foot_center`), as the row above the foot has
one: anything can be dragged there, and it has the workspaces' dots by default. The user asked for it on
2026-12-13 ("чтоб можно было в самом низу сайдбара по центру ставить что угодно … только чтоб так
можно было и снизу если там достаточно места"). Whatever is dragged out of the row above the foot
leaves it empty, and the row closes: the strip's tabs get its room back.

- Its items are in the middle of the strip, with the spacing of the foot's start
  (`kSidebarFootItemSpacing`, 2 DIP), and keep `kZoneGap` from the items of the foot's start and
  end. When the start's items reach past where the middle's would be, the middle moves towards
  the end, off the strip's middle, rather than over them.
- When the foot has no room for all three, the start gives way first, down to the least room its
  items take (the extensions into the puzzle button's menu, then the pinned buttons, as in a full
  row), then the middle, by its items' own rules; the end gives way last. With nothing in the middle the foot is laid out as before it had one: the start has all
  the room up to the end's gap.
- An empty middle takes no room, so a drag doesn't find it by its bounds. An item dragged over
  the foot can land there when the room between what the start and the end show holds the item
  and `kZoneGap` on either side: the slot then stands where the layout would put the item, in the
  middle of the strip or as near to it as that room allows, and nothing else in the foot moves
  for it. A foot with no such room has two places to land, as before, its start and its end.
  A middle that shows items is a zone to land in like the others.
- The room between its items moves the window, as in every zone (`SidebarZone` takes only the
  presses on its items).

## The drag

`ItemDragger` drags in the window, as a tab is dragged in the strip, with no mode to enter and
nothing handed to the system's drag and drop. The first version used the system's: KDE then
asked for Chromium's own pickled formats, which Wayland's `ExtractData()` CHECKs against, and the
browser went down (patch `linux-ui`, in `toolbar-buttons` until 2026-12-14, has it return no data
instead, for the drags that are
still the system's, as an extension's icon within the extensions container).

- ItemDragger is a pre-target handler of the toolbar in the strip. A left press on an item
  remembers it; the press goes on to the button as before. Past the drag threshold the item is
  lifted: the button gets a release outside it (no click, and `ToolbarButton`'s long-press menu,
  posted 500 ms after the press, is cancelled), the item grows to 112 % over 140 ms and follows
  the pointer, kept within the strip, drawn over the other items. The pressed button's ink drop
  is off until the drop: its hover plate would be drawn off the item (the profile button's
  showed at twice the item's offset), and the slot is marked instead. A layer that Views makes
  for a transform fills its bounds opaquely; the items' are made not to, or a lifted icon shows
  on a black square. The extensions container clips its layer to what of it shows within its
  parents (`ToolbarIconContainerView`, on Linux), worked out when bounds change and not as a
  transform moves it: lifted out of its zone, its icons were cut away, all or some of them, and
  the block was an empty plate under the pointer (the user, 2026-12-11). While an item is drawn
  moved its layer doesn't clip (`SetItemTransform()`), and clips again in its place.
- The item stays among its zone's children, which lay it out no more
  (`kViewIgnoredByLayoutKey`); an `ItemSlot` as large as the item stands where it would land and
  shows the item's hover plate there (its highlight path, `kColorToolbarInkDropHover`): in a row
  with room to spare nothing else would tell where the item goes.
- The slot goes to the row nearer to the item's middle, and there to the place where the item
  would be nearest to where it is drawn (`ResolveDrop()` in `sidebar_toolbar_drop.cc`, plain
  geometry with unit tests of its own). Every place the item can land in the row, before, between
  and after the items of each zone, and the foot's empty middle where it has the room (see above),
  is a landing: where the item's middle would be once it is there, with the items beside it moved
  aside as the layout moves them. In the zone the slot is in, the slot changes places with the
  items between where it is and where it goes; in another zone, it takes its room and the spacing
  beside the item it lands beside, and the zone's items move away from the end they are packed
  to, both ways by half in a zone packed to its middle. It keeps out of what a zone beside it
  shows that keeps its room first (the first row's zone at the window's edge; in the foot the end,
  then the middle), `kZoneGap` from it, and stays within the row. The item's middle is where it
  is drawn, and as far past the strip's side as the pointer takes it. The slot's own place counts
  4 DIP nearer (`kDropStickiness`), so a pointer resting between two places doesn't flick the slot
  between them, and the slot looks again only when the item moved.
- Until 2026-12-16 the slot went before the first item whose middle was past the item's, in the
  zone whose items were nearer by the middle between two zones' items. The dragged item is drawn
  within the strip, so a wide item's middle never gets near the strip's ends: the extensions with
  a few of them pinned, 160 DIP of a 260 DIP strip, have their middle between 80 and 180, and could
  reach neither the foot's start (its boundary at about 29) nor either side of the profile button
  (from about 224), nor a place beside a small item such as History. Against where the item would
  land every place is the nearest one somewhere: with the foot's start and middle empty and the
  profile at its end, the extensions' middle would be at 88 at the start, 130 in the middle, 142
  before the profile and 172 after it. A button now changes places with its neighbour halfway to
  where it would be there, and 2 DIP more, rather than once past the neighbour's middle, as a tab
  does in Chromium's strip.
- In a row too full for the item, the items that give way to its slot are hidden while it is
  there, and the places between them are at one spot: of those only the outer ones are in reach.
  The extensions above, in the first row of a 260 DIP strip, land before, between and after the
  app menu and the toggle, and before and after back, forward and reload, not between them.
  Places that would come out of order there are evened out, so that they never go back from right
  to left.
- When the slot moves the toolbar is laid out at once and every item that moved slides from where
  it was seen to its new place (`ZoneMotion`, a FLIP of layer transforms), on the strip's spring:
  critically damped, 320 ms, as the rows move (docs/strip-motion.md). A change while they move
  starts from where they are.
- The release writes the pref (`MoveItem()`, the slot's zone and index) and the item lands from
  under the pointer to its place, shrinking back on the same spring. Escape puts it back where it
  was, as does a move or press that tells the release went where the window didn't see it
  (`DragWatcher`, on the window's aura window, so Escape works with the focus in the page).
- What moves: the app menu and the strip's toggle; back, forward, reload and home, enabled or
  not (a disabled button takes no events, so the zone takes the press over one: forward is
  disabled most of the time); each pinned action; the profile button; the extensions by their
  puzzle button, as one item; any other button of the toolbar that acts on a release. The
  `actions` container does not move. The app menu and the toggle were the first row's fixed end
  until the user asked for them to move too (2026-12-11).
- The app menu, profile and puzzle buttons open their menus on a press upstream, which would open
  them before a press could become a drag. In the strip, where items can be dragged, they open on
  the release, as pinned actions do upstream (`SetMenusOpenOnRelease()`): a click is a click
  still, and a press that moves is a drag.
- Back and forward open their history on a drag downwards, as upstream. A drag that starts
  mostly downwards on an enabled one still does; any other direction moves the button.
- In compact mode the strip stays while an item is dragged (`IsCustomizingToolbar()`).
- No drags in an incognito or guest window (the arrangement is the profile's) or in the top
  bar. In the strip a pinned button's press doesn't start Chromium's own
  drag of it there either; its click is a click.
- While an item is dragged the zones are not arranged from the pref (a new pinned button, a
  change in another window): the drag's slot is among their children. The drop arranges them.

## The app menu and the toggle in Chromium's code

`ToolbarView` keeps the toggle beside the app menu by their indices among its children
(`UpdateToolbarLayout()`, `GetIndexOf(...).value()`), and asks its own layout whether the toggle
may show (`UpdateVerticalTabsCollapseButton()`). In a zone neither is the toolbar's child: patch
`sidebar-toolbar` orders them only when both are, and asks the layout of the toggle's parent
(`CanToolbarButtonBeVisible()`), which is the toolbar's own on top. The app menu is found by its
view id (`VIEW_ID_APP_MENU`) where the toolbar has no accessor for it.

## A hidden sidebar

The strip has no collapsed form ([`sidebar-hide.md`](sidebar-hide.md)). A hidden sidebar comes
over the page at the window's edge with its zones as they are when it is docked, the app menu and
the toggle wherever the user put them.

## What doesn't move

- An extension's icon moves within the extensions container, by Chromium's own drag; across
  zones the extensions move as one block, by the puzzle button.
- The top bar ("Toolbar on top") is laid out by Helium and is not rearranged; the arrangement
  is kept and comes back with the toolbar in the strip.
- Nothing resets the arrangement but clearing the pref.

## Verified

In the VM's sway, 1440x900, the strip on the left, History and Downloads pinned and the zones
pref set to the user's (`{"top_start": ["actions"]}`, both pinned buttons in the first row):

- History dragged alone to the foot lands before the profile button; Downloads stays. The pref
  lists `action:kActionShowHistory` in `foot_start` and nothing else moved.
- History dragged back into the first row between forward and reload: the neighbours slide
  apart, the slot shows its plate, the button lands there.
- The disabled forward button dragged to the foot, after the puzzle button; the lifted icon on
  no square of its own.
- The extensions by their puzzle button into the first row, between History and Downloads, as
  one block.
- The profile button dragged across the foot and back; one plate only, the slot's.
- An enabled back button: a drag downwards opens its history menu, a drag sideways moves it to
  the foot.
- Escape halfway puts the item back; the later release does nothing.
- After the drags a click on History opens the history page, on the profile button and on the
  puzzle button their menus, at the release.
- The browser starts with the pinned buttons in zones and leaves no "Check failed" in its log.
- The extensions with uBlock pinned, dragged from the foot into a full first row and back: both
  icons under the pointer all the way (they were cut away before), the toggle stays while the
  slot takes room and the navigation buttons give way; dropped in the full row, uBlock goes into
  the puzzle button's menu.
- With a pref that doesn't list them, the app menu and the toggle come back at the window's edge
  before History, as before they were items. The app menu dragged to the foot, after forward: its
  menu opens on a click there, upwards over the page. The toggle dragged between back and
  Downloads: a click collapsed the strip, whose rail (gone since, see `sidebar-hide.md`) had the
  toggle in its first row and the app menu in its foot; a click on the toggle in the strip that the pointer opened keeps it open.
  Both dragged back to the edge: the pref's near list is `["app_menu", "collapse", ...]`, and the
  rail had the app menu above the toggle again.

Reviewed by Claude Sonnet 5.5 (medium). The review of the app menu and the toggle as items found
that the far zone's least width came before the near zone's, which could push the app menu out,
and that a strip becoming a rail in the middle of a drag let the rest of the press reach the
button; both fixed. An earlier review found that
`ToolbarView::FinalizeHideGlicActorTaskIcon()` takes the profile button's index among the
toolbar's children, which it no longer is while it is in a zone. That function returns at once
without Glic's button, which Helium doesn't have; a build with Glic would need the button put
back first.

The row above the foot, in the VM's sway on 2026-12-13, with two workspaces: the dots and the
plus in the middle above the foot; the dots dragged down into the foot after forward; the plus
dragged up into the first row, the row above the foot closing and the tabs getting its room;
a dot dragged sideways in the foot reordering the workspaces without lifting the dots; the plus
dragged back above the foot, the row opening for its slot. The creation form keeps its Cancel
above the row.

A window closed with the toolbar in the strip, in the VM's sway on 2026-12-14 (`swaymsg kill`, then
the profile's `exit_type`): six pinned actions in the foot and the bookmarks side panel open, its
button popped out into Chromium's container. The build before the fix crashed with the user's stack;
the fixed one exits cleanly, twice, and again with the container in the first row and the sidebar
hidden. Without a button in the container the old build closed cleanly too: its zone's layout
ignores an empty container, and the walk up to the toolbar's layout never starts.

Not verified: KWin (the user's compositor; the crash was KDE asking a drag for Chromium's
pickled formats, which the nested KWin without Plasma doesn't), a second window following the
pref, an incognito window, the strip on the right, compact mode, RTL, a touch drag.
