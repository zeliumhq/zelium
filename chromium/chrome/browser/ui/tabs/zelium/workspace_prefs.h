// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_TABS_ZELIUM_WORKSPACE_PREFS_H_
#define CHROME_BROWSER_UI_TABS_ZELIUM_WORKSPACE_PREFS_H_

namespace zelium {

// A list pref of the profile, not synced: the workspaces every window of the
// profile shows, in the order of the switcher's dots. Each entry is a
// dictionary with "id" (a random token), "name" and "icon" (an emoji, or empty
// for a dot). An empty list stands for one workspace with the default name,
// see docs/workspaces.md.
inline constexpr char kWorkspacesPref[] = "zelium.workspaces";

// Boolean pref of the profile, on by default: whether the sidebar shows the
// workspaces' plus. The Create Space switch of the side panel's toolbar list
// sets it, and its reset clears it, as it does Helium's buttons' prefs.
inline constexpr char kShowWorkspaceCreatePref[] =
    "zelium.show_workspace_create";

// Boolean pref of the profile, off by default: whether a workspace's "New
// Tab" row is under its tabs rather than over them. The row's menu sets it.
inline constexpr char kNewTabAtBottomPref[] = "zelium.new_tab_at_bottom";

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_TABS_ZELIUM_WORKSPACE_PREFS_H_
