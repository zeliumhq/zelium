// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_TABS_ZELIUM_UNLOADED_TABS_PREFS_H_
#define CHROME_BROWSER_UI_TABS_ZELIUM_UNLOADED_TABS_PREFS_H_

namespace zelium {

// Boolean prefs, on by default: the favicon of a tab that isn't loaded (it
// was discarded, or restored and not shown yet) is drawn faded and grey. One
// for the tabs and one for the Essentials, which fade less. Off: such a
// favicon is drawn like any other. See docs/essentials-behaviour.md.
inline constexpr char kDimUnloadedTabsPref[] = "zelium.dim_unloaded_tabs";
inline constexpr char kDimUnloadedEssentialsPref[] =
    "zelium.dim_unloaded_essentials";

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_TABS_ZELIUM_UNLOADED_TABS_PREFS_H_
