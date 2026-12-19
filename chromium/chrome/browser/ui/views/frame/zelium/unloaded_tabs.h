// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_UNLOADED_TABS_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_UNLOADED_TABS_H_

class BrowserView;

namespace zelium {

// zelium: the user chooses whether tabs and Essentials that aren't loaded
// have faded, grey favicons ("Dim unloaded tabs", "Dim unloaded Essentials"
// in the settings). Tells the window's tab icons what the profile says, now
// and whenever it changes. Once per BrowserView.
void WatchUnloadedTabDimming(BrowserView& browser_view);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_UNLOADED_TABS_H_
