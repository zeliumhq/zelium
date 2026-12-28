# Powerbar

Patch `powerbar`, code in `chrome/browser/ui/views/frame/zelium/powerbar.{h,cc}` and, internal to
it, `powerbar_panel.{h,cc}`, `powerbar_rows.{h,cc}` and `powerbar_row_look.cc` (see "The code").
It has two looks: Aster's command bar, the default since 2026-12-17, and the classic one before it,
which "Classic powerbar" brings back (see "Two looks"). What this file says of sizes, radii and
the shadow is the classic look's unless "Two looks" says otherwise.

The new tab command (Ctrl+T, the app menu) and the new tab button don't open a tab. They open the
address field in a panel in the middle of the window, empty. What is typed and accepted there
opens in a new tab; Escape, a click beside the panel or the focus going elsewhere closes the panel
and opens nothing. Zen calls this the floating URL bar; it came on 2026-12-10, with
the address field staying an ordinary one when it is clicked in the toolbar, which it does:
clicking it, Ctrl+L and Ctrl+K edit the tab's address in place. While the powerbar is open,
Ctrl+L closes it and selects the tab's address in the toolbar
(`BrowserView::SetFocusToLocationBar()`), but Ctrl+K keeps it open and starts a search in its
field: upstream's Ctrl+K is `LocationBarView::FocusSearch()`, which focuses whatever field the
window has and enters the default search engine's keyword mode, and doesn't pass
`SetFocusToLocationBar()`. What is searched there opens in a new tab, as anything accepted in
the powerbar.

## One address field, moved

The panel holds the toolbar's own `LocationBarView`, reparented into it and put back when the
panel closes. Nothing is built twice: the same omnibox, the same suggestions popup, the same
accept path.

- A second `LocationBarView` was the alternative. The browser assumes one per window in many
  places (`BrowserView::GetLocationBarView()`, `chrome::OpenCurrentURL()` reads the navigation
  from `BrowserWindow::GetLocationBar()`, element identifiers, page actions), so each would have
  needed its own answer.
- Zenium, a Helium fork with such a bar, shows a WebUI popup in a widget of its own. zelium's UI
  is native Views only, and the popup that Views already has opens under the field wherever the
  field is.
- The panel (`PowerbarPanel`) is a child of the browser view with a layer, over the page and the tab
  strip and under the find bar. It is 640 DIP wide, less in a narrow window: Zen's is 800, and the
  panel is a fifth narrower since 2026-12-10. Its top is where the field with five sites under it is
  in the middle of the window (see "Sites under the empty field"), and stays there: the suggestions
  open below, so the field doesn't move while text is typed. The panel reaches around the field as
  far as the suggestions popup does (`RoundedOmniboxResultsFrame::GetLocationBarAlignmentInsets()`),
  has its radius and its colour, and the field has the panel's colour and no focus ring there:
  closed and open, it is one card.
- The panel has the radius of the popup's contents, 12 DIP, a number in
  `RoundedOmniboxResultsFrame`'s constructor. The token its border asks for
  (`kOmniboxExpandedRadius`) gives a larger one, which the first version used: the empty panel
  had rounder corners than the same panel with suggestions, which showed at once.
- It comes up from 96 % of its size while it fades in, 100 ms, and goes the same way in 80 ms
  (`views::AnimationBuilder`). The first version, a 120 ms fade in and no way out, was slow and
  flat, hence the zoom. What goes out is a copy of the card's last frame, the field and the rows in
  it (`wm::RecreateLayers()`, or a copy of it on macOS, which has no `//ui/wm`;
  `PowerbarPanel::FadeOutCopy()`): the field is back in the toolbar at once, and the panel view
  is hidden, so nothing over the page takes events. Before that copy the field left the card at
  once and an empty card faded. The copy has no caret: the caret is a
  layer of its own that moves as soon as the field's text changes, and Return gives the field the
  tab's address before the copy is made. Until 2026-12-19 the copy showed the URL that was opened
  with the caret where the tab's address ends, in the middle of that URL.
- The shadow is wide and soft (in CSS: `0 24px 80px` at 30% and `0 4px 16px` at 10%), which replaced
  the first one, of the floating strip's height: the panel is alone in the middle of the page. The
  view is larger than the card by the room that shadow takes (`kShadowRoom`). The shadow helper of
  the floating strip was tried first and put the shadow at twice the panel's offset; why was not
  found.
- The suggestions' rows are in the panel, under the field: `OmniboxPopupViewViews`, the view
  with the rows that the location bar owns, is a child of the panel while it is open
  (`HoldPowerbarRows()` in `UpdatePopupAppearance()`, `ArePowerbarRows()` in `IsOpen()`), and
  has no window. The card and the rows are drawn in the panel's layer, the rows over the card,
  with the field's layer (`LocationBarView` has one) in it: the panel's layer fades and scales
  them as one, in one frame. A move alone takes the layer as it is; a new size, the look or the
  theme has it drawn again.
- The rows have no layer of their own. The text in them is subpixel antialiased
  (`OmniboxTextView` doesn't turn it off, and the browser's compositor allows it in every
  layer: `layers_always_allowed_lcd_text`), which blends each colour channel of the text with
  the pixels it is drawn on. Over the card, in the same layer, that is what it is on any other
  surface. In a transparent layer of its own Skia keeps the largest of the three channels'
  coverage as each pixel's alpha (`GrXferProcessor`'s LCD blend), and that layer drawn over the
  card makes every stroke darker and wider, with coloured fringes. From 2026-12-21 the rows had
  such a layer, so that a change of the suggestions wouldn't raster the card's wide shadow
  again, and their titles and hosts came out visibly bolder than the field's text: in a
  screenshot under Wayland at a scale of 1.25 with the light theme over glass, the channels of
  the rows' text were up to 71 levels apart and those of the field's placeholder 2 at most. They
  are back in the panel's layer; the card's shadow is rastered again with them.
- The panel is as high as the popup would be
  (`OnPowerbarPopupBounds()`, `GetTargetBounds()` without the shadow) and puts the rows where
  `RoundedOmniboxResultsFrame` does: right under the field and as wide as the card
  (`PowerbarPanel::PlaceField()`). Elsewhere the rows are in their popup window as upstream.
- Until 2026-12-13 the rows were that popup window, an aura window over the panel that painted the
  card again with a cutout for the field. The two layers faded and grew each on its own: where they
  overlapped the page showed through twice and in the field once, and the field was a pale slab in a
  darker card while the card came in. Painting the panel's card only in the cutout left a light line
  of a pixel around the field instead, where the edges of the two layers fell between pixels as they
  grew, and fading the rows in after the card had come was only a workaround. One layer has neither.
- The empty field shows the omnibox's placeholder ("Search with DuckDuckGo"), dimmed.
  Chromium shows that text only in a field without the focus, and in the text's own colour
  there; `OmniboxViewViews::ShouldShowPlaceholderText()` and `UpdatePlaceholderTextColor()` ask
  `IsInPowerbar()`, and the powerbar calls `InstallPlaceholderText()` when the field moves, which
  is what applies the colour.
- Helium's chip that says an extension debugs the browser (`ExtensionDebuggerWarningView`, patch
  `compact-debugger-warning`), a bug at the field's start, shows only while the field is in the
  toolbar: it is about the browser, and the powerbar is no tab's field. `LocationBarView::Update()`
  suppresses the chip (`ExtensionDebuggerWarningView::SetSuppressed(IsInPowerbar(*this))`), which
  closes any open debugger bubble, hides the view (`SetVisible(false)`), and ignores status updates
  until the field returns to the toolbar; `ShouldHidePageActionIcons()` likewise returns true in
  the powerbar so page actions, content setting icons, and permission dashboard indicators stay
  hidden without mutating state inside `Layout()`. The field's lease (`PowerbarFieldLease`, see
  "The code") calls `LocationBarView::UpdateWithoutTabRestore()` when it moves the field each
  way. The chip showed in the powerbar while an extension's debugger was attached (2026-12-13).
- The magnifier at the field's start (`LocationIconView`, the site's icon while the field is edited
  or empty) has no hover plate, no tooltip and does nothing when clicked. Upstream means it to:
  `LocationIconView::Update()` turns its ink drop off while the field is edited or empty, where a
  click has nothing to open. But `UpdateBackground()`, which every update calls, turns it back on
  (`ConfigureInkDropForRefresh2023()`), so the icon showed a plate on hover, as tall as the icon's
  view: in the powerbar's taller field a bar from its top to its bottom (seen 2026-12-13). Patch
  `powerbar` has `UpdateBackground()` turn it off again while the field is edited or empty, in the
  powerbar and in the toolbar alike; it comes back with the site's icon, as the first update with an
  address turns it on.
- The address field clips its layer to what is seen of it (`SetClipLayerToVisibleBounds()`, set
  on Linux). That is worked out when its bounds change, and is empty in a parent that is hidden:
  the first version added the field to the hidden panel and showed an empty card with working
  suggestions under it. The panel is shown first, and sets the field's bounds itself
  (`PowerbarPanel::PlaceField()`).
- In the toolbar a `PowerbarPlaceholder` keeps the field's place: its size, flex rule and
  margins, and a fainter fill, so the toolbar keeps its shape and the slot doesn't look like a
  field that lost its text. `sidebar_toolbar.cc` finds the address row by `GetAddressView()`,
  which is the placeholder while the field is away.
- A toolbar that moves between the strip and the top of the window closes the powerbar first
  (`UpdateSidebarToolbar()`): the field goes with the toolbar.

## Two looks

The powerbar follows Aster's command bar (2026-12-17, after a screenshot of it and the mockup
`design/powerbar.html`): a narrower, rounder card with a hairline, larger text alone in the
field, and a site's title with its host at the row's far end. That is the default look. "Classic
powerbar" (Settings → Appearance → Layout, right under "Compact powerbar", pref
`zelium.powerbar_classic`, off by default) keeps the look before it, unchanged. The pref is read
as the powerbar opens (`PowerbarPanel::SetClassic()` in `Powerbar::Show()`); a change shows at the
next opening. Each view of the card asks for itself which look it is in
(`IsInClassicPowerbarCard()`, `HasPowerbarFieldLook()`, `HasPowerbarRowLook()`), as it asks
whether it is in a card at all, so a toolbar's suggestions are Chromium's in both.

| | Default (Aster) | Classic |
| --- | --- | --- |
| Card | 560 DIP wide, radius 16 (20 in the Round corner style), 1 DIP hairline in the menus' border colour (`ui::kColorMenuBorder`) on the screen's pixels as a menu's card is (`PowerbarPanel::PaintCard()`) | 640 DIP wide, radius 12, no outline |
| Shadow, in CSS | light `0 14px 48px #00000022, 0 2px 8px #0000000d`; on a dark card `0 20px 64px #00000073, 0 4px 16px #00000038` | `0 24px 80px` at 30% and `0 4px 16px` at 10% under the bubble shadow |
| Field | the top 52 DIP of the card, 1 DIP inside the hairline, text 17 DIP (`GetPowerbarFieldFont()`), nothing before it but a keyword's chip, text 20 DIP from the card's edges (`FitPowerbarFieldLayout()`) | 48 DIP inset in the card, the toolbar field's text and magnifier, 4 DIP further from its ends |
| Rows | 40 DIP and 2 above each, 8 from the card's sides and below the last, highlight radius 11 (12 in Round), concentric with the card | 38 DIP and 2 above each, the same insets, radius 8 |
| A site's row | icon 12 DIP into the highlight, title 10 after it at medium weight, the host dimmed at the far end 12 from the highlight's end, at least 16 after the title | the address, a dash and the title, as a toolbar's row |
| Switch to this tab | at a site's row's far end, in place of the host, while the row is hovered or selected: a chip of text, 22 DIP high, 12 DIP medium, radius 6, a neutral border and no icon | always at the row's far end, Chromium's button with its icon |

- The card's radius was Aster's 20. As a squircle that corner reaches 32 DIP along each edge, and
  the card of the field alone, 48 DIP high then, had room for 24: there `SquircleRect` cut it short
  and rounded it towards a circle, and the empty field's corners differed from the card with
  suggestions (2026-12-18). 16 reaches 25.6, which the 52 DIP field has room for, so both cards have
  the same corner. The Round style keeps 20, a circle that fits either card.
- On glass the rim's fade runs over the height of the card with the sites under the field
  (`GlassLook::rim_fade`), not over the card's own height. Over the field alone it had faded to
  40% at the bottom edge, and showed a different outline from the taller card with
  suggestions, whose sides by the field are still at full strength.
- The empty card is 52 + 5 × 42 + 8 = 270 DIP high, in the middle of the window as the classic one
  is. "Compact powerbar" shows the field alone in either look.
- The field's text was Aster's 20 DIP in a 58 DIP field at first. Beside the rows' 14 DIP it read as
  a heading of its own, and it was made smaller (2026-12-18). Tried headless at 15, 16 and 17: 15
  was the rows' size again, 17 still stood apart. 16 is one step above the rows, the step from body
  text to a dialog's title in Sonora's scale (1.15 times), and the field shrank with it to the
  classic field's 48 DIP, which keeps the text centred with the same share of room above and below.
  The same day the text grew a little with more room around it, and the rows got more room: the text
  is 17, the field 52 and its text 20 from the card's edges, where the rows' icons now start, and
  the rows are 40 high with 12 inside each end.
- The field: `LocationBarView::Update()`, which the powerbar calls as it takes the field and as it
  gives it back, sets the field's font, `Layout()` hides the location icon in the default look and
  lays out the text and anything beside it in a band of 32 DIP in the middle of the field
  (`FitPowerbarFieldLayout()`), and `RefreshBackground()` gives the field a background in the
  card's colour with the card's radius at the top (`GetPowerbarFieldTopRadius()`), which stays
  inside the card's corners, where the field's own radius of 8 would have crossed them.
  `Update()` refreshes the background as the font changes with the look, on the way in and out,
  besides the refresh of its own a moment later: the field back in its toolbar never keeps the
  card's corners. Its focus ring is off in the powerbar (`IsInPowerbar()` in its predicate). A
  background it needs: the labels in the field (a keyword's chip, inline autocompletion) draw
  subpixel text and check that it is over something opaque; without one the keyword's chip hit
  that check in the first build (`Label::PaintText()`, a DCHECK of the development build). Over
  glass the background is transparent, and those labels draw greyscale instead (glass.md). A
  keyword's chip keeps the toolbar's font; the text follows it as in a toolbar. The placeholder
  is "Search with <engine>", dimmed (`kColorOmniboxForegroundDisabled`), in both looks.
- A row's texts come from `SetPowerbarRowTexts()` in `OmniboxMatchCellView::OnMatchUpdate()`.
  A site's row (not a search, a calculation, an answer, a tip, the toolbelt, a
  keyword's mode, a pedal or a history cluster) shows the title, then the site at the far end,
  dimmed, not in the URL's blue: the host without "www.", with the port, and with the scheme if it
  isn't http's (`chrome://settings`), nothing for an address without a host (`file:///x`). The
  host is always the one the match goes to (`GetPowerbarRowHost()`, `powerbar_row_host.cc`): the
  address as the match shows it lends only its spelling of that host, an internationalised one in
  its own letters where url_formatter's spoof checks allowed them, and only if that spelling
  comes out as the same host. The first version read the host out of the shown address alone and
  took `evil.com/r?u=https://bank.com` for `bank.com`; the unit test
  (`powerbar_row_host_unittest.cc`) keeps that case and the others. A row without a title (a
  typed address) shows the address as its title and nothing at the end. The title gives way
  first, down to half of the row (`LayoutPowerbarRow()`). A screen reader reads the match as
  upstream does. No row bolds what matches what was typed. The texts are set with one more
  classification, at the text's end, which styles nothing: `OmniboxTextView` skips a restyle when
  the text and classifications are those it has, and this way the next text Chromium sets, in a
  toolbar too, is never taken for the powerbar's. The title's weight is set as the text is styled
  (`StylePowerbarRowText()`), which a row that stops being a site's, or a title, goes back from.
  The card sets both texts directly so an unchanged match can reuse its measured text. Setting
  Chromium's texts first used to replace both cached styles on every update. Tips, the toolbelt,
  history answers and rows outside the default card keep Chromium's setters. A site also lays
  out its two texts directly in the space after the icon, avoiding a second move of the host.
- A site's row keeps its far end for the host while it is at rest: the buttons (switch to tab)
  show only while it is hovered or selected, and the host hides then (`UpdatePowerbarRowEnd()`).
  Enter on the row still opens the site in a new tab; a click on the button, or Tab to it and
  Enter, switches to the tab. No place is kept for the remove button while it is hidden: the host
  is there. The row of buttons it hides is shown again as Chromium has it as soon as the row is
  no site's, or out of the default look.
- The buttons at a row's end, the switch to a tab and a keyword's or an action's button alike, are
  chips of text as in the mockup (`StylePowerbarRowButton()`; `TintPowerbarRowButton()` as it
  paints): no icon, 12 DIP medium, radius 6, filled with the card's colour and a neutral border
  instead of Chromium's tinted one; on a dark card both are white at 8 and 12 % over what is
  under the chip, so the chip stays a step lighter than a selected or hovered row (a fixed blend
  over the card's colour came out as dark as the selected row and the chip vanished, 2026-12-17).
  A theme of high contrast or forced colours keeps Chromium's fill and border. A button takes its
  look as its theme changes, which it does when it first comes into a window, and as its row's
  match is set or the row is hovered (`UpdatePowerbarRowEnd()`): rows that move between the card
  and a toolbar's popup, or a card that is classic at its next opening, have no theme change, as
  the window's theme is the same. A button that leaves the default look gets Chromium's text
  style, radius, highlight shape and icon back.
- A row's text paints at the screen's scale (`OmniboxTextView::GetPaintScaleType()`). The text
  views are as wide as their text, and views stretches a view's paint to the width it rounds to
  in pixels, so at 1.25 each letter typed stretched the text by a little more or less and its
  glyphs moved by up to half a pixel (measured 2026-12-21). The suggestions of a toolbar's field
  take the same.
- The look's numbers are in `powerbar_row_look.cc` and `powerbar_panel.cc`, not in Chromium's
  files, which call them through `hooks/omnibox_rows_hooks.h`.

## Sites under the empty field

Patch `powerbar` (the `powerbar-sites` patch until 2026-12-14). It follows a Zen screenshot
(2026-12-10): the powerbar in the middle of the window with about five entries, and a setting for a
compact one whose field is in the same place, just above the middle.

The empty powerbar lists the five sites visited most. Zen lists its top sites there too
(`browser.urlbar.suggest.topsites`). They are Chromium's own zero-prefix suggestions, which it
has for desktop behind a feature that is off:

- `OmniboxUrlSuggestionsOnFocus` is on by default (`omnibox_feature_configs.cc`), which adds
  `MostVisitedSitesProvider` to the omnibox's providers, and `OmniboxZpsMaxUrlSuggestions` is 5,
  not 0.
- Upstream offers the sites whenever the field gets the focus on a web page. Here only an empty
  field gets them (`AllowMostVisitedSitesSuggestions()`: the input's type is `EMPTY`): the
  powerbar, and an address field the user emptied. A click on the address in the toolbar opens
  no list.
- A field emptied by erasing what was typed lists the sites again. Upstream asks for the zero-prefix
  list only when the first edit empties the field (`OmniboxEditModel::UpdateInput()`); later edits
  run the ordinary autocomplete, and its input for empty text isn't a zero-prefix one, so the
  provider gave nothing and the card shrank to the field alone, compact or not (2026-12-18). The
  powerbar empties its field when it opens, so every edit there is a later one.
  `OmniboxEditModel::StartAutocomplete()` now marks an input with no text as a zero-prefix one
  (`INTERACTION_FOCUS`), the same input `StartZeroSuggestRequest()` builds.
- `Powerbar::Show()` asks for them after it empties the field
  (`OmniboxEditModel::StartZeroSuggestRequest()`). The powerbar is over any page, so the
  omnibox's page class is `OTHER` while it is open (`ChromeOmniboxClient::GetPageClassification()`
  asks `zelium::IsPowerbarField()`): the new tab page's class has a different list, of
  searches, and a `chrome://` page would get none. Which field is the powerbar's is kept in
  `chrome/browser/ui/omnibox/zelium/powerbar_state.{h,cc}`, a pointer that is compared and never
  followed: the omnibox's client can't include the views code.
- Upstream leaves out sites that are open in a tab. Here only the page the user is on is left
  out: the sites visited most are the ones that are open, and a list without them is a list of
  the second best. An open site's row has the button that switches to its tab
  (`AutocompleteController` runs `ConvertOpenTabMatches()` for the zero-prefix list too);
  Return on the row itself opens the site in a new tab.
- Upstream shows sites it fetched ahead, when a page loaded, and refreshes them for the next
  time. That fetch is for a field with the page's address, which gets none here, so the first
  request after the browser starts would show nothing. It waits for the history service
  instead (`OnMostVisitedUrlsFromHistoryServiceAvailable()`); later ones show the sites kept
  from the request before, at once.
- The suggestions window was placed by the field's bounds in the screen, and the first list
  arrived while the panel was still coming up from 96 % of its size: the list was 15 DIP to the
  right of the card and narrower. `zelium::GetAddressBoundsInScreen()` left the panel's
  transform out. With the rows in the card (below) there is no window to place, and the
  function is gone: the card takes only the height (`FitPopupToField()`).
- Where the panel is: the field and five rows together are in the middle of the window
  (`kSiteRows`, `GetSitesHeight()`), so the field is above the middle. The place doesn't
  depend on how many sites there are, nor on the setting below.

### More room, and one card

Patch `powerbar` (the `powerbar-air` patch until 2026-12-14). The first version of the list
(2026-12-10) had no animation of the suggestions, too little padding, and was too wide.

- The rows of the powerbar's suggestions are 38 DIP high in the classic look (40 in the default
  one, see "Two looks"; 28 in a toolbar's), 8 DIP from the card's sides (4) and have 8 DIP under
  the last one (4): `GetPowerbarRowHeight()`, `GetPowerbarRowSideInset()`,
  `GetPowerbarRowsBottomPadding()` in `powerbar_state.cc`, asked by
  `OmniboxMatchCellView::CalculatePreferredSize()`, `OmniboxRowView::GetInsets()`, the button
  row's layout (`UpdatePowerbarRowEnd()`), `FlexPowerbarRowText()` and
  `OmniboxPopupViewViews::GetTargetBounds()`. Each row asks for itself whether it is in a
  powerbar's card (`IsInPowerbarCard(*this)`, its parents up to the panel). Until 2026-12-14 they
  asked whether any field was in a powerbar (`HasPowerbarField()`, one answer for the process),
  and the static `OmniboxMatchCellView::GetRowHeight()` gave 38 then: the toolbar field's
  suggestions in a second window got the powerbar's rows while the first window's powerbar was
  open. The static height is upstream's again; the one place that still reads it, the offset
  that a group of rows slides in from (`OmniboxRowGroupedView`), slides a group in the powerbar
  by 28 DIP, not by its rows' 38. The field is 48 DIP high (44) and what is in it is
  4 DIP further from its ends (`GetPowerbarFieldPadding()`, in `LocationBarView::Layout()`), so
  its icon stays above the rows' icons. A toolbar's suggestions are as they were. The rows were
  34 DIP until 2026-12-13, when they got a little more room above and below the text.
- The card comes in with its sites in it, as one card, with no animation of their own (2026-12-12).
  Before, the card came in as a field alone, then grew down to the rows' height while the rows faded
  in and were cut at its edge, a second animation of 100 ms after the first; the rows were a Wayland
  subsurface, on the screen some frames after they were asked for, and the growing waited for their
  first frame.
- `Powerbar::Show()` puts the panel in place transparent and 4 % smaller, asks for the sites and
  waits for them (`RequestSites()`, an `AutocompleteController::Observer`), for `kSitesWait`,
  80 ms, at most. When their rows first show (`ShowPowerbarRows()`, where upstream shows its
  window), the panel comes in with them in it (`Reveal()`). With no sites (a new profile, the
  compact setting, the provider's request done and empty) or none in time, the panel comes in
  alone (`Reveal()` from the timer or the controller's empty answer), and sites that come later
  are in it at once.
- From a window's second opening on the provider has the sites before `RequestSites()` returns
  (`MostVisitedSitesProvider` keeps them); the first opening in a window asks the history
  service, which answers in some milliseconds.
- Suggestions for typed text appear and change at once in the card, without a fade: the card
  answers each key. Text typed into a card that is still coming in has its rows come in with
  the rest of it, in its layer.
- The card shows each key's suggestions once. Chromium's autocomplete answers a key twice: a first
  pass with the providers that answer at once, then, a frame or so later, one with the history
  provider's matches from its database. Upstream keeps the matches of providers still at work across
  the first pass (`AutocompleteResult::TransferOldMatches()`), but only as many per provider as its
  new matches fall short of. So the first pass of a key that erased a character often had a row
  fewer, in another order, and the card lost the row and got it back a frame later: rows jumping and
  the card's bottom edge twitching on every Backspace (seen 2026-12-18). While the rows are open in
  the card, `OmniboxPopupViewViews::OnContentsChanged()` asks `DeferPowerbarRowsUpdate()` first:
  while the providers aren't done, the powerbar redraws the rows when they are, or after 80 ms
  (`kRowsWait`), always from the results there are then. The first wait counts, so fast keys still
  see the rows change. Only the rows wait: the field, its inline completion and what Enter opens
  follow the results at once. A new selection (arrows, Tab) and a press in the window redraw them
  first, so a line is never looked up in rows of the results before. The first rows of an empty card
  are drawn at once. Recorded at 60 fps in a nested niri with a profile's history, glass at Heavy
  and the dark theme, 20 Backspaces over a GitHub repository's address: before, 11 of the 16 keys
  that changed the rows showed a list for one frame and replaced it; after, none did, and the
  field's text and the rows changed in the same frame or the rows one frame later.
- Without rich animations (`gfx::Animation::ShouldRenderRichAnimation()`, reduced motion) the
  card and the rows are there at once and go at once.
- "Switch to this tab" and the other buttons of a row stand at its far end: in the powerbar the
  row's text takes all of the line (`OmniboxResultView::SetMatch()`, a horizontal flex rule
  without a maximum), and the place of the row's remove button is kept free while that is
  hidden (`UpdateRemoveSuggestionVisibility()`), so the buttons don't step aside for it under
  the pointer. After the text, as in a toolbar, the button stood at a different place in every
  row.
- The buttons are in the middle of the row's height: `OmniboxSuggestionButtonRowLayout` centers them
  for the spacious density alone and otherwise puts them 1 DIP from the top, which fits a row of 28
  DIP and left 1 px above the button and 7 under it in the powerbar's 34 (2026-12-11). Measured
  after: 4 and 4.
- Closing, the card's copy fades and gets smaller with the rows in it as they were last painted
  (`ReleasePowerbarRows()` where upstream fades its window; `Hide()` takes them out of the panel,
  also rows that are somehow still open, which then open a window of their own next time). Rows that
  closed and are still in the panel take no events (`SetCanProcessEventsWithinSubtree()`): they are
  stale. When the rows alone go and the powerbar stays (nothing matches what is typed), they go at
  once and the card is shorter; so do rows that closed as the focus left the field, when it comes
  back before the powerbar closes (`Settle()`). A press beside the card takes the focus from the
  field before the powerbar closes, a task later; the card keeps the rows' height until then
  (`SetPopupHeight()` with the field not focused), so it doesn't shrink before it fades. On KDE the
  suggestions closed on such a press with the focus still in the field, and looked like nothing
  matching: the rows went at once and the card got the field's height, then faded alone
  (2026-12-12). Rows that close with the focus in the field now stay in the card, and the card keeps
  its height, while the powerbar waits a task to know which it was (`Settle()`, the rows
  `kClosedPendingSettle`). Either the press monitor saw a press beside the panel, which asked the
  same task to close it (`SettleRequest::kClose`), and the rows fade in the card; or the panel
  stays, the focus still in the field, and in one frame the rows go and the card is shorter, as
  before. Without animations the rows go and the card is shorter at once.
- In a toolbar on top the `PowerbarPlaceholder` paints the field's own bounds. The toolbar's
  flex layout gives it the whole slot, of which a centered field took the middle
  (`ToolbarView::GetCenteredLocationBarBounds()`), and it showed as a slab across the bar.
- Back in the toolbar the field works out the clip of its layer again (`RefreshLayerClip()`).
  With "Centered address bar" off the field comes back to the very bounds it is then left
  with, and it kept the clip it had in the panel: it showed cut off at the panel's width, 1024
  DIP then, with square ends (seen 2026-12-10). Not reproduced before the
  fix: the test ran with the setting on, where the layout moves the field and the clip follows.

Fixed after review: reduced motion, a comment on presses over the suggestions, and the card
shrinking on a press beside it before it faded. Left as it is: an aura window can't reach out of
the browser window, so a powerbar in a window too low for its
rows has them cut at the window's edge, where a subsurface could go further (with the rows in
the card, the card is cut there too). Left then, fixed on 2026-12-14: `HasPowerbarField()` was
one answer for all windows, so an ordinary address field's suggestions in a second window got
the powerbar's rows if they opened while the first window's powerbar was still open; the rows
ask `IsInPowerbarCard()` for themselves now.

The rows in the card were reviewed again on 2026-12-13. Fixed after it: rows taken from the
toolbar's popup window while that still fades out were laid out once more by it, at the window's
place, so the panel watches their bounds and puts them back
(`PowerbarPanel::OnViewBoundsChanged()`); rows that closed as the focus left the field stayed in the
card when the focus came back; `Hide()` takes out rows that are still open too; the open path
no longer drops the metrics callbacks twice. Left as it is: the rows are in the browser
window's focus order now, but the field keeps Tab while they are open (it steps through them),
and closed rows stay a task or a fade; the popup window's metrics (first paint, visibility)
aren't logged for rows in the card; the card's shadow is worked out on every paint of the rows,
which share its layer for their text's sake (above).

Frame by frame under sway (1440x900, 16 ms apart, dark theme over a white page, a profile
with history), with the rows in the card (2026-12-13): the card with its five rows comes in as
one, faint and 4 % smaller in the first frame and whole about 100 ms later; mid-fade the field
and the rows' background are the same shade in every frame, and there is no line around the
field. At rest the rows, their text and the card's edge are where the popup window had them, to
a level of brightness. Escape: the card, the field and the rows fade and get smaller as one. A
press on the page beside the card: the same, at the card's full height. Typed text: the rows
change at once and the card is as high as they are; a row under the pointer is highlighted, and
a click on a row opens it in a new tab (it closed the rows and opened nothing until
`ShouldCloseOmniboxPopup()` left the card out). The address field in the sidebar still opens its
suggestions in a window of their own. Not verified: a real screen and GPU, KWin, RTL, reduced
motion, the first opening in a new window (the history service's answer), the rows going while
the powerbar stays (nothing matched what was typed: a search always does).

"Compact powerbar" (Settings → Appearance → Layout, pref `zelium.powerbar_compact`, off by
default) lists no sites: the field alone, in the same place. The provider reads the pref, so an
address field the user emptied lists none either.

Verified under sway, 1400x900, a profile with six sites typed in an earlier run: five rows
under the empty field, the card and the rows one surface from the first frame (frames of the
opening taken 16 ms apart), the card at 350 to 550 of 900; the page the user is on is not in the
list; a site open in another tab has "Switch to this tab"; over `chrome://settings` the list is
the same; with "Compact powerbar" on the field alone is at 350; a new profile shows the field
alone, and typed text gets its suggestion. Review found the second window's field, the request
without sites and the wording below.

Not verified: Return and a click on a row, the switch button's click, an incognito window (the
provider gives none there), two windows, a window too low for five rows, the address field of
the toolbar emptied by hand, RTL, the dark theme.

## Colours

The card is `kColorOmniboxResultsBackground`, the colour of the suggestions popup, and the rows in
it are the popup's own, so the powerbar and the dropdown under the address field always match.
With a theme the user picked (an extension theme, GTK, Qt, a colour of their own) these are
Chromium's omnibox colours, made from that theme and its light or dark mode. Without one, zelium's
mixer (`zelium_color_mixer.cc`, next to Zen's sidebar colours, [`tab-rows.md`](tab-rows.md)) gives
them Zen's floating URL bar (`zen-omnibox.css`, `zen-tokens.css`) in the mode in force:

| What | Dark | Light | Zen |
| --- | --- | --- | --- |
| Card, popup (`kColorOmniboxResultsBackground`) | `#1a1a1a` | `#ffffff` | `--zen-urlbar-background-base` |
| Row under the pointer (`...BackgroundHovered`) | `#242424` | `#f3f3f3` | `--zen-branding-bg-reverse` at 5% |
| Selected row (`...BackgroundSelected`) | `#2e2e2e` | `#e7e7e7` | the reverse at 10%, where Zen uses the accent colour at 60% |
| A field outside the strip (`kColorLocationBarBackground`, hovered) | `#242424`, `#2e2e2e` | `#f3f3f3`, `#e7e7e7` | the same washes |
| Text (`kColorOmniboxText`, `...TextSelected`) | `#d1d1d1` | `#333333` | white or black at 80% |
| Dimmed text and icons (`...TextDimmed`, `...ResultsIcon`) | `#989898` | `#737373` | white or black at 55% |

The selected row is neutral because zelium's default theme has no accent colour to take. The
shadow stays the floating strip's (`kColorZeliumFloatingStripShadow`). Zen's 0.5px outline
(`#4a4a4a` dark, black at 20% light) is not drawn: the card has none to colour.

Not seen on screen: in the headless sway of the check the window never counts as active, and
neither the powerbar nor the suggestions popup opens there (Ctrl+T, the "New Tab" row, typing in
the field), on Wayland or through Xwayland. The colours above are computed from the recipes, not
measured.

## The code

- `powerbar.cc`: the public functions of `powerbar.h`, one `Powerbar` per window (a property of
  the browser view), and `PowerbarFieldLease`. The lease is the field's move: its constructor
  takes the field from the toolbar into the panel (the placeholder at its index, the panel shown
  first, `SetPowerbarField()`, `UpdateWithoutTabRestore()`, `InstallPlaceholderText()`, the
  Escape handler), its destructor does the same backwards (the field at the placeholder's index
  and bounds, `RefreshLayerClip()`, an update unless the window is going, the placeholder and
  the handler gone). The powerbar holds it while it is open; `Hide()` and `TearDown()` reset it,
  so no path closes the powerbar and leaves half of the field's move undone.
- `powerbar_panel.cc`: `PowerbarPanel` (the card: its bounds in the window, the field's and the
  rows' place, the shadow, the fades, `FadeOutCopy()`), `PowerbarPlaceholder` and
  `RefreshLayerClip()`. It knows nothing of the field's focus or of tabs.
- `powerbar_rows.cc`: `PowerbarRows`, the rows in the card and the card's height for them, with
  `ArePowerbarRows()`, `IsInPowerbarCard()`, `IsInClassicPowerbarCard()` and the popup's tag
  (`OnPowerbarRowsCreated()`). Each change of the rows answers what the powerbar is to do:
  nothing, take the new height, or settle a task later.
- `powerbar_row_look.cc`: the default look's rows (see "Two looks"), each function for one of the
  omnibox's row views, which keep Chromium's values elsewhere. `powerbar_row_host.cc`: the host a
  site's row shows, with its unit test.
- The powerbar's state is two enums, not loose flags: `Powerbar::Phase` (`kClosed`, `kRevealing`
  while the panel waits unseen for the sites, `kOpen`) and `PowerbarRows::State` (`kNone`,
  `kInCard`, `kClosedPendingSettle` while closed rows wait for the next task). Whatever is to be
  looked at a task later (rows that closed, the focus gone, Escape or a press beside the panel,
  a tab switch) is put in one set (`SettleRequests`) for one posted `Settle()`, which weighs
  them together: a tab switch closes the powerbar keeping the next tab's state, Escape or a
  press beside it closes it as the user's, a lost focus closes it, and otherwise the rows that
  closed go and the card takes the height of what is left. `Hide()` drops the task. The card's
  fading copy is the panel's own and outlives a close.

## Hooks

- `zelium::NewTabFromUser()` stands in for `chrome::NewTab()` at the four places where the user
  asks for a tab: `IDC_NEW_TAB` (`browser_command_controller.cc`: Ctrl+T, the app menu), the
  new tab action (`browser_actions.cc`, `kActionNewTab`, which new tab buttons are bound to), the tab strip's button
  (`BrowserTabStripController::CreateNewTab()`) and the toolbar's
  (`ToolbarView::NewTabButtonPressed()`). It shows the powerbar, or opens the tab where there is
  none to show (not a normal browser window, no visible address field, no tab).
  `chrome::NewTab()` itself is untouched and always opens a tab. The hook was in it at first,
  for the two contexts of a user; the review found callers that pass those and need the tab:
  `chrome::CreateNewTabGroup()`, which groups the active tab next, and
  `web_app_launch_utils.cc`, which opens a tab so that closing the last one doesn't close the
  window. A caller that upstream adds gets a tab, not a powerbar.
- `chrome::OpenCurrentURL()`: `TakePowerbarNavigation()` closes the powerbar; the navigation that
  would have gone to the current tab goes to a new foreground tab, added as the new tab command
  adds one (`ADD_ACTIVE`, so it lands where a new tab lands). Other dispositions stay: a
  suggestion that switches to an open tab switches to it. The omnibox has reverted its text by
  then (`OmniboxEditModel::OpenMatch()`), so the tab being left keeps no typed text.
- `LocationBarView::OnOmniboxBlurred()`: the powerbar closes when the focus is no longer in the
  field, looked at after the focus change (a posted task).
- `LocationBarView::SaveStateToContents()` (Ctrl+Tab while it is open, a tab dragged out of the
  window): the field's state is not kept for the tab being left (`ResetTabState()`), which then
  comes back with its address, not an empty field; the powerbar dropped what was typed for that
  tab as it opened. The powerbar closes a task later (`ClosePowerbarOf()`,
  `HideMode::kTabSwitched`), and the field keeps the state the next tab gave it. Until
  2026-12-14 it closed within the hook, which `Browser::OnTabDeactivated()` calls in the middle
  of the tab switch: the field moved between view trees and the focus changed under the switch.
- `LocationBarView::RefreshBackground()` and the focus ring's predicate: the look in the panel.
- `BrowserView::SetFocusToLocationBar()`: closes it; the address field was asked for in its own
  place. When that comes within a tab switch that is still to close it, the field keeps the next
  tab's state (the close counts as the tab switch's). `ZenModeController::UpdateReveal()`: a
  focused field in the powerbar doesn't keep the strip of compact mode in sight.
- Escape is taken by a pre-target handler on the omnibox view (`EscapeHandler`, installed by the
  field's lease), which closes the powerbar a task later: the omnibox alone would first put the
  page's address back, which the powerbar never showed.
- A mouse press in the window beside the panel closes it (an event monitor), also where nothing
  takes the focus: the tab strip, the window's border. A press on the suggestions is within the
  panel's bounds, which reach under all of them.
- The window's end puts the field back before the views are destroyed (`TearDown()`, which ends
  the lease): the toolbar keeps a pointer to it.
- `OmniboxPopupViewViews`' constructor says that its rows are Views (`OnPowerbarRowsCreated()`).
  A window whose field has another popup (`kWebUIOmniboxPopup` and the like, off by default) gets
  a new tab from Ctrl+T, not a powerbar (`CanHoldPowerbarRows()` in `Show()`): the card can hold
  only views. Chromium has no RTTI to ask the popup's class.

## Verified

Under sway, 1400x900, new profile: Ctrl+T shows the panel at the window's centre and no new
tab; typed text is in the field and its suggestion in the card below it; Return on
`chrome://version` opens it in a second tab and the address field is back in the strip with that
address; Ctrl+T, text, Escape closes the panel, opens no tab and leaves the tab's address in the
field; Ctrl+L while it is open closes it and selects the tab's address in the strip; a click on
the strip's "New Tab" opens it, a click on the page closes it. The card with a suggestion is one
surface with the shadow around all of it. (In sway the browser's window is never the active one
after a click, so the field opened by the click shows without a caret there; under KWin it has
one.) Under KWin, compact mode, window of 868x658: a click on "New Tab" in the
floating strip opens the panel, the strip leaves with the pointer on the page and the panel
stays; a click in the field keeps it, a click on the page closes it, and the strip then shows the
address field with the tab's address.

Not verified: suggestions other than the default search (history, switch to tab, keywords),
Alt+Return and middle click on a suggestion, Ctrl+Tab while it is open, the app menu's
"New tab", "New tab group" and the web app path named above (read, not run), many suggestions
(the card was seen with one), a toolbar at the top of the window, the strip collapsing while it is open, a second
window, incognito, closing the window while it is open, RTL, dark theme, an IME, a screen reader.

## Not done

- No setting that turns the powerbar itself off, so that Ctrl+T opens a tab; Zen has one.
- In the classic look the sites are rows of the suggestions popup as Chromium draws them: a
  favicon, the title and the address, with more room (see above). Zen's rows have the title
  alone; the default look's have the title and the host (see "Two looks").
- A site can't be removed from the list (upstream has `BlockURL()` for the new tab page's
  tiles; nothing in the popup calls it).
- The classic look's text is the toolbar field's size; Zen's is larger. The default look's is
  16 DIP.
- The placeholder in the toolbar copies the field's size, flex rule and margins when the
  powerbar opens; a setting that changes them while it is open shows at the next opening.
- A window that stops being the active one closes the powerbar and drops what was typed (the
  field lost the focus), as an Escape does.
