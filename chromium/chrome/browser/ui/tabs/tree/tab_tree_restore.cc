// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/tabs/tree/tab_tree_restore.h"

#include <algorithm>
#include <map>
#include <string>
#include <vector>

#include "base/auto_reset.h"
#include "base/containers/map_util.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/location.h"
#include "base/memory/weak_ptr.h"
#include "base/task/single_thread_task_runner.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/sessions/tab_restore_service_factory.h"
#include "chrome/browser/ui/browser_live_tab_context.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/tree/tab_tree_model.h"
#include "components/sessions/content/content_live_tab.h"
#include "components/sessions/core/live_tab_context.h"
#include "components/sessions/core/tab_restore_service.h"
#include "components/sessions/core/tab_restore_types.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"

namespace zelium {

namespace {

// Set while the rest of a tab tree branch comes back.
bool g_restoring_tab_tree_branch = false;

// Restores the history entries that follow `first` and closed with the same
// `branch`, then activates the branch's root.
void RestoreTabTreeBranch(SessionID context_id,
                          base::WeakPtr<content::WebContents> first,
                          int first_closed_index,
                          std::string branch,
                          base::ScopedClosureRunner resume_tree) {
  sessions::LiveTabContext* const context =
      BrowserLiveTabContext::FindContextWithID(context_id);
  if (!context || !first) {
    return;
  }
  sessions::TabRestoreService* const service =
      TabRestoreServiceFactory::GetForProfile(
          Profile::FromBrowserContext(first->GetBrowserContext()));
  if (!service || service->IsRestoring()) {
    return;
  }

  // The tabs go back where they were relative to the first one, which may
  // have moved since they closed with it.
  int shift = 0;
  const tabs::TabInterface* const first_tab =
      tabs::TabInterface::MaybeGetFromContents(first.get());
  if (const BrowserWindowInterface* const browser =
          first_tab ? first_tab->GetBrowserWindowInterface() : nullptr;
      browser && browser->GetSessionID() == context_id) {
    if (const int first_index =
            browser->GetTabStripModel()->GetIndexOfTab(first_tab);
        first_index != TabStripModel::kNoTab) {
      shift = first_index - first_closed_index;
    }
  }

  std::vector<base::WeakPtr<content::WebContents>> restored = {first};
  base::AutoReset<bool> restoring(&g_restoring_tab_tree_branch, true);
  while (!service->entries().empty()) {
    const sessions::tab_restore::Entry& entry = *service->entries().front();
    if (entry.type != sessions::tab_restore::Type::TAB) {
      break;
    }
    const auto& tab = static_cast<const sessions::tab_restore::Tab&>(entry);
    const std::string* const entry_branch =
        base::FindOrNull(tab.extra_data, kTabTreeClosedBranchKey);
    if (!entry_branch || *entry_branch != branch) {
      break;
    }
    const SessionID entry_id = entry.id;
    const int index =
        std::clamp(tab.tabstrip_index + shift, 0, context->GetTabCount());
    if (auto* const live_tab = static_cast<sessions::ContentLiveTab*>(
            context->AddRestoredTab(tab, index, /*select=*/false,
                                    /*is_restoring_group_or_window=*/false,
                                    sessions::tab_restore::Type::TAB))) {
      restored.push_back(live_tab->GetWebContents().GetWeakPtr());
    }
    service->RemoveEntryById(entry_id);
  }

  for (const base::WeakPtr<content::WebContents>& contents : restored) {
    if (!contents) {
      continue;
    }
    const std::map<std::string, std::string> data =
        TabTreeModel::GetSessionExtraData(contents.get());
    const std::string* const id = base::FindOrNull(data, kTabTreeIdKey);
    tabs::TabInterface* const tab =
        tabs::TabInterface::MaybeGetFromContents(contents.get());
    if (!id || *id != branch || !tab || !tab->GetBrowserWindowInterface()) {
      continue;
    }
    TabStripModel* const model =
        tab->GetBrowserWindowInterface()->GetTabStripModel();
    const int index = model->GetIndexOfTab(tab);
    if (index != TabStripModel::kNoTab && index != model->active_index()) {
      model->ActivateTabAt(index);
    }
    break;
  }
}

}  // namespace

void RestoreRestOfTabTreeBranch(SessionID context_id,
                                TabStripModel* model,
                                content::WebContents* contents,
                                const sessions::tab_restore::Tab& tab,
                                bool is_restoring_group_or_window) {
  const std::string* const branch =
      base::FindOrNull(tab.extra_data, kTabTreeClosedBranchKey);
  if (!branch || branch->empty() || is_restoring_group_or_window ||
      g_restoring_tab_tree_branch) {
    return;
  }
  // Until its parents are back, the tab sits at the top level. The tree waits
  // for them rather than rearranging the tabs around it.
  TabTreeModel* const tree = TabTreeModel::ForModel(model);
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(
          &RestoreTabTreeBranch, context_id, contents->GetWeakPtr(),
          tab.tabstrip_index, *branch,
          tree ? tree->SuspendNormalize() : base::ScopedClosureRunner()));
}

}  // namespace zelium
