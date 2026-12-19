// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_TABS_ZELIUM_TAB_MENU_ICONS_H_
#define CHROME_BROWSER_UI_TABS_ZELIUM_TAB_MENU_ICONS_H_

#include <memory>

#include "components/tabs/public/tab_interface.h"
#include "ui/menus/simple_menu_model.h"

class TabStripModel;

namespace zelium {

// The command of Close multiple, the submenu of a tab's menu that holds Close
// other tabs, Close tabs above and Close tabs below. TabMenuModel answers for
// it itself, as TabStripModel has no such command. It is above the dynamic ids
// of the menu's other submenus (tab_menu_model.h) and below the Essentials'
// and the workspaces' commands (essentials_menu.h, workspace_tab_menu.h).
inline constexpr int kCloseMultipleTabsCommandId = 3001;

// Adds Close multiple to `model`, the menu of `context_tab` in `tab_strip`,
// with a submenu of Close other tabs, Close tabs above (to the left) and Close
// tabs below (to the right), the last two named for the strip's direction and
// the language's. An item that would close no tab is disabled, and nothing is
// added when none would close one. `delegate`, the menu's own, runs the
// submenu's commands; `submenu` keeps the submenu for as long as the menu.
void AddCloseMultipleTabsItem(ui::SimpleMenuModel& model,
                              ui::SimpleMenuModel::Delegate* delegate,
                              TabStripModel& tab_strip,
                              tabs::TabHandle context_tab,
                              std::unique_ptr<ui::SimpleMenuModel>& submenu);

// Puts lucide icons on the items of `model`, the menu of `context_tab` in
// `tab_strip`, as Sonora's menus draw one before every item (docs/menus.md).
// Call it once the menu is built, since an item that toggles (pin, mute) gets
// the icon of what it will do. Close multiple's submenu gets them too; the
// items of other submenus keep their own.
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
