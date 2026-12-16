// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_TABS_WORKSPACES_WORKSPACE_TAB_MENU_H_
#define CHROME_BROWSER_UI_TABS_WORKSPACES_WORKSPACE_TAB_MENU_H_

#include <memory>
#include <optional>

#include "components/tabs/public/tab_interface.h"

class TabStripModel;

namespace ui {
class ImageModel;
class SimpleMenuModel;
}  // namespace ui

namespace zelium {

struct Workspace;

// Commands of the tab context menu for workspaces, which TabStripModel doesn't
// have. Their ids follow the Essentials' (essentials_menu.h).
inline constexpr int kWorkspacePinTabCommandId = 3201;
inline constexpr int kWorkspaceResetPinnedTabCommandId = 3202;
inline constexpr int kWorkspaceReplacePinnedUrlCommandId = 3203;
inline constexpr int kWorkspaceRenameTabCommandId = 3204;
inline constexpr int kWorkspaceMoveToCommandId = 3205;
// The items of the Move to Space submenu are this plus the item's index.
// The menu finds a command by its id in the whole menu, so they need ids of
// their own. With ids from 0 the first workspace's item runs Chromium's New
// Tab Below.
inline constexpr int kWorkspaceMoveToFirstCommandId = 3301;

// Zen's items for the workspaces in the tab context menu `model` of
// `context_tab` in `tab_strip`, which TabMenuModel puts in its groups
// (docs/menus.md). None of them is added for Essentials and in windows without
// workspaces.
//
// Adds Pin Tab or Unpin Tab (in its workspace), and for a pinned tab Reset
// Pinned Tab and Replace Pinned URL with Current.
void AddWorkspacePinItems(ui::SimpleMenuModel& model,
                          TabStripModel& tab_strip,
                          tabs::TabHandle context_tab);

// Adds Rename….
void AddWorkspaceRenameItem(ui::SimpleMenuModel& model,
                            TabStripModel& tab_strip,
                            tabs::TabHandle context_tab);

// Adds Move to Space with the other workspaces, for the selected tabs when
// `context_tab` is one of them, if the window has more than one. `submenu`
// keeps the submenu for as long as the menu.
void AddMoveToWorkspaceItem(ui::SimpleMenuModel& model,
                            TabStripModel& tab_strip,
                            tabs::TabHandle context_tab,
                            std::unique_ptr<ui::SimpleMenuModel>& submenu);

// Whether `command_id` of the items above is enabled for `context_tab`, or
// nullopt for any other command.
std::optional<bool> IsWorkspaceTabCommandEnabled(
    int command_id,
    TabStripModel& tab_strip,
    tabs::TabInterface* context_tab);

// Runs `command_id` of the items above for `context_tab` and returns true, or
// returns false for any other command.
bool ExecuteWorkspaceTabCommand(int command_id,
                                TabStripModel& tab_strip,
                                tabs::TabInterface* context_tab);

// The icon of `workspace`'s item in a menu: its emoji, or for one without
// lucide's small circle, as the dot that stands for it in the switcher, so the
// names line up after the icons' column as every menu's labels do
// (docs/menus.md).
ui::ImageModel GetWorkspaceMenuIcon(const Workspace& workspace);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_TABS_WORKSPACES_WORKSPACE_TAB_MENU_H_
