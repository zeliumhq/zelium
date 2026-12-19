// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_ESSENTIALS_ESSENTIALS_UTIL_H_
#define CHROME_BROWSER_UI_ESSENTIALS_ESSENTIALS_UTIL_H_

#include <stddef.h>

#include <vector>

#include "base/functional/function_ref.h"
#include "components/tabs/public/tab_interface.h"

class GURL;
class Profile;
class TabStripModel;

namespace content {
class WebContents;
}  // namespace content

namespace helium_pins {
class PinList;
}  // namespace helium_pins

namespace split_tabs {
class SplitTabId;
}  // namespace split_tabs

// Essentials are Helium's persistent pins, shown as a grid of tiles at the top
// of the sidebar. These helpers add zelium's rules on top of Helium's: the
// limit, Ctrl+Tab, duplicates and the home URL. See
// docs/essentials-behaviour.md.
namespace zelium {

// Returns whether tab is an Essential: a persistent pin in a window that keeps
// them.
bool IsEssential(tabs::TabInterface* tab);

// Returns the Essentials of profile, or null if it has none, e.g. in tests.
const helium_pins::PinList* GetEssentials(Profile* profile);

// Returns how many grid tiles pins take: a split takes one.
size_t CountEssentialTiles(const helium_pins::PinList& pins);

// Returns how many tiles making tabs of model Essentials would add to pins.
// Tabs that already are pins of pins add none, and neither do tabs whose split
// already has a pin. A split adds one tile, however many of its tabs are given.
size_t CountNewEssentialTiles(const helium_pins::PinList& pins,
                              const TabStripModel& model,
                              const std::vector<tabs::TabInterface*>& tabs);

// Returns whether new_tiles more tiles fit into a grid of tiles. Adding none
// always fits, so a grid that is over the limit, e.g. after session restore,
// keeps all of its Essentials and can still be reordered.
bool CanAddEssentialTiles(size_t tiles, size_t new_tiles);

// Returns whether tab of model can become a new pin of pins without exceeding
// the limit. HeliumPinsService refuses pins that can't.
bool CanAddEssential(const helium_pins::PinList& pins,
                     const TabStripModel& model,
                     tabs::TabInterface& tab);

// Returns whether making tabs of model Essentials would exceed the limit. Only
// windows that keep Essentials have one.
bool WouldExceedEssentialsLimit(const TabStripModel& model,
                                const std::vector<tabs::TabInterface*>& tabs);

// Returns whether the context menu's pin command for context_tab of model,
// which the pin shortcut runs too, would add Essentials beyond the limit.
bool WouldPinExceedEssentialsLimit(const TabStripModel& model,
                                   tabs::TabHandle context_tab);

// Returns whether Ctrl+Tab and Ctrl+PgDn/PgUp skip the tab at index of model:
// showing it would wake a hibernated Essential.
bool SkipsInTabCycle(const TabStripModel& model, int index);

// Removes the indices of model that SkipsInTabCycle() from indices, except the
// active one, which cycling starts from.
void EraseSkippedTabs(const TabStripModel& model, std::vector<int>& indices);

// Returns whether duplicating the tab at index of model makes a pinned tab.
// Pinned tabs are duplicated pinned, but duplicating an Essential opens a
// normal tab instead of a second Essential.
bool ShouldDuplicateAsPinned(const TabStripModel& model, int index);

// Duplicates split of model as a normal split if it holds an Essential, with
// duplicate_tab, which duplicates the tab at an index as a normal tab and
// returns its contents. Returns false, without doing anything, for other
// splits.
bool DuplicateEssentialSplit(
    TabStripModel& model,
    const split_tabs::SplitTabId& split,
    base::FunctionRef<content::WebContents*(int)> duplicate_tab);

// Returns whether url shows the home URL home of an Essential. Changes to the
// fragment alone stay at home, unless home has a fragment itself, as in apps
// that route by fragment.
bool IsHomeUrl(const GURL& url, const GURL& home);

// Returns whether url can be the home URL of an Essential.
bool IsValidHomeUrl(const GURL& url);

// Updates the home button of the location bar once tab, if it's active, may
// have come home or left it without navigating, e.g. because its home URL
// changed. Runs after the caller is done.
void ScheduleHomeStateUpdate(tabs::TabInterface& tab);

// Opens the current pages of tabs, which are Essentials of model, as normal
// tabs at the top of its unpinned tabs, and activates the first. A hibernated
// Essential that would load its home URL opens that.
void OpenEssentialsInNewTabs(TabStripModel& model,
                             const std::vector<tabs::TabInterface*>& tabs);

// Loads the hibernated Essential tab without activating it, as activating it
// would: at its home URL, unless it was hibernated without going home.
void LoadEssentialInBackground(tabs::TabInterface& tab);

// Makes url the home URL of the Essential tab in all windows, like
// "Use current page as home". The tab stays on its page. Returns false if tab
// isn't an Essential or url isn't a valid home URL.
bool SetEssentialHomeUrl(tabs::TabInterface& tab, const GURL& url);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_ESSENTIALS_ESSENTIALS_UTIL_H_
