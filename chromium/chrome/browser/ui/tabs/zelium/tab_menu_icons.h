// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_TABS_ZELIUM_TAB_MENU_ICONS_H_
#define CHROME_BROWSER_UI_TABS_ZELIUM_TAB_MENU_ICONS_H_

#include "components/tabs/public/tab_interface.h"

class TabStripModel;

namespace ui {
class SimpleMenuModel;
}  // namespace ui

namespace zelium {

// Puts lucide icons on the items of `model`, the menu of `context_tab` in
// `tab_strip`, as Sonora's menus draw one before every item (docs/menus.md).
// Call it once the menu is built, since an item that toggles (pin, mute) gets
// the icon of what it will do. Items of submenus keep their own.
void SetTabMenuIcons(ui::SimpleMenuModel& model,
                     TabStripModel& tab_strip,
                     tabs::TabHandle context_tab);

// Gives the items of `model`, the menu of `context_tab` in `tab_strip`, whose
// labels run long zelium's short ones, in English and the languages zelium
// translates them into (docs/menus.md).
void SetTabMenuLabels(ui::SimpleMenuModel& model,
                      TabStripModel& tab_strip,
                      tabs::TabHandle context_tab);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_TABS_ZELIUM_TAB_MENU_ICONS_H_
