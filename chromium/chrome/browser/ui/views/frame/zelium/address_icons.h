// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_ADDRESS_ICONS_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_ADDRESS_ICONS_H_

#include <optional>
#include <string>
#include <string_view>

#include "chrome/browser/ui/views/frame/zelium/address_icons_mode.h"

class BrowserView;

namespace views {
class View;
}  // namespace views

namespace zelium {

// zelium: in the tab strip the address field is the address alone, as in Zen.
// Its icons (the site's, the page's actions) are all at its end, the site's
// last, and in sight only while the pointer is over the strip, the focus is
// in the field or one of them has a bubble open. They keep their places
// meanwhile, so what anchors to one still finds it. See
// docs/compact-layout.md. What they are to be is an AddressIcons, see
// address_icons_mode.h.

// What `location_bar`'s icons are to be now. For its layout.
AddressIcons GetAddressIcons(const views::View& location_bar);

// Whether `location_bar` is in the strip, with all its icons at its end.
bool HasAddressIconsAtEnd(const views::View& location_bar);

// Fades `icon` in or out, or with `animate` off sets it at once. A hidden one
// takes no events of the pointer.
void SetAddressIconShown(views::View& icon, bool shown, bool animate = true);

// Gives `icon` back what SetAddressIconShown() took, for kAsInChromium.
void ResetAddressIcon(views::View& icon);

// Looks again at what keeps the icons of `location_bar` in sight; for when
// the focus moved.
void UpdateAddressIcons(views::View& location_bar);

// The field was laid out: one of its icons may be about to get a bubble,
// which keeps them all in sight. Looks for it a moment later.
void OnAddressLaidOut(views::View& location_bar);

// The toolbar went into `region` or left it: what the field shows depends on
// where it is, so it is brought up to date, a moment later.
void OnAddressMoved(views::View& region);

// Starts to follow the pointer over `region`, the strip the toolbar is in.
// Does nothing for a strip that is followed already.
void WatchStripForAddressIcons(views::View& region, BrowserView& browser_view);

// Shortens Chromium's default search-engine placeholder ("Search <engine> or
// type a URL") where UsesShortMenuLabels(): "Search" in the narrow sidebar
// field (keeping "Search with <engine>" for screen readers), and "Search with
// <engine>" in wider fields (top toolbar and powerbar).
void FormatOmniboxPlaceholder(
    const views::View& location_bar,
    std::u16string_view search_engine,
    std::u16string& placeholder_text,
    std::optional<std::u16string>& a11y_placeholder_text);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_ADDRESS_ICONS_H_
