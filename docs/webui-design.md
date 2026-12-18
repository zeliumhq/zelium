# WebUI design

Patch `webui-design` (called `webui-shadcn` until 2026-12-12), new files in
`chromium/ui/webui/resources/` and next to the pages they change. The mockup is
[`design/webui.html`](../design/webui.html).

chrome://settings, chrome://history and chrome://downloads drop Material for zelium's own design:
Linear's structure and density over a neutral palette, and a few habits of Sonora's settings. It
started from shadcn/ui's components and has since become zelium's own, which is why nothing in the
code is named after shadcn any more. The user asked for shadcn/ui on 2026-12-11 and the same day for "Linear +
shadcn, fully, without the extra captions", with Sonora and Linear as the references. The mockup
was agreed before the pages were changed.

## Tokens first, then components, then pages

The look is set in three layers, so that a page nobody touched still looks right.

- `cr_elements/zelium_tokens.css` holds the tokens (`--zl-background`, `--zl-foreground`,
  `--zl-border`, `--zl-primary`, the radii, the control and row heights, the shadows) for light
  and dark, and the Inter font. `cr_shared_vars.css` imports it, so every WebUI has them.
- The cr_elements controls read the tokens directly: cr-button (a plain one is the outline
  button, `.action-button` the primary one), cr-toggle (Switch), cr-checkbox, cr-radio-button,
  cr-input, `.md-select`, cr-search-field, the toolbar's search field, cr-dialog, cr-action-menu,
  cr-tabs, cr-chip, cr-toast, cr-tooltip, cr-slider, cr-link-row and the nav menu items. This
  changes them in every WebUI, chrome://extensions and the side panels included.
- A page that sets the `zelium-ui` attribute on its `<html>` also gets Chromium's `--cr-*` and
  `--color-*` variables mapped onto the tokens. The colors of the browser's color pipeline
  (chrome://theme/colors.css) are `:root` rules; the mapping is `html[zelium-ui]`, which outranks
  them and cr_shared_vars' `html` whatever order the sheets load in. Settings, history and
  downloads set the attribute. Another page joins by setting it.

Page styles that use those variables follow without a change. What is left per page is the
structure the shared parts don't have, and the few stylesheets that write Material colors or sizes
directly.

## Settings

- The sidebar is one column: cr-toolbar with the `stacked` attribute (the title over a full-width
  search field) above settings-menu, and the page scrolls beside it in a 680 px column, 40 px
  under the top and 48 px in from either side (24 and 20 px below 980 px). Below 980 px
  the toolbar runs across the top and the menu moves to the drawer, as before. The title is 18 px,
  weight 600, 12 px under the top; the field is 10 px under the title and 6 px over the menu, and
  its search icon and text stand where the items' icons and names do (`zelium_toolbar.css`). The
  user found the header "crooked, scattered" on 2026-12-13, with a 15 px title and the field's
  icon 3 px and its text 1 px further in than the items' ("почини здесь паддинги ... оно как-то
  криво косо выглядит. в рассыпку. и сделай тайтл Settings чуть больше").
- The menu's items, and the items of menus (cr-action-menu), have a link's pointer; the user asked
  for it on 2026-12-13 ("на пунктах меню чтоб курсор был как будто на ссылке"). Other buttons and
  rows keep the arrow.
- The menu has more tabs than Chromium's pages, in areas named by eyebrows (sentence case, 12 px,
  weight 500, `--zl-faint`): Browser (General, Search engine, Downloads, Languages, Profiles), Look
  (Appearance, Accessibility), Safety (Privacy, Site settings) and Advanced (Performance, System,
  Reset settings), with Extensions and About at its foot. The areas were Privacy and System until
  the user pointed out on 2026-12-12 that each repeated the item under it. No area name repeats a
  word of its items. `getZeliumAreas()` in `zelium_tabs.ts` defines them. A tab can hold several
  of Chromium's pages, which settings-main shows one after another (General is On startup and
  Default browser). Each item has an outline icon
  from the `zl:` set in `cr_elements/icons.html.ts`. The area names are
  `IDS_SETTINGS_ZELIUM_MENU_GROUP_*`.
- An item may have a shorter name than its tab's title where the area's name says the rest:
  Privacy and security is Privacy under Safety (`IDS_SETTINGS_ZELIUM_MENU_PRIVACY`), since
  Chromium's Russian "Конфиденциальность и безопасность" ended in an ellipsis in the sidebar
  (2026-12-15). The page keeps the full name as its heading, where there is room for it and no
  area name says the rest, and its section's title, which repeats the heading, stays hidden.
- An item's name stays on one line and ends in an ellipsis where the sidebar is too narrow for it,
  as a long translation can; the item then shows the whole name in its tooltip, set as the
  pointer comes over it (`zelium_settings_menu.html.ts`). The
  menu keeps the sidebar's width: Chromium's `min-width: fit-content` on `#menu` widened it to
  its longest name and put a horizontal scrollbar under the sidebar (seen 2026-12-15).
- settings-main shows the tab's title as an h1. A section whose title repeats it hides its own and
  stands close under it, except while search results from several pages are listed
  (`zelium-searching` on `<html>`). Other sections show their title as an eyebrow (sentence case,
  13 px, weight 600, `--zl-muted-foreground`) with 24 px above it and 6 px between it and its
  card. The first group stands 14 px under the page's title. The space is the
  section's padding, since pages also give settings-section `.cr-centered-card-container`, whose
  margin would win over the host's. A subpage has its title with a back button before it.
- A row is its name and its control. `zelium_hints.ts` walks every settings page and puts each
  description (`.secondary`, `.cr-secondary-text`) behind an info mark appended to the end of the
  name's text, so the mark stays on the name's line. The description itself opens as a popover
  tooltip; its links work from the keyboard only (Tab from the mark), as the pointer goes through
  the tooltip (below). Values, list entries and
  empty-list notes stay in sight (the `KEPT` selectors), and so do the counters of the Delete
  browsing data dialog.
- Tooltips take no pointer events and go as the pointer leaves their mark or icon, onto the
  tooltip too: one that stayed while the pointer was on it covered the row under it (the user,
  2026-12-13, "чтобы при наведении на толтип оно не оставалось на экране, а пропадало"). A hint
  mark's opens at once and goes 120 ms after the pointer leaves. cr-tooltip, as on the icon of a
  setting an extension or a policy controls, opened after 500 ms with a fade of 500 ms and went
  600 ms after the pointer left with another 500 ms ("пиздец, как долго показывается и пиздец,
  как долго убирается"); now 150 ms and a fade of 120 ms, and 80 ms and a fade of 100 ms
  (`cr_tooltip.ts`, `cr_tooltip.css`).
- A description that opens a block of a subpage, such as a site settings page's explanation
  above its Default behavior group, is about the page and goes behind the mark after the page's
  title. The note under Default behavior goes behind the mark of that heading.
- Pages changed for the rule: the third-party cookie options carry their bullets as the
  description of the radio button instead of an expanding list, the cookie exceptions list has its
  description behind the mark of its heading, and the CPU performance tier override is one row
  with the processor and its tier in the tooltip. Insecure content's description and its default
  are one tooltip. The cookie exceptions list takes `heading-above`, which drops site-list's own
  header row and puts its Add button on the line of the page's heading.
- The Polymer pages of site settings include the `md-select` module from
  `settings_shared/md_select.css`, which now carries the same select as `md_select_lit.css`.
- Chromium's Material icons draw as lucide outlines on `zelium-ui` pages: the most used ids of the
  `cr` and `cr20` iconsets are swapped for their `zl:` twins in `icons.html.ts`, and the `.icon-*`
  mask classes of `cr_icons_lit.css` point at `--zl-icon-*` data URLs in `zelium_tokens.css`.
  The policy and extension indicators and the narrow layout's menu button are among them. The
  search bubble that counts hits in a hidden subpage is a small primary badge at the end of the
  row it counts for, before the row's arrow, instead of below it over the next row. A disabled
  primary or destructive button looks like a disabled outline button.
- Every group of rows sits in one card: the `--zl-card` surface with a 1 px `--zl-card-border` edge,
  `--zl-radius-lg` corners and a `--zl-row-border` hairline between its rows. The user found the
  rows floating on the page "falling apart" on 2026-12-11, worst in dark, and the cards replace
  that. The pages are Chromium's, so `zelium_cards.ts` sorts the children of every
  settings-section and settings-subpage into rows and headings (an h2, or a row holding one and at
  most a button and a description) and marks the rows with `zelium-card` (`first`, `last`, `more`
  for a row that carries on the one above, such as the options a toggle opens, and `block` for a
  custom element that would draw inline). A sheet it adopts into every shadow root draws the cards
  from those marks. A heading between two runs of rows becomes the eyebrow between two cards, so a
  subpage such as Network and security has a card per block. A child that holds headings among
  its rows gives its children instead, empty dividers are hidden, and an element with
  `zelium-no-card` stays out of the cards. The marks follow the pages through a mutation observer
  and a resize observer on each container. A divider it hid stays a divider while it is empty:
  until 2026-12-13 the next pass left it out as unseen, took the mark away, and the divider drew
  again, 1 px, which the resize observer saw. The rows under the Speed card's divider shook by
  1 px every frame, which the user saw on Override CPU performance tier.
- A row is 44 px for one line of text: its 20 px line has 12 px above and below it, and its
  content keeps the same 12 px from the card's edge (`--zl-row-height`,
  `--cr-section-vertical-padding`, and `--cr-section-padding`, set on settings-ui), so a row's
  name stands in an even corner. A control is 28 px (`--zl-control-height`: buttons, selects,
  text fields, the search fields of subpages, tabs), with 8 px above and below it in a row, and its
  corners are 6 px (`--zl-radius-md`). A row's hairline and edges come on top of its 44 px
  (`content-box`), so a row whose own min-height makes it, as System's proxy row, is as tall as
  the rows around it; it was 1 to 2 px shorter. The hover and pressed fills of a row cover it from
  edge to edge and the card's corners clip them, so the first and last rows round with the card.
  Chromium's vertical separators before a row's button are gone.
- Everything in a card keeps the same 12 px on both sides, which `zelium_cards.ts` and
  `zelium_page_styles.ts` enforce where Chromium's markup does not: the options of a radio group
  (settings-radio-group, cr-radio-group) take the padding themselves, since the group is a card
  row with none, and the hairline between them runs across the whole card and skips a hidden
  first option; a list's empty note (`.list-frame`) takes it instead of Chromium's 32 px indent,
  and a note that is a card of its own, as the search engines page's "Other saved search engines
  will appear here", takes a row's 12 px above and below too (it was a 20 px strip); a row's
  arrow (cr-link-row, `.subpage-arrow`), external-link mark and expand chevron are pulled out by
  the whitespace inside their 16 px glyph, so the stroke ends on the line the toggles, selects
  and buttons end on; All sites' sort select has a row's height instead of touching the card's
  edge; and a radio's disc is 12 px from its name in the expanding radios as in the plain ones.
- The Theme and Toolbar rows' buttons stand 8 px apart, 12 px after the link's external-link
  mark. In the Toolbar card the button ends on the rail, where the switches under it end. The
  Theme row is a card of its own, so nothing under it holds the rail: its buttons keep 8 px from
  the card's edge, the 8 px they have above and below, and sit evenly in its corner. Selects
  stay on the rail, in line with the switches of their cards.
- History of the rail: before 2026-12-16 the rows kept 16 px, the location page's radios sat on
  the card's edge, an empty list's note 32 px in, and an arrow's stroke 5 px short of the edge;
  the user found the settings unattractive ("мне честно говоря не особо нравятся как выглядят
  настройки сейчас"). The rail then went to 20 px, and the same day to 12 px with 44 px rows and
  28 px controls: the user found the side padding far wider than the 11 px above and below a
  row's text, already at 16 px, and the Use GTK and Use QT buttons lopsided, 30 px tall with 6 px
  above and below them but 20 px from the card's edge.
- The page behaves as a native app rather than a document. Labels, rows and buttons take no text
  selection (`user-select: none` on settings-ui), while text fields, the download folder, the
  version on About, the search engines and the site exceptions keep it. Buttons and rows keep the
  arrow cursor, all but the items of the sidebar and of menus (above), hover fills change at once
  without transitions, and a press darkens a button, an icon button, a row or a menu item while it
  is held. The sidebar's search field no longer takes
  the focus when the page opens. Ctrl+F and "/" still focus it.
- Nothing animates when a page changes. The user saw settings pages "unfold" with their bottom
  clipped while they opened (build 74). The sources were cr-view-manager's `fade-in`, `fade-out`
  and `slide-in-fade-in-*` animations, which every `*_page_index` uses to switch between a page and
  its subpages (the outgoing view stays absolutely placed as `.closing` while it fades), and the
  switches of a page that slid on to their saved state as the page drew them. On a `zelium-ui`
  page, cr-view-manager runs no animation, so a tab, a subpage, the way back and search results
  show their final layout at once, and cr-collapse opens and closes at once too, which covers the
  expanding rows such as Additional permissions (they stay expandable, without the 300 ms height
  transition). A switch slides its knob only under the pointer, under the keyboard's focus or when
  the user flips it, so a click or Space still animates it. A click on a row's label or empty
  space slides it too: cr-toggle sets `user-flipped_` when its state changes while a trusted
  click or key event is still being dispatched, and leaves it off for a state the page sets on
  its own, such as a pref that loads after the switch is drawn. Verified in build 76 by script clicks on a sidebar tab, a subpage
  link, a subpage's back button and an expand row, pausing every animation in the document and
  its shadow roots 50, 150 and 400 ms after the click and shooting that frozen frame: no
  animation was running and no view was closing, and the frames show the final layouts, light
  and dark. Build 75, before the switch change, still caught the knob transitions on
  /security. A real pointer click on Site settings lands on the finished page.
- A switch's knob is placed by a transform from the bar's corner, not by `top` and `left`. Blink
  rounds those to whole device pixels, and at 1.25x the 1.5 px gap above and below the knob
  rounded to 2 and 1 on one row and 1 and 2 on the next, which the user saw on 2026-12-12. A
  transform keeps the fraction, so both gaps draw the same.
- No focus ring is left behind by a click. Chromium's pages focus an element by script after a
  click, the back button of a subpage on the way in and the row that opened it on the way back, and
  the browser shows `:focus-visible` on such a focus. `cr_elements/zelium_pointer_focus.ts` sets
  `zelium-pointer` on `<html>` while the last input came from the pointer (and from the start, as
  the page opens from a click elsewhere), and `zelium_tokens.css` clears `--zl-focus-ring`,
  `--zl-focus-ring-destructive` and `--zl-focus-outline` under it. Tab, the arrow keys, Enter,
  Space, Escape and the other navigation keys take the attribute off, so the keyboard sees every
  ring. Text fields draw `--zl-input-focus-ring`, which stays. Controls no longer change their
  border on focus, the ring alone marks it. Settings and extensions start the tracker. Another page
  joins by calling `trackPointerFocus()`.
- Dark is Zen's default dark theme, which the browser's own chrome takes in `zelium_color_mixer.cc`
  (`tab-rows.md`). The settings sidebar is Zen's surface, `#1b1b1b`, the page `#161616` and the
  cards `#1e1e1e` with a `#2c2c2c` edge, so the sidebar of the browser and the sidebar of the page
  read as one surface and a card stands up from the page. Light has a `#f7f7f7` page under white
  cards and an `#efefef` sidebar near Zen's light surface.
- Menus (cr-action-menu) open under their button with a 4 px gap, unless the caller places them. Their items are 13 px on 30 px rows.
- Narrow, the toolbar's bottom border runs under the title as well, the drawer has the sidebar's
  color and the shared overlay, and a subpage's back button stands before its heading on the
  same line.
- Every action that deletes, removes, resets or clears is red. A button that confirms one is
  `cr-button.destructive-button`, a button that starts one is `cr-button.destructive-outline-button`
  (outline, red text), a menu item is `.dropdown-item.destructive` in cr-action-menu, and an icon
  button such as a trash icon is `cr-icon-button.destructive` (red under the pointer and the
  focus). Their focus rings use `--zl-focus-ring-destructive`. settings-simple-confirmation-dialog
  takes a `destructive` attribute for its confirm button. In settings this covers the Delete
  browsing data dialog (both tabs), the Reset settings dialog, Delete in the search engines' menu
  and its confirmation, Remove in the menus of languages, startup pages, always-active sites,
  live caption languages, protocol handlers and site exceptions, the site details' Reset
  permissions and Delete data buttons and their dialogs, All sites' clear and remove dialogs,
  chooser exceptions' reset, Downloads' Clear for files opened automatically and the custom
  avatar's Clear. Pages hidden in zelium (autofill, AI, glic) are not changed.
- Verified in screenshots of the queue's headless build at 1280 px, light and dark: every page of
  the menu, /searchEngines, /cookies, /security, /content/notifications, the Delete browsing data,
  Add site search and Add languages dialogs, search results for "cookies", and a hint opened by
  hovering a mark. Navigation between tabs, deep links into the middle of a tab, subpages and back
  were checked by script. At 900 px the toolbar runs across the top and the menu opens as the
  drawer with the same areas.
- The cards, the tighter rows and the native rules were verified in builds 48 to 59 of the queue
  at 1280x860, light and dark, before and after at the same size. With the real pointer: a click on
  a subpage's back button left a ring on the row's arrow before and leaves none now, the Delete
  browsing data dialog opened from its URL no longer rings Cancel, a click on System in the menu
  leaves no ring, two clicks on a toggle row leave nothing selected or ringed, a hover on the first
  and the last row of a card rounds the fill to the card's corners, and Tab four times rings the
  Interface density select, so the keyboard still sees the focus. Pages: General, Search engine,
  /searchEngines, Downloads, Languages and its Add languages dialog, Profiles, Accessibility,
  Privacy and security, /security, /cookies, Site settings, /content/location,
  /content/notifications, /content/all, Performance, System, Reset, About, Appearance (scrolled
  too), search results for "site" and the Delete browsing data dialog. History and downloads were
  checked with the new tokens and look as before. Not verified: a real double click (the shot tool
  has none, so the absence of a selection rests on `user-select`), the narrow layout below 980 px
  with the cards, and a page with a long site exception list.
- The 680 px column was checked on 2026-12-16 in the dev build at 1440x900, light and dark, by the
  distance from each card row's edges to its leftmost and rightmost painted content (read through
  the DevTools protocol, then in the screenshots' pixels). The location page's radio options
  draw one hairline between them across the card, none under the card's top edge. The Tab height
  select writes 1 and 0 to `zelium.tab_row_style`.
- The 12 px rail, the 44 px rows and the 28 px controls were checked the same day in the same
  way. On System every row is 44 px inside its hairlines and edges, the proxy row too, and every
  name's line box is 12 px from the card's inner edge at the start, the top and the bottom; the
  switches end 12 px from the edge with 12.8 px above and below their 18.4 px track, and the
  arrow's and the external-link mark's strokes end 12 and 13 px from it. In the Theme card Use
  GTK and Use QT are 28 px with 8 px above, below, between and after them, 12 px after the
  external-link mark's stroke, with 6 px corners. Tab height, Window corner radius, Side panel
  position and Toolbar's Reset to default have 8 px above and below and end 12 px from the edge,
  in line with the switches. On 22 pages (every tab of the menu, /searchEngines, /manageProfile,
  /fonts, /security, /cookies, /clearBrowserData, /content/location, /content/notifications,
  /content/all and /syncSetup) every card row is 680 px wide and at least 44 px tall inside. The
  Add search engine dialog's fields and buttons are 28 px.

## Appearance

The Appearance tab shows the browser instead of describing it, after Sonora's Discord page. The user
asked on 2026-12-11 for "more visual settings, as in Sonora's Discord RPC integration", and for the
layouts to shrink to Zen's two: only the sidebar, or the sidebar with a toolbar across the top. The
files are in `appearance_page/`, the strings are `IDS_SETTINGS_ZELIUM_*` in `zelium_strings.grdp`.

The page is one view in groups: the color mode and the theme under the page's name, then Layout,
Sidebar, Tabs, Address bar, Window, Toolbar, Fonts and zoom, and Behavior. Each group is a
settings-section with its own title. Helium's layout radio and the rows that only made sense for
its other layouts are gone. The browser is always the vertical layout (`sidebar-hide.md`), and
`zelium.toolbar_on_top` picks between the two that are left.

- `settings-layout-miniature` is a picture of the window in a layout, drawn in the language of the
  author's `design/layout-settings.html` with only its larger shapes: the window's surface holds
  the sidebar and the toolbar, and the page is a plain card inset in it. The page has no edge of
  its own, only its fill, and its corners are concentric with the window's (the window's radius
  less the even margin around the page), as are those of a part floating in compact mode, whose
  one even edge and shadow fall the same way on all four sides. The user found the earlier page,
  with an edge and a shadow falling down, drew a brighter line along its top. With only the sidebar,
  the sidebar holds the address pill, three plain Essentials tiles and five tab pills with the
  active one filled. With the top toolbar, a bar across the top holds the address pill and the
  sidebar below it starts with the Essentials. The window is measured in units of 1/560 of its
  width, so it reads the same at any card width. It follows the sidebar's side, compact mode,
  where a part that is not pinned floats as a card and the page goes edge to edge, the rounded
  frame, which keeps the page's margin under a floating top bar, and raised tabs, which give the
  active tab and the Essentials an edge and a shadow. The color mode cards draw it in a palette
  of their own (light, dark, or both split on a slant). The user found a scaled down browser too
  busy, plain blocks and bare pills too abstract, and on 2026-12-12 a version with navigation and
  window dots, favicons, a new tab row and a page skeleton too detailed. This is the level
  between the last two.
- `settings-miniature-cards` is a radio group of such pictures with their names, 12 px apart in
  two or three columns. Each picture lies on a mat, a card with a 1 px edge inside it and 4 px
  around the picture, whose corners are the mat's less those 4 px. The chosen one's edge becomes
  a 2 px ring in `--zl-primary`, drawn inside the mat, with a soft shadow under it; the ring
  around the picture used to stand 3 px outside the card, past the column's edge. The arrow keys
  move the choice and only the chosen card is a tab stop. A card only
  chooses the layout. An earlier version let a click on the empty side of the window move the
  sidebar there, and the user found it unclear, so the side is a row of the Sidebar group.
- `settings-pref-chip` is a boolean pref as an outline button with an icon and a short name,
  pressed while the pref is on: its edge goes and it takes a fill of 8% of the text colour, with
  the text in full colour (11% under the pointer, 14% held). An off chip has the input edge, muted
  text and the hover fill under the pointer. The full name goes to screen readers and the description to the tooltip.
  The chips stand under the picture they change, and everything about the window's frame is
  one of them: under the layouts, the frame's "Rounded frame", "System title bar" and "Window
  controls"; under a drawn address field, in two rows, where the field and its address are,
  "Centered bar" and "Centered URL", then what it shows, "Minimal URL", "Loading progress" and
  "Zoom indicator". What hides was two chips under the layouts, "Compact mode" and "Hide the top
  bar too", until 2026-12-17; now it is rows under the chips, the "Compact mode" switch and a
  menu each for the sidebar and the top bar (Never, In compact mode, Always), which three chips
  can't say ([`sidebar-hide.md`](sidebar-hide.md)). "System title bar" is Chromium's "Use system title bar and
  borders" (`browser.custom_chrome_frame`, `inverted` on the chip, which lights it while the pref
  is off), moved up from a row at the foot of the Window group on 2026-12-13 at the user's
  request (convenient settings, "нормальные настройки удобные"); it shows on Linux only, and the
  layout pictures draw it as a band in the desktop's tone above the window. "Window controls"
  is grey while the system title bar is on, and "Centered bar" and "Hide the top bar" without
  the top toolbar, "Compact mode" while nothing is set to hide in it: a setting that does
  nothing in the state the others make says so instead of going away.
  The chip opens its tooltip itself (`manual-mode`): under the pointer, or for a focus the
  keyboard gave it, and hides it when the pointer leaves, on a press, on blur, Escape, and when
  the window loses the focus or the page is hidden. cr-tooltip's own listeners left it open: a
  click flips the pref and the chip keeps the focus, a pointer moving onto the tooltip kept it,
  and the compact mode chip's tooltip stayed over the pins that came in under it (the user,
  2026-12-12, "тултипы которые блять не убираются нормально"). The tooltip takes no pointer
  events, so it never stands between the pointer and the chip under it.
- The rest are rows. "Sidebar on the right" opens the Sidebar group, and the cards draw the
  sidebar on the side it says. What a picture cannot show is a row too: the hidden sidebar at the window's edge (the
  `vertical_tabs.expand_on_hover` pref, under a new name), the dimmed tabs and Essentials, the
  corner radius, fonts and zoom. The color mode is three cards, each a window in its palette.
- "Tab height" opens the Tabs card: a row with its description behind the (i) mark and a select,
  Comfortable or Compact, that sets `zelium.tab_row_style` (0 and 1, `tab-rows.md`). Comfortable
  is the default and has the taller rows. Compact has the rows zelium had before. The user asked
  on 2026-12-11 for a tab size setting, then on 2026-12-12 for two named presets instead of
  pixels, and for no mention of Zen anywhere in the page. Until 2026-12-16 the two presets were
  pictures of the sidebar's tab pills under an eyebrow of their own, which left "Raised tabs"
  alone in a card under them; two pictures that differ by 7 px of row height said less than the
  preset's name, so it became an ordinary row. A row for the
  sidebar's width was there for a few builds and is gone at their request: the width is set only by
  dragging the sidebar's edge.
- "Raised tabs" follows Tab height and sets `zelium.tab_depth`, on by default: the active tab and
  the Essentials get an edge and a soft shadow. The layout pictures follow it.
- "Tree-style tabs" follows it and sets `zelium.tree_tabs`, off by default: tabs opened from
  a page nest under it, with lines between them, and can be folded.
- The pictures stand on the page beside the shell's cards of rows, in the same language: a 1 px
  edge in `--zl-card-border`, the desktop in the card colour with 6% of the text colour, the
  window in the card colour. The address bar's stage is a mat like theirs, its drawn field on an
  88 px desk 4% darker (lighter in dark) than the card. A card's focus
  ring is an outline in `--zl-focus-outline`, which clears while the last input came from the
  pointer, so a click chooses a card without ringing it and only the keyboard rings it.
- Settings search still finds everything, since the chips' and rows' names are text in the page.
  The address field's picture is `no-search`. While a query is on, the page's index hides the
  groups of the Appearance view that hold no hit.

Verified with the queue's screenshots in light and dark at 1280 px and at 560 and 600 px, with JavaScript
in the spec that clicks and reads the prefs back with `chrome.settingsPrivate.getPref`: a click on
the second card sets `zelium.toolbar_on_top`, ArrowRight on the chosen card moves the choice and
the focus, the chips flip their prefs, the "Sidebar on the right" row flips
`helium.browser.vertical_right_aligned`, and the diagrams follow the layout, the side and
compact mode with and without the toolbar on top. A click on the Dark card turns the page dark. A search for "corner" highlights the
corner radius row. At 560 px the cards shrink with the column, and the column overflows the window
by 6 px because Chromium's `.cr-centered-card-container` keeps a `min-width` of 550 px.

With the shot tool's real pointer and keys, in light and dark: a card under the pointer darkens its
edge and name, ArrowRight from the chosen card rings the next one with the focus ring, a chip
under the pointer opens its tooltip on one line, Tab between chips shows their focus ring, the
(i) tooltips of the rows open whole, the rows take the shared rounded hover fill, and the corner
radius select opens its list.

In build 50 the "Tree-style tabs" toggle reads off on a fresh profile
and a click writes true to `zelium.tree_tabs`.

The pictures as they are now were checked in build 68 in light and dark: both layouts, compact
mode with only the sidebar on the right and with the top toolbar and the rounded frame, and the
color mode cards. A click on "Raised tabs" writes true to `zelium.tab_depth` and the
layout pictures raise their active pill. Hover and the keyboard focus ring were checked on the
cards in build 65, and the cards' code has not changed since. The silhouettes before them were
checked in builds 44 and 45 in light and dark: both layouts, the sidebar on the
right, compact mode with and without the toolbar on top (the floating sidebar and bar keep their
pills), the color mode cards in their own palettes, a card under the real pointer and the focus
ring after ArrowRight. The page without its edge was checked in build 74, in light and dark, at 100% and
at 125% zoom (CSS zoom on the document, since the shot tool fixes the device scale at 1).

Not verified: the real browser following each pref, which is the C++ side's work.

## Extensions

chrome://extensions joins the design. The user found on 2026-12-12 that it still had Chromium's
grey palette beside the finished pages: `extensions.html` lacked the `zelium-ui` attribute, so
neither the `--cr-*` nor the `--color-*` variables reached the tokens. The files are in
`chrome/browser/resources/extensions/`, in the `webui-design` patch.

- `extensions.html` sets `zelium-ui`, so the page, the search field, the toggles, the buttons and
  the menus take the tokens and the shared controls of settings.
- The sidebar is a 248 px column of `--zl-sidebar` with its edge, as wide as settings', and the
  toolbar's title stands over it on the same surface (`--cr-toolbar-left-*` in `toolbar.css`). A
  hairline closes the toolbar over the page only. With Developer mode on, the drawer of Load
  unpacked, Pack extension and Update keeps the sidebar's column going. It is a 44 px row, its
  28 px buttons with 8 px above and below and 8 px between them, and they start where the page
  does, the list's 32 px gutter past the sidebar, under the search field's start. Narrow, the
  toolbar and the drawer run across the window as before.
- An extension's card is a settings card: `--zl-card`, a 1 px `--zl-card-border` edge,
  `--zl-radius-lg` corners and no shadow, and everything in it keeps settings' 12 px rail
  (`zelium_item.css`): the icon stands in the top corner 12 px from both edges, the name's line
  12 px under the top, Details and Remove in the bottom corner 12 px from both edges, and the
  toggle and the description end 12 px from the side. The text keeps 20 px after the 36 px icon,
  which clears the source badge hanging off the icon's corner; the badge of a Helium component
  keeps its color with a ring of the card's color around it. Details and Remove are outline
  buttons, the toggle sits at the end of their line, and the name over the cards is the page's
  22 px heading.
- The details page and the keyboard shortcuts are one card each on the page, rows parted by
  hairlines as in settings, on the same 12 px rail (`--cr-section-padding` and
  `--cr-separator-line` are set on the manager), and the last row keeps its own 12 px under its
  text as the card's bottom. A subpage's header (`.page-header` in `shared_style.css`, the details
  page's, the activity log's and the site permissions pages') is a 44 px row whose 28 px icon buttons keep 8 px from
  the card's top and sides, so the back button sits evenly in the corner, with the extension's
  icon 8 px after it and its name 12 px after the icon. The external-link marks of the details'
  rows (Site settings, Extension options) end on the rail where the toggles end, pulled out by
  the whitespace inside the glyph as in settings, and an arrow (Remove extension, the activity
  log) takes settings' rule for its glyph. The keyboard
  shortcuts' title is a 44 px row, and its commands start where its name does and end on the
  rail; they started 4 px past the name and ended 20 px from the edge. The code of an error
  sits in a well of the page's color with a hairline edge in both modes, and a selected error or
  frame takes `--zl-accent` instead of Material blue.
- The details page (`zelium_detail_view.css`, and `detail_view.html.ts` in the patch) gives no
  fact a row of its own that a few words could share. Chromium's had a row for "On" and its
  switch, a "Description" heading over the description, and a 65 px row each for the version, the
  size and the source, mostly empty. Now:
  - The header holds them: the back button and the extension's icon are 28 px squares 8 px from
    the card's corner, the name (15 px, weight 600) beside them and the switch at the end of their
    line, on the rail where the switches of the rows below end. Developer mode's Reload and the
    policy marks stand before the switch, 8 px apart. "On" or "Off" is written only where no
    switch says it (a crashed extension shows Reload in its place); the switch keeps its
    accessible name, its disabled state and its policy mark.
  - The description stands under the name without a heading, muted, wrapped with
    `text-wrap: pretty` and reaching under the switch. Without a description the header is one
    44 px row; Chromium wrote "No description" in a row of its own.
  - The version, the size and the source share the next row, a muted 12 px label over its value,
    32 px apart, the values in tabular figures. With Developer mode on the ID joins them, in the
    monospace face at 12 px, which reads as tall as the 13 px values. A cell that doesn't fit wraps
    to a line of its own, and the ID breaks rather than run out of the card. The row keeps its
    height while the size loads, and "Loaded from" of an unpacked extension stands under the
    cells.
  - The rest (Permissions, Site access, Site settings, the switches, Extension options, Remove
    extension) are the rows they were, on the 12 px rail and parted by hairlines.
- Site access, the permissions and the warnings of an extension that asks for something
  (`zelium_detail_view.css`, `zelium_runtime_host_permissions.css`,
  `zelium_host_permissions_toggle_list.css`). uBlock Origin, the extension the page had been checked
  with, asks for nothing and shows "This extension has no additional site access", so none of
  this had been seen; the user's screenshot of an extension with native messaging and every site
  (2026-12-16) showed the select of Site access on a line of its own 12 px under the title, its
  end on the card's edge, 12 px past the switches, and the prompt and its help mark in the text's
  full color.
  - With the select (an extension that asks for every site), Site access is one row of settings,
    as Allow in Incognito is: the title, the prompt under it as a muted description with the help
    mark 6 px after its last word (14 px, `--zl-faint`, as settings' info marks), and the select at
    the end on the rail, centered on the lines. The section is a grid, and the element's wrappers
    take `display: contents` so their children land in it. The select is as wide as its longest
    choice, at least 160 px. Chromium's 12 px before it and its width of 100% had put its end on
    the card's edge.
  - "On specific sites" lists the sites under the row as rows of the card, from edge to edge with
    a hairline over each, the site on the rail (Chromium indented them 32 px) and its 28 px menu
    button with the end of its glyph's box on the rail; "Add a new page" is the last row and
    closes the section.
  - With switches (an extension that asks for named sites), the description stands muted under
    the title with its help mark after the last word (Chromium set it in full color with the mark
    at the far end of the line, among the switches), and the switches are rows of the card from
    edge to edge, the sites on the rail instead of 32 px in. A site's name dims with its switch
    while the switch above allows every site.
  - A list (the permissions, their details, the inspectable views, the dependent extensions) puts a
    4 px `--zl-faint` dot on the rail, centered on the first line, the text 12 px after it and the
    items 2 px apart. Chromium's disc stood 5 px past the rail, its text 20 px.
  - A warning is a row: its 16 px icon on the rail beside the first line, the text 8 px after it
    with 12 px above and below, and its button (Reload, Repair) the primary one, ending on the
    rail, 8 px from a one-line row's edges. Chromium's 44 px rows left a warning of two lines 2 px
    above and below, and a rule of Chromium's made the buttons blue text; `detail_view.css` no
    longer has it. The banners of the safety check and of the end of MV2 keep the rail too: the
    icon on it, the text 12 px after the icon, the buttons 8 px apart and ending on it; Chromium
    kept 15 px from the edges and left a 2 px strip of the card over the banner.
- The error page is not a card: `error_page.css` does not include `shared_style.css`, so its
  `.page-content` draws nothing and its heading (`#heading`, 40 px with 32 px buttons) stands at
  the top of the page (seen 2026-12-16 with `?errors=` of an extension without errors).
- The page takes the native rules of settings: no text selection outside the version, the ID,
  the values of the details, the errors and the code, the arrow cursor on buttons, no autofocus of
  the search field, and no focus ring after a click (`trackPointerFocus()` in `manager.ts`).

Verified in the queue's headless screenshots at 1280 px, light and dark, with the uBlock Origin
component Helium ships: the list, the list with Developer mode turned on by a real click, the
details page opened by a real click on Details, and the keyboard shortcuts. Not verified: the error
page with a real error, the site permissions pages, the drop overlay, and the narrow layout below
1000 px.

The 12 px rail was checked on 2026-12-16 in the dev build at 1440x900, light and dark, by the
boxes the DevTools protocol reports and in the screenshots' pixels. On the list the icon and the
name's line are 12 px from the card's inner top and start, Details 12 px from its start and
bottom, and the toggle and the description end 12 px from its end, in and out of Developer mode;
the drawer is 44 px with its hairline under it, its buttons 28 px, 8 px from its top and bottom
and from each other, the first at the search field's start. On the details page every row's name
starts 12 px in, the toggles end 12 px from the edge, the external-link marks' strokes end on the
same line, and the back button is 28 px, 8 px from the card's top and start. On the keyboard
shortcuts the title is 44 px inside its hairline, its icon 12 px in, the commands start under its
name and the selects end 12 px from the edge. The site permissions pages and the activity log are
behind features that are off, so their headers were not seen (the activity log keeps Chromium's
16 px after its back button, and its tabs now follow the header without a gap), and neither were
the review and MV2 panels over the list, whose paddings are worked out from
`--cr-section-padding` too.

The details page as it is now was seen on 2026-12-16 in the dev build at 1440x900, dark and light,
with uBlock Origin, in the screenshots' pixels: the back arrow is centred 22 px from the card's
start and top, the name and the description start 84 px in, the header's text has 16 px over it and
14 under it to the hairline, and its switch ends 12 px from the card's end, on the line where the
switches of the rows end. The strip's labels start on the 12 px rail with 15 px over them and 14
under the values; with Developer mode on, the ID joins them on the same line and ends 141 px before
the card's end. The card is 522 px tall where a row for each fact made it 750. Not seen: a long
description, an extension without one, "Loaded from" of an unpacked extension, a crashed, disabled
or policy-installed extension, and RTL.

Site access and the permissions were seen on 2026-12-16 in the dev build at 1440x900 with two
unpacked test extensions loaded by `--load-extension` into a fresh profile, one asking for
`<all_urls>` and six permissions, one for three named sites, and measured by the boxes the DevTools
protocol reports and in the screenshots' pixels. With "On all sites", in dark and light, the
select's border ends 12 px from the card's inner edge on the same pixel column as the switches, the
external-link mark of Site settings and the chevron of Remove extension; the first ink of the
permissions' dots, of the Site access title, of the prompt and of Site settings is on the 12 px rail
at the start; the row is 64 px with the select 18 px from either hairline, and the help mark stands
6 px after the colon. With "On specific sites" (two sites granted), each site is a 44 px row with
the site on the rail and its menu glyph's box ending on it, and "Add a new page" closes the section.
The named sites' switches are 44 px rows on the rail with the description 12 px over the first
hairline; the sites' names dim while "Automatically allow access" is on and take the text's color
when it is off. The warnings and the safety check banner were seen by setting the element's data
from the DevTools protocol, and a prompt of two lines (a Russian string set the same way) keeps the
select centered on the row and ending on the rail. Not seen: extensions' newer site controls
(`enableEnhancedSiteControls`), whose layout stays Chromium's, and RTL.

## History and downloads

Both pages have a 52 px top bar: the title at the left, a 280 px search field at the right and a
ghost button after it. In history the button is "Delete browsing data", which opens
chrome://settings/clearBrowserData as the sidebar's link did. In downloads it is "Clear all"; while
a search hides it, it keeps its room, so the field does not move. Neither page focuses the search
field on load, so a page opens without a focus ring. "/" and Ctrl+F focus it. A text field matches
`:focus-visible` on every focus, so the ring cannot be limited to keyboard focus in CSS.

- History has no sidebar, no drawer and no menu button. The sidebar's other entries lead nowhere in
  this build: "Tabs from other devices" only shows a sign-in promo, since Helium has no Google sync,
  and grouped history (`isHistoryClustersEnabled`) is off. chrome://history/syncedTabs still opens
  by URL. The note of a managed browser, which sat at the sidebar's foot, is a quiet line over the
  list.
- History's days are muted bands with the relative day, the date in muted text and the day's count
  at the far end. A row is 38 px with a hairline under it: favicon, title, muted domain, the time at
  the right. A long title is cut before the domain, which keeps up to 40% of the row. A row is lit
  under the pointer, while the keyboard focus is in it and while its menu is open, and then shows
  its checkbox and menu button. A selected row keeps its tint and its checkbox and darkens under the
  pointer. The empty checkbox has a darker border than an input so it stands out on a lit row. The
  whole list is one bordered card with rounded corners in a centered column at most 992 px wide,
  20 px from the edges when the window is narrower (`--history-column-gutter` and
  `--history-row-padding` in `zelium_shared_vars.css`). The user asked on 2026-12-12 for the list to
  stay in the middle as a container instead of running to the window's edges. The first and last
  rows loaded close the card, so it grows as more history loads.
- A selection does not cover the bar. `cr-toolbar-selection-overlay` floats at the bottom of the
  window as a card: the count, Open, a red Delete and a button that clears the selection. Escape
  clears it too. The confirm dialog opens with the focus on Cancel, so Enter alone never deletes.
- Downloads is a column at most 760 px wide of bordered day groups, each with a band header and its
  count. An item is a 60 px row: a 32 px file tile with the extension as a small tag, the name, a
  muted line under it, and ghost icon buttons at the right. The muted line is the size and host of a
  finished file, or its status ("Canceled", "Deleted") in muted text, or a failure in red. A
  download in progress shows its progress text over a 160 px bar. Pause, resume, cancel, show in
  folder and copy link are quick buttons. Retry is a small outline button. A cancelled or deleted
  file is struck through with a faded tile. A row is lit under the pointer and while the keyboard
  focus is in it.
- Empty pages and searches without results show an icon tile over one muted line, centered in the
  page.
- Every action that deletes is red, with the shared pieces of cr_elements: the confirm button of
  "Delete selected items" and the selection bar's Delete are `cr-button.destructive-button`, the
  menu items that delete ("Delete from history" in both pages, a download's discard and cancel) are
  `.dropdown-item.destructive`, and a download's remove and cancel buttons are
  `cr-icon-button.destructive`, red under the pointer. "Clear all" is a ghost button with red text,
  styled in `toolbar.css`, since cr_elements has no ghost variant. "Delete browsing data" in
  history only opens settings and stays muted.

Verified in headless screenshots through the build queue, light and dark, at 1280x860 and
700x860, with history seeded from the local test site (a very long title among the pages) and
downloads from it plus a slow server for an in-progress file. The shot tool moves the real pointer
and presses real keys, so hover and keyboard focus show. History: a hovered row, two selected rows
with one hovered, the row menu with its red item hovered, the floating bar's Delete hovered, Escape
clearing the selection, Tab and arrow keys into the list, typed search with its clear button
hovered, the ghost button hovered and "/" focusing search, the confirm dialog, the empty page.
Downloads: a hovered finished row with its red remove button, the pause button of a running
download hovered, "Clear all" hovered, the item menu with its red item hovered, Tab into a paused
row, the undo toast after a removal, a cancelled file with Retry, the empty page.

Not verified: a dangerous download, dragging a finished file out, and the toolbar below 640 px,
where the search field collapses to its icon.

Keyboard focus in a row survives updates of the list. Every progress update of a running download
gives `cr-infinite-list` a new items array, and when the focus is inside a row the list calls
`focus()` on that row a moment later to restore it. The row is the shadow host of the focused
button, so the browser moves the focus to the row element, fires no focus event at it, and
`FocusRowMixinLit` never passes it on to a control. The focus sat on the bare row with no ring
within a second of Tab reaching a running download's buttons. `downloads-item` and `history-item`
override `focus()`: a visible control that already has the focus keeps it, and a control the update
hid hands it to its equivalent in the row. Pause and cancel hand it to retry, or to show in folder
once the file is complete. A Shift+Tab inside the row still moves the focus to the row on purpose,
so tabbing back out of a row works as before. Pause and resume are one button that changes its
icon, so the focus stays on it through either change.

Verified in the same headless build with real Tab, Enter and arrow keys and a log of the
`activeElement` chain through the shadow roots, light and dark: the pause button of the running
download keeps the focus and its ring for four seconds of progress updates, and with the override
removed in the page the focus drops to the row on the first update. Enter on pause leaves the focus
on the same button, now Resume, and Enter again leaves it on Pause while the download runs. The
remove button of a finished row keeps the focus while another download updates. Arrow keys from a
running row's pause button land on Resume in a failed row and on show in folder in finished rows.
Cancelling the download from outside while its pause button has the focus moves the focus to
Retry. In history, the menu button of a row keeps the focus when the list's items are replaced, as
when the next page of results loads. A real Shift+Tab could not be sent, since the shot tool has no
modifier keys. A synthetic one on a row's first control moves the focus to the row as before. Not
verified: a download finishing while its buttons have the focus, since the test servers have no
download that ends while the spec runs, and the history case without the override.

## Rebuilds

The patch touches WebUI resources and one C++ file, `settings_localized_strings_provider.cc`, for
the two group names. A change to cr_elements rebuilds every WebUI bundle on the buildbox, a few
minutes; a change to a page only that page. `stylelint` runs on settings' CSS in the build, with
Chromium's config.
