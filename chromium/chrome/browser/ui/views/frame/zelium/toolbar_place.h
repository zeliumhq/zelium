// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_TOOLBAR_PLACE_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_TOOLBAR_PLACE_H_

namespace zelium {

// A boolean pref: the toolbar is a bar across the top of the window, above
// the vertical tab strip and the page, and not in the strip. In compact
// mode the bar is Helium's top chrome. Here and not in
// chrome/common/pref_names.h, which most of the browser includes. See
// docs/top-bar.md.
inline constexpr char kToolbarOnTopPref[] = "zelium.toolbar_on_top";

// A boolean pref, on by default: the window has minimize, maximize and close
// of its own, the frame's in the toolbar on top or zelium's with the toolbar
// in the strip (window_controls.h). Off, there are none, and the window is
// closed and moved with keys and the desktop's own ways. With the system
// title bar the desktop draws them whatever this says. "Window controls" in
// the settings. See docs/compact-layout.md.
inline constexpr char kWindowControlsPref[] = "zelium.window_controls";

// A dictionary pref: where the user dragged the buttons of the toolbar in
// the strip. Its keys are the strip's six zones, "top_start", "top_end",
// "foot_start", "foot_center", "foot_end" and "above_foot", each with the list
// of its buttons' names in their order. A button no list has is where it is by
// default. See docs/toolbar-zones.md.
inline constexpr char kToolbarZonesPref[] = "zelium.toolbar_zones";

// A boolean pref, on by default: the address field of the toolbar on top is
// in the middle of the window whatever is beside it, and narrows evenly
// rather than move off the middle when the buttons beside it leave it less
// room. Helium's "Centered address bar" (kHeliumCenteredLocationBar) did that
// as far as the field fit in the middle, and centers the address in the
// field now. "Centered bar" in the settings. See docs/top-bar.md.
inline constexpr char kCenteredAddressBarPref[] = "zelium.centered_address_bar";

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_TOOLBAR_PLACE_H_
