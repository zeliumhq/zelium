// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_TABS_ZELIUM_TREE_TABS_PREFS_H_
#define CHROME_BROWSER_UI_TABS_ZELIUM_TREE_TABS_PREFS_H_

namespace zelium {

// A boolean pref of the profile, off by default: whether the vertical tab
// strip is a tree (docs/tree-tabs.md). Off, it is a flat list and the tree
// neither places tabs nor reads or writes its session data.
inline constexpr char kTreeTabsPref[] = "zelium.tree_tabs";

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_TABS_ZELIUM_TREE_TABS_PREFS_H_
