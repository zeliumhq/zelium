// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_ESSENTIALS_ESSENTIALS_MENU_H_
#define CHROME_BROWSER_UI_ESSENTIALS_ESSENTIALS_MENU_H_

#include <stddef.h>

#include <memory>
#include <optional>

#include "components/tabs/public/tab_interface.h"
#include "ui/base/interaction/element_identifier.h"
#include "ui/color/color_id.h"

class TabStripModel;

namespace ui {
class SimpleMenuModel;
}  // namespace ui

// The tab context menu of Essentials, which TabMenuModel builds instead of
// the menu of normal tabs. See docs/essentials-behaviour.md, "Context menu".
namespace zelium {

// Commands of the Essentials menu that TabStripModel doesn't have, so
// TabMenuModel runs them itself. Like the dynamic ids that tab_menu_model.h
// lists, they don't overlap with the commands of its other menus.
inline constexpr int kOpenEssentialInNewTabCommandId = 3101;
inline constexpr int kEditEssentialHomeCommandId = 3102;
inline constexpr int kLoadEssentialInBackgroundCommandId = 3103;

// "Remove from Essentials", which is drawn in the danger colour.
DECLARE_ELEMENT_IDENTIFIER_VALUE(kRemoveFromEssentialsMenuItem);

// Builds the Essentials menu into model if the tabs that the menu of
// context_tab of tab_strip acts on all are Essentials, and returns whether it
// did. split_mute_submenu keeps the submenu that mutes the sites of a split.
bool BuildEssentialsMenu(
    ui::SimpleMenuModel& model,
    TabStripModel& tab_strip,
    tabs::TabHandle context_tab,
    std::unique_ptr<ui::SimpleMenuModel>& split_mute_submenu);

// Turns the pin item of model, the menu of normal tabs, into "Add to
// Essentials" or "Remove from Essentials" in windows that keep Essentials.
void UpdateEssentialsPinItem(ui::SimpleMenuModel& model,
                             TabStripModel& tab_strip,
                             tabs::TabHandle context_tab);

// Gives the "Add to Essentials" item at index of model the count of the tiles
// in the grid from 10 on, and disables it if new_tiles more don't fit.
void SetAddToEssentialsItemState(ui::SimpleMenuModel& model,
                                 size_t index,
                                 size_t tiles,
                                 size_t new_tiles);

// Returns whether the Essentials menu command command_id is enabled for
// context_tab of tab_strip, or nullopt for other commands.
std::optional<bool> IsEssentialsCommandEnabled(int command_id,
                                               TabStripModel& tab_strip,
                                               tabs::TabInterface* context_tab);

// Runs the Essentials menu command command_id for context_tab of tab_strip.
// Returns false for other commands.
bool ExecuteEssentialsCommand(int command_id,
                              TabStripModel& tab_strip,
                              tabs::TabInterface* context_tab);

// Returns the text colour of the item at index of model if it has its own.
std::optional<ui::ColorId> GetEssentialsMenuItemColor(
    const ui::SimpleMenuModel& model,
    size_t index);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_ESSENTIALS_ESSENTIALS_MENU_H_
