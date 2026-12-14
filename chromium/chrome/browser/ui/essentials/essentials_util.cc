// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/essentials/essentials_util.h"

#include <algorithm>
#include <optional>
#include <set>
#include <string>
#include <utility>

#include "base/functional/bind.h"
#include "base/location.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/essentials/essentials_constants.h"
#include "chrome/browser/ui/tabs/helium_pins_list.h"
#include "chrome/browser/ui/tabs/helium_pins_service.h"
#include "chrome/browser/ui/tabs/helium_pins_tab_controller.h"
#include "chrome/browser/ui/tabs/helium_pins_util.h"
#include "chrome/browser/ui/tabs/pinned_tab_service_factory.h"
#include "chrome/browser/ui/tabs/split_tab_metrics.h"
#include "chrome/browser/ui/tabs/split_tab_util.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model_delegate.h"
#include "components/split_tabs/split_tab_id.h"
#include "components/split_tabs/split_tab_visual_data.h"
#include "components/tabs/public/split_tab_data.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/invalidate_type.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/web_contents.h"
#include "url/gurl.h"
#include "url/url_constants.h"

namespace zelium {

namespace {

// Returns whether tab is linked to a pin of pins.
bool IsPinOf(const helium_pins::PinList& pins, tabs::TabInterface* tab) {
  const helium_pins::HeliumPinsTabController* const controller =
      helium_pins::HeliumPinsTabController::From(tab);
  if (!controller || controller->pin_id().empty()) {
    return false;
  }

  return std::ranges::any_of(pins, [controller](const helium_pins::Pin& pin) {
    return pin.id == controller->pin_id();
  });
}

void UpdateHomeState(tabs::TabHandle handle) {
  tabs::TabInterface* const tab = handle.Get();
  if (tab && tab->IsActivated() && tab->GetContents()) {
    // The location bar reads the home state when the active tab's URL state
    // changes.
    tab->GetContents()->NotifyNavigationStateChanged(
        content::INVALIDATE_TYPE_URL);
  }
}

}  // namespace

bool IsEssential(tabs::TabInterface* tab) {
  return tab && helium_pins::IsPersistentPin(tab);
}

const helium_pins::PinList* GetEssentials(Profile* profile) {
  helium_pins::HeliumPinsService* const service =
      profile ? PinnedTabServiceFactory::GetForProfile(profile) : nullptr;
  return service ? &service->pins() : nullptr;
}

size_t CountEssentialTiles(const helium_pins::PinList& pins) {
  // The first pin of a split stands for the whole split.
  return static_cast<size_t>(
      std::ranges::count_if(pins, [](const helium_pins::Pin& pin) {
        return pin.split.empty() || pin.split == pin.id;
      }));
}

size_t CountNewEssentialTiles(const helium_pins::PinList& pins,
                              const TabStripModel& model,
                              const std::vector<tabs::TabInterface*>& tabs) {
  std::set<split_tabs::SplitTabId> counted_splits;
  size_t count = 0;
  for (tabs::TabInterface* tab : tabs) {
    if (!tab || IsPinOf(pins, tab)) {
      continue;
    }

    if (const std::optional<split_tabs::SplitTabId> split = tab->GetSplit()) {
      if (!counted_splits.insert(*split).second) {
        continue;
      }

      // A split whose other tab already is a pin keeps its tile.
      const std::vector<tabs::TabInterface*> members =
          model.GetSplitData(*split)->ListTabs();
      if (std::ranges::any_of(members, [&pins](tabs::TabInterface* member) {
            return IsPinOf(pins, member);
          })) {
        continue;
      }
    }

    ++count;
  }

  return count;
}

bool CanAddEssentialTiles(size_t tiles, size_t new_tiles) {
  return new_tiles == 0 || tiles + new_tiles <= kMaxEssentials;
}

bool CanAddEssential(const helium_pins::PinList& pins,
                     const TabStripModel& model,
                     tabs::TabInterface& tab) {
  return CanAddEssentialTiles(CountEssentialTiles(pins),
                              CountNewEssentialTiles(pins, model, {&tab}));
}

bool WouldExceedEssentialsLimit(const TabStripModel& model,
                                const std::vector<tabs::TabInterface*>& tabs) {
  if (!helium_pins::HasPersistentPins(
          model.delegate()->GetBrowserWindowInterface())) {
    return false;
  }

  const helium_pins::PinList* const pins = GetEssentials(model.profile());
  return pins &&
         !CanAddEssentialTiles(CountEssentialTiles(*pins),
                               CountNewEssentialTiles(*pins, model, tabs));
}

bool WouldPinExceedEssentialsLimit(const TabStripModel& model,
                                   tabs::TabHandle context_tab) {
  // The command pins the tabs that aren't pinned yet, if there are any, and
  // unpins all of them otherwise.
  std::vector<tabs::TabInterface*> to_pin;
  for (tabs::TabHandle handle : model.GetTabsForCommand(context_tab)) {
    tabs::TabInterface* const tab = handle.Get();
    if (tab && !tab->IsPinned()) {
      to_pin.push_back(tab);
    }
  }

  return !to_pin.empty() && WouldExceedEssentialsLimit(model, to_pin);
}

bool SkipsInTabCycle(const TabStripModel& model, int index) {
  return helium_pins::WouldShowHibernatedPin(model, index);
}

void EraseSkippedTabs(const TabStripModel& model, std::vector<int>& indices) {
  const int active_index = model.active_index();
  std::erase_if(indices, [&model, active_index](int index) {
    return index != active_index && SkipsInTabCycle(model, index);
  });
}

bool ShouldDuplicateAsPinned(const TabStripModel& model, int index) {
  return model.IsTabPinned(index) && !IsEssential(model.GetTabAtIndex(index));
}

bool DuplicateEssentialSplit(
    TabStripModel& model,
    const split_tabs::SplitTabId& split,
    base::FunctionRef<content::WebContents*(int)> duplicate_tab) {
  const split_tabs::SplitTabData* const data = model.GetSplitData(split);
  const std::vector<tabs::TabInterface*> members = data->ListTabs();
  if (std::ranges::none_of(members, &IsEssential)) {
    return false;
  }

  const tabs::TabInterface* const last_active = model.GetTabAtIndex(
      split_tabs::GetIndexOfLastActiveTab(&model, split));
  const split_tabs::SplitTabVisualData visual_data = *data->visual_data();

  // The duplicates are normal tabs, which go to the top of the unpinned tabs.
  // Duplicating the last tab first keeps their order.
  std::vector<content::WebContents*> duplicates(members.size(), nullptr);
  content::WebContents* active_duplicate = nullptr;
  for (size_t i = members.size(); i > 0; --i) {
    tabs::TabInterface* const member = members[i - 1];
    content::WebContents* const duplicate =
        duplicate_tab(model.GetIndexOfTab(member));
    if (!duplicate) {
      return true;
    }

    duplicates[i - 1] = duplicate;
    if (member == last_active) {
      active_duplicate = duplicate;
    }
  }

  if (!active_duplicate) {
    active_duplicate = duplicates.front();
  }

  // As for other splits, the new split shows the tab that was last active in
  // the old one, which AddToNewSplit() takes as its first tab.
  model.ActivateTabAt(model.GetIndexOfWebContents(active_duplicate));
  std::vector<int> indices;
  for (content::WebContents* duplicate : duplicates) {
    if (duplicate != active_duplicate) {
      indices.push_back(model.GetIndexOfWebContents(duplicate));
    }
  }

  model.AddToNewSplit(std::move(indices), visual_data,
                      split_tabs::SplitTabCreatedSource::kDuplicateSplit);
  return true;
}

bool IsHomeUrl(const GURL& url, const GURL& home) {
  if (url == home) {
    return true;
  }

  return home.is_valid() && !home.has_ref() && url.has_ref() &&
         url.GetWithoutRef() == home;
}

bool IsValidHomeUrl(const GURL& url) {
  return url.is_valid() && !url.SchemeIs(url::kJavaScriptScheme);
}

void ScheduleHomeStateUpdate(tabs::TabInterface& tab) {
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&UpdateHomeState, tab.GetHandle()));
}

void OpenEssentialsInNewTabs(TabStripModel& model,
                             const std::vector<tabs::TabInterface*>& tabs) {
  std::vector<GURL> urls;
  for (tabs::TabInterface* tab : tabs) {
    helium_pins::HeliumPinsTabController* const controller =
        helium_pins::GetPersistentPinController(tab);
    if (!controller) {
      continue;
    }

    content::WebContents* const contents = tab->GetContents();
    GURL url = helium_pins::GetPinnableUrl(contents);
    if (!url.is_valid() || (controller->return_on_activation() &&
                            helium_pins::IsHibernated(contents))) {
      url = controller->pinned_url();
    }

    if (url.is_valid()) {
      urls.push_back(std::move(url));
    }
  }

  // Added last to first at the same index, so that they keep their order.
  const int index = model.IndexOfFirstNonPinnedTab();
  for (size_t i = urls.size(); i > 0; --i) {
    model.delegate()->AddTabAt(urls[i - 1], index, /*foreground=*/i == 1);
  }
}

void LoadEssentialInBackground(tabs::TabInterface& tab) {
  helium_pins::HeliumPinsTabController* const controller =
      helium_pins::GetPersistentPinController(&tab);
  content::WebContents* const contents = tab.GetContents();
  if (!controller || !contents || !helium_pins::IsHibernated(contents)) {
    return;
  }

  // As when it's activated, a pin that returns on activation loads its pinned
  // URL, unless it already is there.
  const GURL& home = controller->pinned_url();
  if (controller->return_on_activation() && home.is_valid() &&
      helium_pins::GetPinnableUrl(contents) != home) {
    controller->ReturnToPinnedUrl();
    return;
  }

  // Otherwise it reloads its page, as TabLifecycleUnit::Load() does for
  // discarded tabs.
  controller->SetReturnOnActivation(false);
  content::NavigationController& navigation = contents->GetController();
  navigation.SetNeedsReload();
  navigation.LoadIfNecessary();
}

bool SetEssentialHomeUrl(tabs::TabInterface& tab, const GURL& url) {
  helium_pins::HeliumPinsTabController* const controller =
      helium_pins::GetPersistentPinController(&tab);
  if (!controller || !IsValidHomeUrl(url)) {
    return false;
  }

  helium_pins::HeliumPinsService* const service =
      PinnedTabServiceFactory::GetForProfile(
          tab.GetBrowserWindowInterface()->GetProfile());
  if (!service) {
    return false;
  }

  // Copies at the old home URL take the new one when they're activated next,
  // and loaded ones stay on their page, so nothing navigates while the user
  // edits.
  const std::string pin_id = controller->pin_id();
  service->SetPinnedUrl(pin_id, url);
  return true;
}

}  // namespace zelium
