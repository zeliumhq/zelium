// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_TAB_CYCLER_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_TAB_CYCLER_H_

#include "chrome/browser/ui/tabs/tab_strip_user_gesture_details.h"

class TabStripModel;

// Ctrl+Tab in the order the tabs were last used, with a row of previews in the
// middle of the window, as Zen has it. See docs/tab-cycling.md.
namespace zelium {

// One press of Ctrl+Tab (`forward`) or Ctrl+Shift+Tab in the window of
// `model`, with tab cycling in recently used order on. While Ctrl is held the
// presses move a selection in the preview, and the selected tab is activated
// when Ctrl is released; a press without Ctrl activates the previous tab at
// once. Returns false when `model` belongs to no browser view, and the caller
// cycles as Helium does.
bool CycleTabs(TabStripModel& model,
               bool forward,
               TabStripUserGestureDetails detail);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_TAB_CYCLER_H_
