// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/tabs/zelium/tab_menu_icons.h"

#include <optional>
#include <utility>

#include "base/i18n/rtl.h"
#include "chrome/browser/ui/essentials/essentials_menu.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model_delegate.h"
#include "chrome/browser/ui/tabs/vertical_tab_strip_state_controller.h"
#include "chrome/browser/ui/tabs/workspaces/workspace_model.h"
#include "chrome/browser/ui/tabs/workspaces/workspace_tab_menu.h"
#include "chrome/browser/ui/zelium_menu_labels.h"
#include "chrome/grit/zelium_strings.h"
#include "ui/base/models/image_model.h"
#include "ui/color/color_id.h"
#include "ui/menus/simple_menu_model.h"
#include "ui/views/controls/menu/menu_icons.h"

namespace zelium {

namespace {

using views::MenuIcon;

bool ShowsVerticalTabs(TabStripModel& tab_strip) {
  const auto* controller = tabs::VerticalTabStripStateController::From(
      tab_strip.delegate()->GetBrowserWindowInterface());
  return controller && controller->ShouldDisplayVerticalTabs();
}

std::optional<MenuIcon> GetTabMenuIcon(int command_id,
                                       TabStripModel& tab_strip,
                                       tabs::TabHandle context_tab) {
  switch (command_id) {
    case TabStripModel::CommandNewTabToRight:
      return MenuIcon::kPlus;
    case TabStripModel::CommandReload:
      return MenuIcon::kRotateCw;
    case TabStripModel::CommandDuplicate:
      return MenuIcon::kCopyPlus;
    case TabStripModel::CommandGoBack:
      return MenuIcon::kArrowLeft;
    case TabStripModel::CommandCopyURL:
      return MenuIcon::kLink;
    case TabStripModel::CommandCloseTab:
    case TabStripModel::CommandCloseAllTabs:
      return MenuIcon::kX;
    case TabStripModel::CommandCloseOtherTabs:
      return MenuIcon::kCopyX;
    case TabStripModel::CommandCloseTabsToLeft:
      if (ShowsVerticalTabs(tab_strip)) {
        return MenuIcon::kArrowUpToLine;
      }
      return base::i18n::IsRTL() ? MenuIcon::kArrowRightToLine
                                 : MenuIcon::kArrowLeftToLine;
    case TabStripModel::CommandCloseTabsToRight:
      if (ShowsVerticalTabs(tab_strip)) {
        return MenuIcon::kArrowDownToLine;
      }
      return base::i18n::IsRTL() ? MenuIcon::kArrowLeftToLine
                                 : MenuIcon::kArrowRightToLine;
    case TabStripModel::CommandTogglePinned:
      return tab_strip.WillContextMenuPin(context_tab) ? MenuIcon::kPin
                                                       : MenuIcon::kPinOff;
    case TabStripModel::CommandToggleTabMuted:
      return tab_strip.WillContextMenuMuteTabs(context_tab)
                 ? MenuIcon::kVolumeX
                 : MenuIcon::kVolume;
    case TabStripModel::CommandToggleSiteMuted:
      return tab_strip.WillContextMenuMuteSites(context_tab)
                 ? MenuIcon::kVolumeX
                 : MenuIcon::kVolume;
    case TabStripModel::CommandSendTabToSelf:
      return MenuIcon::kSend;
    case TabStripModel::CommandAddToReadLater:
      return MenuIcon::kBookOpen;
    case TabStripModel::CommandAddToNewGroup:
    case TabStripModel::CommandAddToNewGroupFromMenuItem:
    case TabStripModel::CommandAddToExistingGroup:
      return MenuIcon::kGroup;
    case TabStripModel::CommandRemoveFromGroup:
      return MenuIcon::kUngroup;
    case TabStripModel::CommandAddToSplit:
    case TabStripModel::CommandArrangeSplit:
      return MenuIcon::kColumns2;
    case TabStripModel::CommandSwapWithActiveSplit:
      return MenuIcon::kArrowRightLeft;
    case TabStripModel::CommandMoveToExistingWindow:
    case TabStripModel::CommandMoveTabsToNewWindow:
      return MenuIcon::kAppWindow;
    case TabStripModel::CommandToggleVertical:
      return MenuIcon::kPanelLeft;
    case TabStripModel::CommandDiscard:
      return MenuIcon::kMoon;
    case TabStripModel::CommandReturnToPinnedUrl:
    case kWorkspaceResetPinnedTabCommandId:
      return MenuIcon::kHouse;
    case TabStripModel::CommandUseCurrentUrlAsPinnedUrl:
    case kWorkspaceReplacePinnedUrlCommandId:
      return MenuIcon::kPin;
    case kOpenEssentialInNewTabCommandId:
      return MenuIcon::kSquareArrowOutUpRight;
    case kEditEssentialHomeCommandId:
    case kWorkspaceRenameTabCommandId:
      return MenuIcon::kPencil;
    case kLoadEssentialInBackgroundCommandId:
      return MenuIcon::kRefreshCw;
    case kWorkspacePinTabCommandId: {
      const WorkspaceModel* workspaces = WorkspaceModel::ForModel(&tab_strip);
      return workspaces && workspaces->IsPinned(context_tab.Get())
                 ? MenuIcon::kPinOff
                 : MenuIcon::kPin;
    }
    case kWorkspaceMoveToCommandId:
      return MenuIcon::kArrowRightLeft;
    default:
      return std::nullopt;
  }
}

}  // namespace

void SetTabMenuIcons(ui::SimpleMenuModel& model,
                     TabStripModel& tab_strip,
                     tabs::TabHandle context_tab) {
  for (size_t index = 0; index < model.GetItemCount(); ++index) {
    const std::optional<MenuIcon> icon =
        GetTabMenuIcon(model.GetCommandIdAt(index), tab_strip, context_tab);
    if (!icon) {
      continue;
    }
    // "Remove from Essentials" is drawn in the danger colour, its icon too.
    if (model.GetElementIdentifierAt(index) == kRemoveFromEssentialsMenuItem) {
      model.SetIcon(index, ui::ImageModel::FromVectorIcon(
                               views::GetMenuVectorIcon(*icon),
                               ui::kColorSysError, views::kMenuIconSize));
      continue;
    }
    model.SetIcon(index, views::GetMenuIcon(*icon));
  }
}

void SetTabMenuLabels(ui::SimpleMenuModel& model,
                      TabStripModel& tab_strip,
                      tabs::TabHandle context_tab) {
  // Chromium's labels name the tab or tabs the menu acts on, which the menu of
  // a tab doesn't need to.
  constexpr std::pair<int, int> kLabels[] = {
      {TabStripModel::CommandMoveToExistingWindow,
       IDS_ZELIUM_MENU_MOVE_TO_ANOTHER_WINDOW},
      {TabStripModel::CommandMoveTabsToNewWindow,
       IDS_ZELIUM_MENU_MOVE_TO_NEW_WINDOW},
      {TabStripModel::CommandAddToReadLater,
       IDS_ZELIUM_MENU_ADD_TO_READING_LIST},
      {TabStripModel::CommandAddToNewGroup, IDS_ZELIUM_MENU_ADD_TO_NEW_GROUP},
      {TabStripModel::CommandAddToExistingGroup, IDS_ZELIUM_MENU_ADD_TO_GROUP},
      {TabStripModel::CommandSwapWithActiveSplit,
       IDS_ZELIUM_MENU_MOVE_INTO_SPLIT_VIEW},
  };
  for (const auto& [command_id, message_id] : kLabels) {
    SetShortMenuLabel(model, command_id, message_id);
  }
  // "Add tab to new split view" on the active tab, "New split view with
  // current tab" on another.
  SetShortMenuLabel(model, TabStripModel::CommandAddToSplit,
                    context_tab.Get() == tab_strip.GetActiveTab()
                        ? IDS_ZELIUM_MENU_ADD_TO_SPLIT_VIEW
                        : IDS_ZELIUM_MENU_SPLIT_WITH_CURRENT_TAB);
}

}  // namespace zelium
