// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/tabs/workspaces/workspace_tab_menu.h"

#include <set>
#include <string>
#include <utility>
#include <vector>

#include "base/memory/weak_ptr.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/workspaces/empty_tab.h"
#include "chrome/browser/ui/tabs/workspaces/workspace_model.h"
#include "chrome/grit/generated_resources.h"
#include "chrome/grit/zelium_strings.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/models/image_model.h"
#include "ui/menus/simple_menu_model.h"
#include "ui/views/controls/menu/menu_icons.h"

namespace zelium {

namespace {

// The submenu of "Move to Space": the workspaces but the one that holds all
// the tabs it moves. It moves the selected tabs when the menu is the one of a
// selected tab, as Chromium's own items do, else the menu's tab alone.
class MoveToWorkspaceMenu : public ui::SimpleMenuModel,
                            public ui::SimpleMenuModel::Delegate {
 public:
  MoveToWorkspaceMenu(WorkspaceModel& workspaces,
                      TabStripModel& tab_strip,
                      tabs::TabInterface* tab)
      : ui::SimpleMenuModel(this), workspaces_(workspaces.GetWeakPtr()) {
    if (tab_strip.IsTabSelected(tab_strip.GetIndexOfTab(tab))) {
      for (int i = 0; i < tab_strip.count(); ++i) {
        tabs::TabInterface* const selected = tab_strip.GetTabAtIndex(i);
        if (tab_strip.IsTabSelected(i) && !selected->IsPinned() &&
            !IsEmptyTab(selected)) {
          tabs_.push_back(selected->GetHandle());
        }
      }
    } else {
      tabs_.push_back(tab->GetHandle());
    }
    std::set<std::string> own;
    for (const tabs::TabHandle& handle : tabs_) {
      own.insert(workspaces.GetWorkspaceOf(handle.Get()));
    }
    for (size_t i = 0; i < workspaces.workspaces().size(); ++i) {
      const Workspace& workspace = workspaces.workspaces()[i];
      if (own.size() == 1 && own.contains(workspace.id)) {
        continue;
      }
      // The workspace's icon in the icons' column, as in its own menu.
      AddItemWithIcon(
          kWorkspaceMoveToFirstCommandId + static_cast<int>(ids_.size()),
          base::UTF8ToUTF16(workspace.name), GetWorkspaceMenuIcon(workspace));
      ids_.push_back(workspace.id);
    }
  }

  // ui::SimpleMenuModel::Delegate:
  void ExecuteCommand(int command_id, int event_flags) override {
    const size_t item =
        static_cast<size_t>(command_id - kWorkspaceMoveToFirstCommandId);
    if (!workspaces_ || command_id < kWorkspaceMoveToFirstCommandId ||
        item >= ids_.size()) {
      return;
    }
    std::vector<tabs::TabInterface*> tabs;
    for (const tabs::TabHandle& handle : tabs_) {
      if (tabs::TabInterface* const tab = handle.Get()) {
        tabs.push_back(tab);
      }
    }
    workspaces_->MoveTabsToWorkspace(tabs, ids_[item]);
  }

 private:
  base::WeakPtr<WorkspaceModel> workspaces_;
  // The workspace of each item, by its command id less
  // kWorkspaceMoveToFirstCommandId.
  std::vector<std::string> ids_;
  std::vector<tabs::TabHandle> tabs_;
};

WorkspaceModel* GetWorkspaces(TabStripModel& tab_strip,
                              const tabs::TabInterface* tab) {
  if (!tab || tab->IsPinned()) {
    return nullptr;
  }
  return WorkspaceModel::ForModel(&tab_strip);
}

}  // namespace

void AddWorkspacePinItems(ui::SimpleMenuModel& model,
                          TabStripModel& tab_strip,
                          tabs::TabHandle context_tab) {
  tabs::TabInterface* const tab = context_tab.Get();
  WorkspaceModel* const workspaces = GetWorkspaces(tab_strip, tab);
  if (!workspaces) {
    return;
  }
  const bool pinned = workspaces->IsPinned(tab);
  model.AddItemWithStringId(kWorkspacePinTabCommandId,
                            pinned ? IDS_TAB_CXMENU_UNPIN_TAB
                                   : IDS_TAB_CXMENU_PIN_TAB);
  if (pinned) {
    model.AddItemWithStringId(kWorkspaceResetPinnedTabCommandId,
                              IDS_ZELIUM_TAB_RESET_PINNED);
    model.AddItemWithStringId(kWorkspaceReplacePinnedUrlCommandId,
                              IDS_ZELIUM_TAB_REPLACE_PINNED_URL);
  }
}

void AddWorkspaceRenameItem(ui::SimpleMenuModel& model,
                            TabStripModel& tab_strip,
                            tabs::TabHandle context_tab) {
  if (GetWorkspaces(tab_strip, context_tab.Get())) {
    model.AddItemWithStringId(kWorkspaceRenameTabCommandId,
                              IDS_ZELIUM_TAB_RENAME);
  }
}

void AddMoveToWorkspaceItem(ui::SimpleMenuModel& model,
                            TabStripModel& tab_strip,
                            tabs::TabHandle context_tab,
                            std::unique_ptr<ui::SimpleMenuModel>& submenu) {
  tabs::TabInterface* const tab = context_tab.Get();
  WorkspaceModel* const workspaces = GetWorkspaces(tab_strip, tab);
  if (!workspaces || workspaces->workspaces().size() < 2) {
    return;
  }
  submenu = std::make_unique<MoveToWorkspaceMenu>(*workspaces, tab_strip, tab);
  model.AddSubMenuWithStringId(kWorkspaceMoveToCommandId,
                               IDS_ZELIUM_TAB_MOVE_TO_WORKSPACE, submenu.get());
}

std::optional<bool> IsWorkspaceTabCommandEnabled(
    int command_id,
    TabStripModel& tab_strip,
    tabs::TabInterface* context_tab) {
  switch (command_id) {
    case kWorkspacePinTabCommandId:
    case kWorkspaceRenameTabCommandId:
    case kWorkspaceMoveToCommandId:
      return GetWorkspaces(tab_strip, context_tab) != nullptr;
    case kWorkspaceResetPinnedTabCommandId:
    case kWorkspaceReplacePinnedUrlCommandId: {
      WorkspaceModel* const workspaces = GetWorkspaces(tab_strip, context_tab);
      return workspaces && workspaces->IsAwayFromHome(context_tab);
    }
    default:
      return std::nullopt;
  }
}

bool ExecuteWorkspaceTabCommand(int command_id,
                                TabStripModel& tab_strip,
                                tabs::TabInterface* context_tab) {
  WorkspaceModel* const workspaces = GetWorkspaces(tab_strip, context_tab);
  switch (command_id) {
    case kWorkspacePinTabCommandId:
      if (workspaces) {
        workspaces->SetPinned(context_tab, !workspaces->IsPinned(context_tab));
      }
      return true;
    case kWorkspaceRenameTabCommandId:
      if (workspaces) {
        workspaces->RequestRename(context_tab);
      }
      return true;
    case kWorkspaceResetPinnedTabCommandId:
      if (workspaces) {
        workspaces->ResetToHome(context_tab);
      }
      return true;
    case kWorkspaceReplacePinnedUrlCommandId:
      if (workspaces) {
        workspaces->ReplaceHomeWithCurrent(context_tab);
      }
      return true;
    case kWorkspaceMoveToCommandId:
      return true;
    default:
      return false;
  }
}

ui::ImageModel GetWorkspaceMenuIcon(const Workspace& workspace) {
  return workspace.icon.empty()
             ? views::GetMenuIcon(views::MenuIcon::kCircleSmall)
             : views::GetTextMenuIcon(base::UTF8ToUTF16(workspace.icon));
}

}  // namespace zelium
