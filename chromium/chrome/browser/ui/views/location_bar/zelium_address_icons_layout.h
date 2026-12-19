// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_LOCATION_BAR_ZELIUM_ADDRESS_ICONS_LAYOUT_H_
#define CHROME_BROWSER_UI_VIEWS_LOCATION_BAR_ZELIUM_ADDRESS_ICONS_LAYOUT_H_

class LocationBarView;

namespace gfx {
class Rect;
}  // namespace gfx

namespace zelium {

// The part of LocationBarView::Layout() for the icons of a field in the tab
// strip, which are at its end and come and go, see zelium/address_icons.h.
// Shows or hides them and gives `text_bounds`, the bounds of the text, the
// room of what is out of sight. `keep_shown` is whether the field has
// something the user is to see, which keeps the icons in sight. `field` is
// the field's local bounds without its rounded ends. A field elsewhere gets
// its icons back as Chromium has them. Either way a centered address is in the
// middle of `field` while it has the room, so icons such as the zoom don't
// move it.
void LayoutAddressIcons(LocationBarView& location_bar,
                        bool keep_shown,
                        const gfx::Rect& field,
                        gfx::Rect& text_bounds);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_LOCATION_BAR_ZELIUM_ADDRESS_ICONS_LAYOUT_H_
