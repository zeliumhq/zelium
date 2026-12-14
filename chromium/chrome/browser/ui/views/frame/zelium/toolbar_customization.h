// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_TOOLBAR_CUSTOMIZATION_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_TOOLBAR_CUSTOMIZATION_H_

class BrowserView;

namespace zelium {

// zelium: the "Customize Chromium" side panel pins and unpins toolbar
// buttons. With the toolbar in a tab strip that zen mode ("Compact mode")
// hides, the user would not see what a switch in the panel does, so the strip
// stays in sight while the panel is open. See docs/frameless.md.

// Whether the side panel of `browser_view` shows "Customize Chromium", or
// the user drags a button of the toolbar in the strip.
bool IsCustomizingToolbar(const BrowserView& browser_view);

// Has `browser_view` look again at what keeps its hidden chrome in sight
// whenever its side panel opens, closes or shows something else. Once per
// BrowserView, after it has its side panel.
void WatchToolbarCustomization(BrowserView& browser_view);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_TOOLBAR_CUSTOMIZATION_H_
