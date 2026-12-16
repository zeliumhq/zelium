// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_ZELIUM_COMMAND_MENU_ICONS_H_
#define CHROME_BROWSER_UI_ZELIUM_COMMAND_MENU_ICONS_H_

#include <optional>

#include "ui/views/controls/menu/menu_icons.h"

namespace ui {
class SimpleMenuModel;
}  // namespace ui

namespace zelium {

// The lucide icon of Chromium's command `command_id`, one of the IDC_* ids of
// chrome/app/chrome_command_ids.h, in whichever menu shows it, or none. A
// menu's own small ids are below every IDC_* id and match none. See
// docs/menus.md.
std::optional<views::MenuIcon> GetCommandMenuIcon(int command_id);

// Has views give an item of any menu whose model gives it no icon the icon of
// its command (views::SetMenuIconResolver()). Called once, at startup.
void RegisterCommandMenuIcons();

// Puts GetCommandMenuIcon()'s icons on the items of `model`, over the icons
// Chromium gives a few of them, so no Material icon stands beside lucide's.
// Items of submenus take theirs as they show.
void SetCommandMenuIcons(ui::SimpleMenuModel& model);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_ZELIUM_COMMAND_MENU_ICONS_H_
