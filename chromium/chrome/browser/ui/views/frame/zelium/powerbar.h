// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_POWERBAR_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_POWERBAR_H_

#include "chrome/browser/ui/tabs/tab_enums.h"

class BrowserView;
class BrowserWindowInterface;
class LocationBarView;

namespace gfx {
class Rect;
}

namespace views {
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

// Whether `view` is in the powerbar's card: the field, the suggestions' rows
// or the card around them. A press there doesn't close the suggestions, which
// upstream closes on a press in the browser window outside the field
// (LocationBarView::ShouldCloseOmniboxPopup()): its popup is a window of its
// own, the powerbar's rows are in the browser window. The rows ask it too,
// each for itself, for the room they have (powerbar_state.h).
bool IsInPowerbarCard(const views::View& view);

// Whether `location_bar` is in the powerbar's panel.
bool IsInPowerbar(const LocationBarView& location_bar);

// What the field's content is further from the field's ends in the powerbar
// than in a toolbar; 0 in a toolbar.
int GetPowerbarFieldPadding(const LocationBarView& location_bar);

// What keeps the address field's place among `parent`'s children while the
// field is in the powerbar; null otherwise.
views::View* GetPowerbarPlaceholder(const views::View& parent);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_POWERBAR_H_
