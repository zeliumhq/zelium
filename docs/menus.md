# Menus

Patch `tab-ux` (the `menus` patch until 2026-12-14), with new files
`ui/views/controls/menu/menu_icons.{h,cc}`,
`chrome/browser/ui/zelium/command_menu_icons.{h,cc}` (with its `BUILD.gn`),
`chrome/browser/ui/tabs/zelium/tab_menu_icons.{h,cc}` and, for the sidebar's own menu,
`chrome/browser/ui/views/frame/zelium/sidebar_context_menu.{h,cc}`.

Chromium's native menus (the page's context menu, a tab's, the address field's, and every other
Views menu) take the look of Sonora's: a card with a hairline, rows with an outline icon before
the label, the check of a box or radio item at the row's end. The user asked for it on 2026-12-13,
the design to be taken whole from Sonora ("поменяй дефолтные хромиум контекстные меню на красивые
с иконками. укради полностью из соноры дизайн"). The reference is Sonora's `ui::Menu`
(`crates/ui/src/menu.rs`) with Sonora's default appearance: dark, 14 DIP text and the "Rounded"
corners of 10 DIP. Until the user asked for Sonora's corners on 2026-12-13 ("сделай закругления как
в соноре тоже. ближе к ней сделай") the menus took the theme's fallback, "Subtle" at 6 DIP, and
spacing worked out from Tailwind's rem of 16.

## Geometry

The numbers were measured on a screenshot of a context menu of Sonora's debug build at scale 1.
Sonora sets a rem to its text size, 14 DIP, so `p_1` is 3.5 DIP, `px_3` 10.5 and `gap_2` 7, and
GPUI rounds them to whole pixels. `MenuConfig::InitPlatform()` (`menu_config_linux.cc`) holds them:

- the card is rounded at 10 DIP, with a 1 DIP hairline inside its edge and 3 DIP of padding inside
  that, so rows start 4 DIP in from every side (`menu_horizontal_border_size`,
  `rounded_menu_vertical_border_size`)
- text is the system font at 13 DIP whatever its size on the desktop, a row 30 DIP tall, 2 DIP
  between rows
- an icon is 14 DIP, 8 DIP in from the row's edge, with 7 DIP to the label
- a row's hover fill is rounded at 6 DIP, the card's 10 less the 4 DIP the rows stand inside its
  edge, so the two curves are concentric, as Sonora's `tucked()` radius is. Both corners are
  circles in either corner style, as Sonora's are ([squircles](squircles.md#left-round))
- a separator is a 1 DIP line in the hairline's colour with 3 DIP above it and 4 below, inset
  8 DIP from the row's sides, so it lines up with the icons
- the ink of a submenu's arrow, a check and a shortcut ends about 9 DIP from the row's edge, as
  the ink of the icons at the start begins about 9 DIP from the other
- a submenu opens 80 ms after the pointer comes onto its row, not Chromium's 400 (`show_delay`):
  Sonora opens one at once, and 80 ms still lets the pointer cross a row without opening it
- the shadow is elevation 4, a small one like Sonora's `shadow_md`, for menus and submenus alike

Sonora's rows are 29 DIP with their content 10.5 DIP in from the sides. On 2026-12-13 the user
asked for the same space at the sides as above and below ("сделай одинаковые паддинги сверху и
снизу во всем меню. то бишь уменьшить горизонтальные чтобы были как вертикальные"), so the rows
are a pixel taller and the 14 DIP icon stands 8 DIP from every edge of its row.

Two things stay apart from Sonora's. Its text is the Inter it embeds, which the desktop may not
have, and the menus keep the system font; the user chose on 2026-12-14 to keep it, and Zelium's
palette, rather than bundle Inter. Sonora's 14 DIP is set in Inter, and the desktop's fonts (Noto
Sans on KDE, DejaVu Sans elsewhere) are wider, so at 14 they read a size larger than the rest of
Zelium. The menus take 13 DIP, the size of the tabs, the sidebar, the address field and the WebUI
menus. Its card is 82% opaque over a blur of what is under it. A menu here is a window of its
own, so the blur has to come from the desktop's compositor: with "Frosted glass" on and a
compositor that blurs behind a popup (`ext-background-effect-v1`), the card is 82% opaque over
that blur, and elsewhere it is opaque, as Sonora's is with blur turned off
([Frosted menus](glass.md#frosted-menus)).

The hairline is drawn by `MenuCardBackground` in `menu_scroll_view_container.cc`, which replaces
the bubble's background: the fill, then a stroke in `kColorMenuBorder`. The bubble border itself
draws only the shadow. The card is drawn in the canvas's pixels, read from its matrix: its edges
are rounded to whole pixels and the stroke is 1 DIP rounded to whole pixels, a half rounded down
as GPUI rounds Sonora's (1 pixel at 1×, 1.25× and 1.5×, 2 at 2×), so the hairline stays sharp at a
fractional scale.

`MenuItemView::PaintBackground()` draws the hover fill itself, anti-aliased, where
`NativeTheme::PaintMenuItemBackground()` left the corners stepped. Under the GTK or Qt theme the
native theme still paints it.

Arrows and checks are lucide glyphs in a 14 DIP box at the row's end, and their ink does not fill
the box: the chevron's ends 4.7 DIP inside it, the check's 1.75. Each box moves out by that much
less 1 DIP, rounded (`GetInkTrim()`), 4 DIP for the arrow and 1 for the check, so their ink ends
where a shortcut's does. In RTL the layout mirrors the box and the arrow flips with it.

A check sits where a submenu's arrow does, and a radio item shows the same check while it is
chosen and nothing otherwise, as Sonora draws one "✓" for both. A box or radio item therefore no
longer takes a column at the start of the menu, and its icon stands in the column of the other
icons (`menu_item_view.cc`, `submenu_view.cc`). The width of the check counts towards the row's
trailing text, so a label never runs under it.

## Shortcuts

A shortcut is drawn as its keys rather than as Chromium's text ("Alt+Left Arrow"), which made
some menus wide. The user asked on 2026-12-13 for icons in place of key names ("не пиши left arrow
в шорткатах. надо иконки для этого использовать"). Keys with a symbol on keyboards are lucide icons
at 12 DIP: Shift (⇧), the arrows, Enter, Backspace, Tab and Space. Ctrl, Alt and Super stay words,
as Windows and Linux keyboards print them and as Sonora names them on Linux. The Mac's ⌃ and ⌥
mean nothing there. The words are Chromium's own `IDS_APP_*_KEY`, so they are translated, and
other keys take the name Chromium gives them ("Z", "F5", "Esc"). Keys stand 4 DIP apart with no
"+" between them: "Ctrl ⇧ V", "Alt ←". `GetShortcutKeys()` in `menu_item_view.cc` builds them
from the item's accelerator, and the item's trailing width counts them.

The column is quieter than the labels and lines up with them (2026-12-14):

- names are the label's font at 12 DIP, regular (the label's weight where that is lighter), in
  `muted_foreground`, and they stand on the label's baseline rather than centred on their own
- the icons of keys are 12 DIP, centred on the height of the names' capitals. Lucide leaves up to
  2 DIP of empty box beside an icon's ink, so each icon is trimmed to about 1 DIP on either side,
  the room a letter keeps (`GetInkTrim()`), and the gap between keys looks the same whether a key
  is a word or an icon
- the colour stays muted under the pointer; Chromium turned it into the selected colour. On a
  fill the GTK or Qt theme or a delegate picks, which may be strong, it still does
- the column stands 24 DIP after the longest label, not 8, so labels and shortcuts read as two
  columns (`SubmenuView::CalculatePreferredSize()`). A menu with only checks and arrows keeps 8

## Shorter labels

Some of Chromium's labels name what the menu already says, or carry user text. The user asked on
2026-12-13 to shorten them ("в этом меню вообще надо подрезать этот текст ... например просто
'Manage search...' пройдись по другим широким меню и почини такие места"). Zelium's own strings
(`IDS_ZELIUM_MENU_*`) take their place:

- address field: "Manage search…", and "Paste and go" or "Paste and search" without the up to
  50 letters of the clipboard they quoted
- page: "Open link in incognito", "Translate selection", "Search image", "Search part of page",
  "Search video frame", "Create QR code", "Copy link to highlight"
- tab: "Move to another window", "Move to new window", "Add to new group", "Add to group", "Add
  to split view", "Split with current tab", "Move into split view", without the "tab" or "tabs"
  Chromium's carry

`zelium::UsesShortMenuLabels()` (`chrome/browser/ui/zelium_menu_labels.h`) applies them, and the
short omnibox placeholder, while the browser speaks English or a language zelium translates them
into (`docs/translations.md`): cs, de, es and es-419, fr and fr-CA, it, ja, ko, nl, pl, pt-BR, ru,
tr, uk, vi, zh-CN, zh-HK and zh-TW. It goes by the language of the ICU locale, so a regional
variant counts with its language, except Portuguese, where only Brazil's does: pt-PT has no
translation of them and keeps Chromium's labels, as every other language does, rather than turn
English. The labels that quote a selection in the page's menu ("Search with …", "Go to …")
already cut it at 24 letters and stay.

## Colours

Without a theme the user picked, the same condition as Zen's default colours elsewhere
(`zelium_color_mixer.cc`), menus take Sonora's palette in dark and light: `popover` for the card,
`border` for the hairline and separators, `secondary_hover` under the pointer, `secondary_active`
on a highlighted item, `popover_foreground` for text and icons, `muted_foreground` for what is
disabled and for shortcuts, which stay muted under the pointer. An extension, GTK or Qt theme
keeps Chromium's menu colours, which follow it, with Sonora's geometry. `kColorMenuBackground`
also colours the renderer's `<select>` popups, so they follow.

## Icons

The icons are lucide's, the set Sonora uses, at its stroke of 2 on a 24 unit canvas.
`menu_icons.cc` holds them as `gfx::VectorIcon` paths, converted from lucide-static 1.91.0's SVGs
by `scripts/menu_icons.py`: every element becomes absolute commands of one stroked path, and a
shorthand curve gets its reflected control point written out. Rendered back to SVG, every icon
matched the original pixel for pixel. To add an icon, add it to the script's `ICONS` and run it on
the package's `icons` folder, as its docstring shows. Vector icons have mitred joins where lucide's are round, which at 14 DIP is a tenth of a
pixel. Back, forward, undo, redo and the submenu arrow flip in RTL. Lucide's licence is
`LUCIDE_LICENSE` next to them.

Being vector icons, a menu item recolours them as it does Chromium's own: muted while disabled.
Icons, checks and arrows take the label's colour, in every state, as Sonora's do. Chromium drew
them in a lighter colour derived from the label's (`CalculateColors()`), which greyed the icon
of the row under the pointer.

Every menu's items have icons (asked for all of them on 2026-12-16), in one of two ways.

A command of Chromium's, an `IDC_*` id of `chrome_command_ids.h`, has one icon in whichever menu
shows it. `zelium::GetCommandMenuIcon()` (`chrome/browser/ui/zelium/command_menu_icons.cc`) maps
the commands, and `ChromeBrowserMainExtraPartsViews::ToolkitInitialized()` hands it to views at
startup (`views::SetMenuIconResolver()`). `MenuModelAdapter` asks it for every item whose model
gives no icon, as it builds a menu and when the model says an item's icon changed, so a favicon, a
group's colour, an extension's or a policy's icon, and one a menu sets itself, stay. This covers,
with no change to them:

- the window's system menu, an app window's too: minimize, maximize, restore, new tab, reopen
  closed tab, bookmark all tabs, name window, task manager, the title bar and the sidebar's side
- the bookmark bar's menu and the bookmarks' menus, the reload button's (normal, hard and empty
  cache), the New Tab button's (new tab, new tab in group, new group, new split view), the media
  button's and the vertical tab strip's
- the spelling options submenu and the spelling suggestions, the reading list's open items

The page's menu runs `zelium::SetCommandMenuIcons()` at the end of
`RenderViewContextMenu::InitMenu()`, which puts the same icons over those Chromium gives a few of
its items, so no Material icon stands beside lucide's there. The commands' ids start at 33000; the
ids menus give their own items (`1` up, a `MenuEntries` enum, `3201` for the workspace items) match
none. 26 string ids of `components_strings` have the number of a mapped command, all of them
strings of dialogs and WebUI pages, none a menu's command id (checked 2026-12-16 against every
`IDS_*` of the build).

A menu with ids of its own sets its icons where it builds its items:

- a tab's menu in `TabMenuModel`'s constructor, through `zelium::SetTabMenuIcons()`, the menu of
  normal tabs, Essentials and workspace items alike, and the items of Close multiple, the one
  submenu it walks into: the others number their items on their own. Pin and mute show what they
  will do: a pin or a crossed pin, a speaker or a muted one. Add to Essentials and Remove from
  Essentials take lucide's grid-2x2-plus and grid-2x2-x, the grid of tiles they fill, since Pin in
  the workspace stands right above Add to Essentials with the pin; a window without Essentials
  keeps the pin for Pin and Unpin. "Remove from Essentials" keeps the danger colour. Close
  multiple takes lucide's copy-x, which Close other tabs had until 2026-12-16, and Close other
  tabs list-x, so the two don't share one
- a text field's own items (undo, cut, copy, paste, delete, select all, emoji) in
  `Textfield::UpdateContextMenuContents()`, and the address field's items (paste and go, send to
  your devices, manage search engines, always show full URLs) in `AddOmniboxSpecificItems()`.
  "Paste and go" is a dynamic item whose model asks its delegate for the icon, so
  `OmniboxContextMenuMixin` answers `GetIconForCommandId()`. That is a change to a header some
  45 files include, the one place this patch adds to a header
- a label's (copy, select all) and a scroll bar's, whose arrows follow the bar's direction
- a workspace's (change name, change icon, unload, unload others, create, delete), and the
  workspaces in it and in a tab's Move to Space: a workspace's emoji stands in the icons' column
  rather than before its name, drawn as text by `views::GetTextMenuIcon()`, and a workspace
  without one has lucide's small circle, as the switcher's dot (`zelium::GetWorkspaceMenuIcon()`),
  so the names line up. Lucide's layers would have read as "Create space" beside it
- the New Tab row's (new tabs at the top or the bottom, hide)
- an extension's (its name, site access and its choices, pin, options, remove, manage, view web
  permissions, inspect popup, side panel, rate) in `ExtensionContextMenuModel::Init()`. The items
  an extension adds have none, and an item a policy sets keeps the policy's icon
- a download's, in each of its seven states, in `DownloadUiContextMenu::GetMenuModel()`: "Open"
  shows a file, or a file with a clock while it opens once done. The policy's item keeps its icon
- the reading list's own items (mark as read, mark as unread, delete)
- Move to another window and Add to group: a plus for the new window or group, a window for each
  window; groups keep their colours
- the bookmark editor's (edit, delete, new folder)
- split view's, the swap menu's and the mute menu's, whose items follow the layout: close the left
  or the top view, show stacked or side by side, swap the left or the top view
- a pinned toolbar button's pin, unpin and customize toolbar, by the item's action; the action's
  own items keep the action's icons
- the back and forward menus' "Show full history"; the history keeps its favicons

Items with no icon still: the items an extension or DevTools add to the page's menu, which name
no command of Chromium's, and the app menu, which keeps Chromium's Material icons and has a few
items without one. Items a policy sets keep Material's building at 16 DIP, as Chromium draws it.

Not done from Sonora's menus: the hover fill fading out after the pointer leaves and a row shrinking
while it is pressed.

## A tab's menu

A normal tab's menu (`TabMenuModel::Build()`) has four groups, since the user asked for a compact
one on 2026-12-16. It had six groups and up to 22 items before, and ran past the bottom of a window
of normal height with a scroll arrow:

1. Reload (Ctrl R), Duplicate, Copy URL, Mute tab or Unmute tab
2. Pin or Unpin in the workspace, with Reset Pinned Tab and Replace Pinned URL with Current for a
   pinned one (`docs/workspaces.md`); Add to Essentials (Pin or Unpin in a window without
   Essentials, with Helium's Return to pinned URL and Use current URL as pinned URL for a
   persistent pin); Add to split view (Split with current tab on another tab, Move into split view
   while the active tab is in one, Arrange split on a tab of a split); Rename…
3. Add to new group or Add to group, Remove from group, Move to Space (with two workspaces or
   more), Move to new window or Move to another window
4. Close (Ctrl W), and Close multiple, a submenu of Close other tabs, Close tabs above and Close
   tabs below: to the left and to the right in a horizontal strip, the two swapped in RTL

A tab in a window with two workspaces has 13 items. Items an extension adds for the `tab`
context, and Chromium's Gemini items, which Helium never shows, get a group of their own before
the last.

Left out, as asked: New tab below (the New Tab row and Ctrl T open one), Mute site (it stood under
Mute tab with the same icon), Helium's Hibernate and Hibernate other tabs, alone between two
separators (the Essentials menu has Unload, a workspace's menu Unload Space and Unload All Other
Spaces), Add to reading list and Send to your devices. Chromium's items that focus a tab group,
behind flags that are off, stay in the third group.

Close multiple is left out when none of its items would close a tab, as for the only tab of a
window, and an item that would close none is disabled, as Close tabs above on the first tab. Its
command, 3001 (`zelium::kCloseMultipleTabsCommandId`, `tab_menu_icons.h`), is one TabStripModel
doesn't have, so `TabMenuModel` answers for it itself; the items in it are TabStripModel's commands
and run through the menu's delegate as before (`zelium::AddCloseMultipleTabsItem()`). The
workspace's items are added in their groups by `AddWorkspacePinItems()`,
`AddWorkspaceRenameItem()` and `AddMoveToWorkspaceItem()` (`workspace_tab_menu.h`).

The menu of an Essential (`docs/essentials-behaviour.md`, "Context menu") and of a web app are
built apart and keep their items. `patches/helium-removals` lists the lines of Helium's items
that moved (Copy URL, Mute tab, the pinned URL items, Close tabs to the left, now in Close
multiple) or went (Hibernate).

## The sidebar's menu

A right click on the sidebar's empty room (below the last tab, between the tiles and the tabs,
beside the workspaces' dots, on the "+" that adds a space, and the empty part of the toolbar's rows
in the strip, such as beside the extensions) opens a menu of the sidebar, added on 2026-12-14.
Before, the room below the tabs gave the window's menu and the rest none; the toolbar's rows kept
the window's menu until 2026-12-16. Its four groups:

- New tab (the powerbar), Reopen closed tab, New split view. The last is off while the active tab
  is already in a split, and its label is Chromium's "New split view with current tab" in a
  language zelium doesn't translate ([Shorter labels](#shorter-labels))
- Create space, off in a window without workspaces
- Hide sidebar (or Show sidebar while the sidebar is hidden), Sidebar on the right, Toolbar on top
  and Tree-style tabs (the last three are checks). Hide/Show sidebar is a plain action item so its
  Ctrl+S shortcut aligns flush-right with the tab shortcuts above; Ctrl+S appears while "Use Ctrl+S
  to hide and show the sidebar" is on, asking `IDC_CTRL_S_SHORTCUT` when `IDC_TOGGLE_VERTICAL_TABS_COLLAPSE`
  has none. Its icon is the panel on the sidebar's side; Sidebar on the right takes the two arrows,
  so that no two items share an icon
- Customize toolbar, Sidebar settings (the Appearance page, where the sidebar's settings are) and,
  last, Settings: the browser's settings, Chromium's `IDC_OPTIONS` with the app menu's label
  (`IDS_SETTINGS`, translated by Chromium) and its Ctrl+, shortcut. The two settings items differ
  at a glance by their icons: Settings and Customize toolbar take the gear and the pencil of the
  app menu's Settings and Customize Chrome, and Sidebar settings the sliders

Tabs, Essentials, a group's header, a workspace's header, its dots and its "…", the New Tab row
and the buttons of the toolbar keep their own menus: they take the right click before the strip
sees it. A view of the toolbar that takes no right click (a button without a menu of its own)
shows no menu. The empty part of the toolbar's rows in the strip still moves the window on a left
drag and has the sidebar's menu on a right click, as the room below the tabs does. The bar with the
window buttons, open over a floating strip, and the toolbar on top keep the window's menu.

The menu is the strip region's `ContextMenuController`, which a right click reaches when no view
under the pointer takes it. That alone misses the room below the tabs: the strip calls it caption
(`VerticalTabStripRegionView::IsPositionInWindowCaption()`), so it moves the window. On Linux a
right click on caption does what the desktop does on a title bar (`WindowEventFilterLinux`), and
for its menu asks the frame's `BrowserWidget` for the window's menu; no view sees the click.
`BrowserWidget::ShowContextMenuForViewImpl()` asks `zelium::ShowSidebarContextMenuAt()` first,
which shows the sidebar's menu when the view under the point is in the strip and not one of the
toolbar's views (`zelium::IsSidebarToolbarCaption()` is false there, true on the rows' empty part
and null off the toolbar). A desktop set to do something else there does that below the tabs and
on the toolbar's empty rows too.

The menu is built afresh each time it opens, so its checks and enabled items are those of that
moment. It holds the strip as a tab's menu does (`ExpandOnHoverLock`), and a strip that floats,
hidden or in zen mode, stays out while the menu is open
(`zelium::HoldZenModeSideChromeReveal()`, [`sidebar-hide.md`](sidebar-hide.md)): the menu takes
the pointer, and may reach past the card or out of the window. The hold goes before the chosen
command runs, as Views runs it before it says the menu closed, so Hide sidebar does not find the
strip held. The menu belongs to the strip region and goes with it; an open menu closes with the
window.
