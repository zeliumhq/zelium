// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_TABS_ZELIUM_TAB_SELECTION_RESET_H_
#define CHROME_BROWSER_UI_VIEWS_TABS_ZELIUM_TAB_SELECTION_RESET_H_

class TabStripModel;

namespace views {
class View;
}  // namespace views

namespace zelium {

// Makes a press anywhere in the window of `tab_strip_view`, the vertical
// TabStripView of the browser whose strip is `model`, leave only the active
// tab selected, unless the press is on a tab, a tab group's header or a split.
// A press with Ctrl or Shift, which builds a selection, keeps it, and so do
// menus and bubbles, which are windows of their own. See docs/tab-press.md.
void EnableTabSelectionReset(views::View* tab_strip_view, TabStripModel* model);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_TABS_ZELIUM_TAB_SELECTION_RESET_H_
