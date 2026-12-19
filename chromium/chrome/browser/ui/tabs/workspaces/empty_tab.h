// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_TABS_WORKSPACES_EMPTY_TAB_H_
#define CHROME_BROWSER_UI_TABS_WORKSPACES_EMPTY_TAB_H_

#include <map>
#include <string>
#include <vector>

#include "components/sessions/core/session_id.h"
#include "components/tabs/public/tab_interface.h"

class Profile;
class TabStripModel;

namespace content {
class WebContents;
}  // namespace content

namespace zelium {

// Zen's empty tab, see docs/empty-tab.md. A window that has no loaded tab to
// show shows a blank page instead of opening a New Tab page: a tab that never
// navigates, which the strip doesn't show and the session doesn't keep. It
// closes as soon as another tab becomes active, and what would load in it
// opens in a new tab.

// Window extra data of the session: "1" while the window shows its empty tab.
inline constexpr char kEmptyTabWindowKey[] = "zelium.empty_tab";

// Whether the normal windows of `profile` show an empty tab. Off the record
// windows open a New Tab page as Chromium does.
bool UsesEmptyTab(const Profile* profile);
// Whether the window of `model` shows an empty tab: a normal window of a
// profile that uses it.
bool UsesEmptyTab(const TabStripModel& model);

bool IsEmptyTab(const content::WebContents* contents);
bool IsEmptyTab(const tabs::TabInterface* tab);

// Activates the empty tab of the window of `model`, adding one at the end of
// the strip if it has none. Returns false, and does nothing, when the window
// doesn't use an empty tab or is closing.
bool ShowEmptyTab(TabStripModel& model);

// Closes the empty tabs of `model` that aren't active. Posted by the window's
// workspaces once another tab takes the empty tab's place.
void CloseInactiveEmptyTabs(TabStripModel& model);

// Called with the tabs the user closes, after the other handlers took theirs
// out. When the active tab closes and no tab that stays could take its place
// in the workspace shown, the empty tab takes it, so the window stays open and
// no unloaded tab loads. Returns true when the user closes only the empty tab:
// the caller then closes the window instead, as Zen does.
bool PrepareUserClose(TabStripModel& model,
                      const std::vector<tabs::TabHandle>& tab_handles);

// Session restore. The window extra data of a restored window says whether it
// showed its empty tab, which TakeRestoredEmptyTab() then reports once.
void StashRestoredEmptyTab(SessionID window_id,
                           const std::map<std::string, std::string>& extra_data);
bool TakeRestoredEmptyTab(SessionID window_id);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_TABS_WORKSPACES_EMPTY_TAB_H_
