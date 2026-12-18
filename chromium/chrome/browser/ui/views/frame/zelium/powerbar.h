// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_POWERBAR_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_POWERBAR_H_

#include "chrome/browser/ui/tabs/tab_enums.h"
#include "third_party/skia/include/core/SkColor.h"

class BrowserView;
class BrowserWindowInterface;
class LocationBarView;
class OmniboxMatchCellView;
class OmniboxTextView;
struct AutocompleteMatch;

namespace gfx {
class FontList;
class Rect;
class RenderText;
}  // namespace gfx

namespace views {
class MdTextButton;
class View;
}  // namespace views

// The powerbar: the window's address field, shown in the middle of the window
// in place of a new tab. What is typed there opens in a new tab; leaving it
// opens nothing. It is the toolbar's own address field, moved into a panel
// over the page and put back afterwards. See docs/powerbar.md.
namespace zelium {

// Opens the powerbar in `browser`'s window. False when the window can't have
// one (no address field, not a normal browser window); the caller opens a new
// tab then.
bool ShowPowerbar(BrowserWindowInterface* browser);

// The new tab command or a new tab button, from the user: the powerbar, or a
// new tab where there is no powerbar to show. chrome::NewTab() itself always
// opens a tab, for the code that needs one.
void NewTabFromUser(BrowserWindowInterface* browser, NewTabTypes context);

// Puts the address field back into the toolbar. Does nothing while the
// powerbar is closed.
void HidePowerbar(BrowserView& browser_view);

bool IsPowerbarOpen(const BrowserView& browser_view);

// What the address field holds is about to be opened. Closes the powerbar and
// says whether it was open: the navigation goes to a new tab then.
bool TakePowerbarNavigation(BrowserWindowInterface* browser);

// The address field lost the focus: an open powerbar closes.
void OnPowerbarAddressBlurred(LocationBarView& location_bar);

// The state of `location_bar` is being kept for the tab it leaves, in the
// middle of a tab switch: LocationBarView::SaveStateToContents(), which keeps
// none for that tab while the field is in the powerbar (the powerbar dropped
// what was typed for it as it opened). An open powerbar closes a task later,
// not within the switch, and the field keeps what the next tab gives it.
void ClosePowerbarOf(LocationBarView& location_bar);

// The suggestions of `location_bar` now take `bounds`, the field included;
// empty when they closed. The powerbar's panel is under all of it.
void OnPowerbarPopupBounds(LocationBarView& location_bar,
                           const gfx::Rect& bounds);

// The suggestions `rows` of `location_bar` (OmniboxPopupViewViews) are about
// to open. In the powerbar they go into its card, under the field, without a
// window of their own, and this says so: the card, the field and the rows are
// one layer, which comes and goes as one. False elsewhere, and the caller
// opens its window.
bool HoldPowerbarRows(LocationBarView& location_bar, views::View& rows);

// Whether `rows` are open in the powerbar's card.
bool ArePowerbarRows(const views::View& rows);

// The rows the powerbar holds show their first matches: a card that waited
// for them comes in with them in it.
void ShowPowerbarRows(LocationBarView& location_bar);

// `rows` closed, if the powerbar held them. A card that goes keeps them as
// last painted; one that stays lets them go.
void ReleasePowerbarRows(LocationBarView& location_bar, views::View& rows);

// For OmniboxPopupViewViews::OnContentsChanged(): whether the powerbar puts
// off redrawing `rows`, open in its card, until the autocomplete providers
// are done (`results_done`). A key's first pass holds only the providers that
// answer at once and is replaced a frame later, so drawn at once the card
// lost and regained rows on every key (the user, 2026-12-18). The powerbar
// redraws the rows from the newest results when they are done, or after
// kRowsWait at most. False when the rows are to be redrawn now.
bool DeferPowerbarRowsUpdate(LocationBarView& location_bar,
                             views::View& rows,
                             bool results_done);

// Redraws the rows of `location_bar` now if DeferPowerbarRowsUpdate() put
// that off, so that they match the results a line is looked up in.
void FlushPowerbarRowsUpdate(LocationBarView& location_bar);

// Whether `view` is in the powerbar's card: the field, the suggestions' rows
// or the card around them. A press there doesn't close the suggestions, which
// upstream closes on a press in the browser window outside the field
// (LocationBarView::ShouldCloseOmniboxPopup()): its popup is a window of its
// own, the powerbar's rows are in the browser window. The rows ask it too,
// each for itself, for the room they have (powerbar_state.h).
bool IsInPowerbarCard(const views::View& view);

// Whether `view` is in a powerbar's card that has the classic look
// (kPowerbarClassicPref, read as the powerbar opens): 640 DIP wide, rounded
// at 12, a magnifier before the field's text and each site's address inline
// before its title. The default look is Aster's command bar (the user,
// 2026-12-17): a narrower, rounder card with a hairline, larger text alone in
// the field, and each site's title with its host at the row's far end. See
// docs/powerbar.md.
bool IsInClassicPowerbarCard(const views::View& view);

// Whether `location_bar` is in the powerbar's panel.
bool IsInPowerbar(const LocationBarView& location_bar);

// Whether `location_bar` is in a powerbar of the default look: its text is
// larger (GetPowerbarFieldFont()), nothing stands before it while it is
// empty or typed in, and it spans the card's top, just inside the hairline.
bool HasPowerbarFieldLook(const LocationBarView& location_bar);

// The radius of the top corners of the field's background in the default
// look: the card's, a little inside its corners, which the field's own
// radius would cross. The background is the card's colour, and opaque, which
// the labels in the field ask of what is under their subpixel text.
float GetPowerbarFieldTopRadius(const LocationBarView& location_bar);

// `font_list`, the font of the field's text in a toolbar, as the field has it
// where it is now: 16 DIP in the default look's powerbar.
gfx::FontList GetPowerbarFieldFont(const LocationBarView& location_bar,
                                   const gfx::FontList& font_list);

// What the field's content is further from the field's ends in the powerbar
// than in a toolbar; 0 in a toolbar.
int GetPowerbarFieldPadding(const LocationBarView& location_bar);

// For LocationBarView::Layout(), which comes in with Chromium's values: in
// the default look the text starts and ends PowerbarPanel::kTextInset from
// the card's edges when nothing is laid out before it (`leading_decoration`,
// a keyword chip, say, which the text follows as in a toolbar), and the text
// and what is beside it are in a band in the middle of the taller field:
// `vertical_padding` above and below it.
void FitPowerbarFieldLayout(const LocationBarView& location_bar,
                            bool leading_decoration,
                            int& text_left,
                            int& text_right,
                            int& vertical_padding);

// How far below the top of the powerbar's card the suggestions' rows start.
int GetPowerbarRowsTop(const LocationBarView& location_bar);

// The suggestions' rows in a card of the default look (powerbar_row_look.cc,
// docs/powerbar.md). Each is for a function of the omnibox's row views,
// which come in with Chromium's values and keep them elsewhere: in a
// toolbar's popup and in a classic card.
//
// Whether `view`, a row or a view in it, is in a card of the default look.
bool HasPowerbarRowLook(const views::View& view);

// For OmniboxMatchCellView::OnMatchUpdate(), after it set the texts of
// `match` in `cell`: a site's row shows the page's title, then the site's
// host, dimmed, at the row's far end (LayoutPowerbarRow()); a row of another
// kind keeps its texts. Neither bolds what matches what was typed, and the
// title, the row's first text, is medium weight (StylePowerbarRowText()).
void SetPowerbarRowTexts(OmniboxMatchCellView& cell,
                         const AutocompleteMatch& match);

// For OmniboxMatchCellView::Layout(), after it laid out the texts: a site's
// row has its host at its far end and the title before it, which gives way
// first.
void LayoutPowerbarRow(OmniboxMatchCellView& cell);

// For OmniboxTextView::ReapplyStyling(), as it styles `render_text`, the
// text of `text_view`: in the default look the weight of a row's title, and
// Chromium's for a text that is no title.
void StylePowerbarRowText(const OmniboxTextView& text_view,
                          gfx::RenderText& render_text);

// For OmniboxMatchCellView::GetImageIndent(), GetTextIndent() and
// GetInsets(): where a row's icon and text start and how far its text ends
// from the cell's end. `value` is Chromium's.
int GetPowerbarRowImageIndent(const views::View& cell, int value);
int GetPowerbarRowTextIndent(const views::View& cell, int value);
int GetPowerbarRowEndInset(const views::View& cell, int value);

// For OmniboxResultView::GetPopupCellBackground(): the radius of `row`'s
// highlight; `radius` is Chromium's.
float GetPowerbarRowRadius(const views::View& row, float radius);

// For OmniboxResultView, as the buttons at a row's end may change: as its
// match is set and as it is hovered or selected, `active`, or no longer.
// In a classic card the row keeps the place of its remove button free while
// the button is hidden (a margin of `button_row`), so what is at the row's
// far end doesn't step aside for it. In the default look the place is free
// for the host; a site's row shows its buttons, the switch to an open tab,
// only while it is active, in place of the host. Anywhere else, or for a row
// that is no site's, `button_row` is as Chromium has it. The buttons take the
// row's look here too (StylePowerbarRowButton()).
void UpdatePowerbarRowEnd(OmniboxMatchCellView& cell,
                          views::View& button_row,
                          const views::View& remove_button,
                          bool active);

// For the buttons at a row's end (omnibox_suggestion_button_row_view.cc), the
// switch to an open tab among them. StylePowerbarRowButton(), as `button`'s
// theme changes, and from UpdatePowerbarRowEnd() as the row's look changes
// without that (a row that moves between the card and a toolbar's popup in
// one theme, a card that turns classic): in the default look a chip of
// text, smaller and without the icon, with the corners of the row's
// highlight; elsewhere Chromium's button again, its icon too.
// TintPowerbarRowButton(), as the button paints its background: the card's
// fill and a neutral border, for Chromium's `fill` and `stroke`; on a dark
// card a translucent white of both, a step lighter than what is under the
// chip; Chromium's in a theme of high contrast or forced colours.
void StylePowerbarRowButton(views::MdTextButton& button);
void TintPowerbarRowButton(const views::View& button,
                           SkColor& fill,
                           SkColor& stroke);

// What keeps the address field's place among `parent`'s children while the
// field is in the powerbar; null otherwise.
views::View* GetPowerbarPlaceholder(const views::View& parent);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_POWERBAR_H_
