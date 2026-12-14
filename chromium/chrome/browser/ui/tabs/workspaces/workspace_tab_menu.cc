// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/tabs/workspaces/workspace_tab_menu.h"

#include <string>
#include <utility>

#include "base/memory/weak_ptr.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/workspaces/workspace_model.h"
#include "chrome/grit/generated_resources.h"
#include "chrome/grit/zelium_strings.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/menus/simple_menu_model.h"

namespace zelium {

namespace {

// The submenu of "Move to Space": the workspaces but the tab's own.
class MoveToWorkspaceMenu : public ui::SimpleMenuModel,
                            public ui::SimpleMenuModel::Delegate {
 public:
  MoveToWorkspaceMenu(WorkspaceModel& workspaces, tabs::TabInterface* tab)
      : ui::SimpleMenuModel(this),
        workspaces_(workspaces.GetWeakPtr()),
        tab_(tab->GetHandle()) {
    const std::string own = workspaces.GetWorkspaceOf(tab);
    for (size_t i = 0; i < workspaces.workspaces().size(); ++i) {
      const Workspace& workspace = workspaces.workspaces()[i];
      if (workspace.id == own) {
        continue;
      }
      std::u16string label = base::UTF8ToUTF16(workspace.name);
      if (!workspace.icon.empty()) {
        label = base::UTF8ToUTF16(workspace.icon) + u"  " + label;
      }
      AddItem(static_cast<int>(i), label);
    }
  }

  // ui::SimpleMenuModel::Delegate:
  void ExecuteCommand(int command_id, int event_flags) override {
    tabs::TabInterface* const tab = tab_.Get();
    if (!workspaces_ || !tab ||
        command_id >= static_cast<int>(workspaces_->workspaces().size())) {
      return;
    }
    workspaces_->MoveTabToWorkspace(tab,
                                    workspaces_->workspaces()[command_id].id);
  }

 private:
  base::WeakPtr<WorkspaceModel> workspaces_;
  const tabs::TabHandle tab_;
};

WorkspaceModel* GetWorkspaces(TabStripModel& tab_strip,
                              const tabs::TabInterface* tab) {
  if (!tab || tab->IsPinned()) {
    return nullptr;
  }
  return WorkspaceModel::ForModel(&tab_strip);
}

}  // namespace

void AddWorkspaceTabItems(ui::SimpleMenuModel& model,
                          TabStripModel& tab_strip,
                          tabs::TabHandle context_tab,
                          std::unique_ptr<ui::SimpleMenuModel>& move_submenu) {
  tabs::TabInterface* const tab = context_tab.Get();
  WorkspaceModel* const workspaces = GetWorkspaces(tab_strip, tab);
  if (!workspaces) {
    return;
  }
  const bool pinned = workspaces->IsPinned(tab);
  model.AddItemWithStringId(kWorkspacePinTabCommandId,
                            pinned ? IDS_TAB_CXMENU_UNPIN_TAB
                                   : IDS_TAB_CXMENU_PIN_TAB);
  if (workspaces->workspaces().size() > 1) {
    move_submenu = std::make_unique<MoveToWorkspaceMenu>(*workspaces, tab);
    model.AddSubMenuWithStringId(kWorkspaceMoveToCommandId,
                                 IDS_ZELIUM_TAB_MOVE_TO_WORKSPACE,
                                 move_submenu.get());
  }
  model.AddItemWithStringId(kWorkspaceRenameTabCommandId,
                            IDS_ZELIUM_TAB_RENAME);
  if (pinned) {
    model.AddItemWithStringId(kWorkspaceResetPinnedTabCommandId,
                              IDS_ZELIUM_TAB_RESET_PINNED);
    model.AddItemWithStringId(kWorkspaceReplacePinnedUrlCommandId,
                              IDS_ZELIUM_TAB_REPLACE_PINNED_URL);
  }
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

}  // namespace zelium
