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
edge. Other `HoverButton`s keep their rectangles, since some, as in the extensions menu, stand in a
row with other buttons.

## Controls

The controls are those of zelium's settings pages (`docs/webui-design.md`), from
`zelium_tokens.css`:

- a button is 30 DIP tall with 12 DIP at its sides, 10 before an icon, and rounded at 7, where
  Chromium's was 34 tall with 14 at the sides (`MdTextButton::CalculateDefaultPadding()`)
- the outline button has the card behind it and an `input` edge, the primary one (Chromium's
  prominent style) is `primary` with `primary-foreground` text, the secondary one (tonal)
  `secondary`. A disabled primary or secondary button looks like a disabled outline one, at half
  the colour
- the switch is a 32 by 18 track with a 16 DIP thumb that keeps its size on, off and pressed,
  `primary` and `primary-foreground` while on, settings' off colours while off, and no halo grows
  round the thumb under the pointer (`toggle_button.cc`). Chromium's was 26 by 16 with a thumb of 8
  DIP off and 12 on
- links and the focus ring are in the text's colour, the ring settings' translucent `ring`.
  Chromium tinted buttons, switches, links and rings with the theme's accent, the lavender in the
  user's screenshots

The Install app dialog, in both its simple and its detailed form, draws Install as the primary
button and Cancel as the outline one. Chromium makes Cancel the dialog's default button there, so
that Enter does not install an app, and a default button takes the primary style, which left a
filled Cancel beside a dimmer Install. Cancel is still the button Enter presses
(`web_app_simple_install_dialog.cc`, `web_app_detailed_install_dialog.cc`).

A button in a bubble or dialog shows its focus ring only once Tab or an arrow key brought the
focus to it (`FocusRing::ShouldPaint()`), as on the settings pages, where no ring is left behind by
a click. A dialog focuses one of its buttons as it opens, and page info the Back button of a page
it opens, and Chromium ringed them after the click that did it (Cancel in the Install app dialog).
Outside bubbles a focus set directly, as in the toolbar's keyboard mode, comes from the keyboard,
so buttons there keep their rings, and so do text fields everywhere.

## Colours

As with the menus, the colours apply without a theme the user picked, the condition of Zen's
default colours (`zelium_color_mixer.cc`), in dark and light. An extension, GTK or Qt theme keeps
Chromium's colours for bubbles and controls, which follow it, with the new geometry.
`kColorDialogBackground` and `kColorButton*` also colour some WebUI through the colour pipeline,
which a page with `zelium-ui` maps over with its own tokens.

The memory gauge of the Memory Saver bubble draws its arc in the primary button's colour, so it
follows without a change of its own.
