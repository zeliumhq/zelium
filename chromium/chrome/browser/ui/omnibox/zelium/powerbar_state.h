// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_OMNIBOX_ZELIUM_POWERBAR_STATE_H_
#define CHROME_BROWSER_UI_OMNIBOX_ZELIUM_POWERBAR_STATE_H_

class LocationBar;

namespace views {
class View;
}  // namespace views

// What the omnibox's own code is to know of the powerbar, which is views code
// above it (chrome/browser/ui/views/frame/zelium/powerbar.h). See
// docs/powerbar.md.
namespace zelium {

// A boolean pref: the powerbar opens as a field alone, without the sites the
// user visits most under it. Also read by
// components/omnibox/browser/zelium_most_visited_sites.h, by this name.
inline constexpr char kPowerbarCompactPref[] = "zelium.powerbar_compact";

// A boolean pref: the powerbar has its classic look (a wider, squarer card
// with a magnifier in the field and each site's address inline before its
// title) instead of the default one. Read as the powerbar opens.
inline constexpr char kPowerbarClassicPref[] = "zelium.powerbar_classic";

// The suggestions under the powerbar's field have more room than those of a
// field in the toolbar: a row's height, how far a row is from the card's
// sides, and what is left under the last row. Functions, not constants, so
// that a new value rebuilds powerbar_state.cc alone, not the omnibox's views.
// A row asks IsInPowerbarCard() for itself whether they are its own, and
// passes itself where the classic look and the default one differ.
int GetPowerbarRowHeight(const views::View& row);
int GetPowerbarRowSideInset();
int GetPowerbarRowsBottomPadding();

// Whether `view` is in the powerbar's card: the field, the suggestions' rows
// or the card around them. The omnibox's row views ask it for themselves
// (OmniboxRowView::GetInsets(), OmniboxMatchCellView, the button row's
// layout, zelium_omnibox_popup_hooks.h), so a row in one window's powerbar
// has the room above and a toolbar's row, in that window or any other, keeps
// upstream's while it is open. A copy of the declaration in
// chrome/browser/ui/views/frame/zelium/powerbar.h, which has its
// documentation; defined with the powerbar's views code (powerbar_rows.cc).
bool IsInPowerbarCard(const views::View& view);

// Whether `view` is in a powerbar's card that has the classic look
// (kPowerbarClassicPref). Also a copy of a declaration in powerbar.h.
bool IsInClassicPowerbarCard(const views::View& view);

// Says that `location_bar` is in a powerbar now, or no longer. One field at
// a time: a powerbar closes when its field loses the focus. The window that
// closes its powerbar may do so after another opened one, and leaves that
// one's field alone. UI thread only.
void SetPowerbarField(const LocationBar* location_bar, bool in_powerbar);

// Whether `location_bar` is in a powerbar: its field is a new tab's, whatever
// page is under it.
bool IsPowerbarField(const LocationBar* location_bar);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_OMNIBOX_ZELIUM_POWERBAR_STATE_H_
