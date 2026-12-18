# Bubbles and dialogs

Patch `bubbles`, and the colours in `chromium/chrome/browser/ui/color/zelium_color_mixer.cc`.

Chromium's bubbles and dialogs (Install app, Memory Saver, page info and every other Views bubble)
take the card of zelium's menus with the controls of its settings pages on it. The user asked for it
on 2026-12-15 with screenshots of those three ("сделай в стиле контекстных меню и настроек. можешь
строить на том же элементе что меню изначально"). The menus are drawn in a `BubbleBorder` on Linux,
and so are bubbles, which is the element both are built on.

## The card

A bubble is rounded at 10 DIP, the radius of a menu's card (`docs/menus.md`), where Chromium rounds
it at 8. `ChromeLayoutProvider` answers `kDialogRadius` with it, which both the frame's border and
the rounded layer of the bubble's contents read. A bubble that sets its own radius keeps it.

The fill is Sonora's `popover`, the menu's, and the hairline round the edge the menu's `border`.
A menu draws its hairline inside the card, translucent over the fill. A bubble's contents are an
opaque layer over its frame that would cover a line drawn there, so the hairline stays where
Chromium draws its stroke, a pixel outside the card, in the colour the menu's has over the card.
Separators take that colour too. Footers keep the card's fill under a hairline. The shadow is
Chromium's.

## Rows

A row of page info and of the other bubbles that use `RichHoverButton` (the cookies, permissions
and security pages, the content settings bubble's rows) washes as a menu row does: in Sonora's
`secondary_hover`, 4 DIP in from the bubble's sides with 2 DIP between rows, and rounded at 6 DIP,
the card's 10 less those 4, so that the corners are concentric. Chromium filled the row from edge to
edge. Other `HoverButton`s keep their rectangles unless their bubble rounds them, as the extensions
menu does (`docs/extensions-menu.md`).

The text of a `HoverButton` stays in its colour under the pointer. The fill is the button's ink
drop, a layer over everything of the button's that paints without one, and the icon has a layer
but the label didn't: Chromium's faint fill hardly showed over it, Sonora's translucent grey dimmed
a name in the extensions menu from 227 to 158 in the dark theme. The label, or the column of the
title and the lines under it, paints to a layer of its own over the fill (`hover_button.cc`),
without subpixel antialiasing, which a layer that isn't opaque can't have.

## Controls

The controls are those of zelium's settings pages (`docs/webui-design.md`), from
`zelium_tokens.css`:

- a button is 30 DIP tall with 12 DIP at its sides, 10 before an icon, and rounded at 7, where
  Chromium's was 34 tall with 14 at the sides (`MdTextButton::CalculateDefaultPadding()`)
- the outline button has the card behind it and an `input` edge, the primary one (Chromium's
  prominent style) is `primary` with `primary-foreground` text, the secondary one (tonal)
  `secondary`. A disabled primary or secondary button keeps the secondary fill under text at half
  the colour, since Chromium draws neither with an edge
- the switch is a 32 by 18 track with a 16 DIP thumb that keeps its size on, off and pressed,
  `primary` and `primary-foreground` while on, settings' off colours while off, without Chromium's
  outline round the track while off, and no halo grows round the thumb under the pointer
  (`toggle_button.cc`). Chromium's was 26 by 16 with a thumb of 8
  DIP off and 12 on
- links, in a bubble's footer too, and the focus ring are in the text's colour, the ring settings' translucent `ring`.
  Chromium tinted buttons, switches, links and rings with the theme's accent, the lavender in the
  user's screenshots

A dialog whose default button is Cancel draws OK as the primary button and Cancel as a secondary
one (`DialogDelegate::GetDialogButtonStyle()`). Chromium makes Cancel the default, so that Enter
does not accept, in the Install app dialog and the other dialogs of web apps, and drew the default
button as the primary one, which left a filled Cancel beside a dimmer Install. Enter still presses
Cancel there. Chromium sets a dialog button's default flag after its style when it makes the
button, and the flag makes the button prominent, so `DialogClientView` sets the flag first, as it
does when it updates the button, and the style holds from the start.

A button in a bubble or dialog shows its focus ring only once Tab or an arrow key brought the
focus to it (`FocusRing::ShouldPaint()`), as on the settings pages, where no ring is left behind by
a click. A dialog focuses one of its buttons as it opens, and page info the Back button of a page
it opens, and Chromium ringed them after the click that did it (Cancel in the Install app dialog).
Outside bubbles a focus set directly, as in the toolbar's keyboard mode, comes from the keyboard,
so buttons there keep their rings, and so do text fields everywhere.

## Tooltips

A tooltip is a small card in the settings' `secondary` fill with the text's colour and the
hairline of a bubble (`kColorTooltip*`, and `tooltip_view_aura.cc` for the edge, which Chromium
drew in the text's colour). The tooltip's widget has no parent and took the desktop's colours, so a
dark browser on a light desktop showed white tooltips framed in black; it takes the colours of the
window it is shown for (`tooltip_aura.cc`), and so the browser's theme and colour mode. The tooltips
of the WebUI pages (`cr-tooltip` with `zelium-ui`, `docs/webui-design.md`) are drawn by the page
and keep their inverted card.

## The icon a bubble opens from

An icon in the address field (page info, a page action, a content setting) stays pressed while its
bubble is open. Its ink drop clips to a round rect, as a toolbar button's does
(`IconLabelBubbleView::HighlightPathGenerator::GetRoundRect()`). Chromium gave it only a path, which
made the ink drop mask its ripple with a layer, and at a fractional scale such as 1.25 that mask let
a column of the pressed ripple through beside the plate: a grey strip one pixel wide next to the page
info icon while page info was open (the user, 2026-12-17). The hover highlight never showed it.
The squircle corners brought the mask back, and the strip with it (2026-12-18):
`InkDropHost::AddInkDropClip()` took the icon's round rect for a squircle and masked it. It now
asks for the path the mask would draw, which for these icons is still the round rect, so they get
the clip alone again (`docs/squircles.md`).

## Colours

As with the menus, the colours apply without a theme the user picked, the condition of Zen's
default colours (`zelium_color_mixer.cc`), in dark and light. An extension, GTK or Qt theme keeps
Chromium's colours for bubbles and controls, which follow it, with the new geometry.
`kColorDialogBackground` and `kColorButton*` also colour some WebUI through the colour pipeline,
which a page with `zelium-ui` maps over with its own tokens.

The memory gauge of the Memory Saver bubble draws its arc in the primary button's colour, so it
follows without a change of its own.
