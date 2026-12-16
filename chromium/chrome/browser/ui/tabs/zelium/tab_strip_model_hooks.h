// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_TABS_ZELIUM_TAB_STRIP_MODEL_HOOKS_H_
#define CHROME_BROWSER_UI_TABS_ZELIUM_TAB_STRIP_MODEL_HOOKS_H_

// zelium: what tab_strip_model.cc calls of zelium's code.
#include "chrome/browser/ui/essentials/essentials_util.h"
#include "chrome/browser/ui/tabs/tab_strip_user_gesture_details.h"
#include "chrome/browser/ui/tabs/tree/tab_tree_model.h"

class TabStripModel;

namespace zelium {

// A copy of the declaration in
// chrome/browser/ui/views/frame/zelium/tab_cycler.h, which documents it, so
// that tab_strip_model.cc doesn't rebuild with that header.
bool CycleTabs(TabStripModel& model,
               bool forward,
               TabStripUserGestureDetails detail);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_TABS_ZELIUM_TAB_STRIP_MODEL_HOOKS_H_
