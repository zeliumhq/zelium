// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_TABS_ZELIUM_TAB_ROW_PREFS_H_
#define CHROME_BROWSER_UI_TABS_ZELIUM_TAB_ROW_PREFS_H_

namespace zelium {

// How the rows of the vertical tab strip and the Essentials tiles measure.
// The values are those of the integer pref kTabRowStylePref. See
// docs/tab-rows.md.
enum class TabRowStyle {
  // Zen's measures: 36 DIP fills, 4 DIP apart, 13 DIP titles. The default.
  kComfortable = 0,
  // zelium's rows before they took Zen's measures: 29 DIP fills, 3 DIP
  // apart, Chromium's label font.
  kCompact = 1,
};

// An integer pref of the profile, a TabRowStyle. Any other value counts as
// kComfortable.
inline constexpr char kTabRowStylePref[] = "zelium.tab_row_style";

// A boolean pref of the profile, off by default: the depth effect of the
// rows and Essentials tiles, at either style. On, the active row is a card
// of the base colour with a highlight, a hairline and a shadow, and the tiles
// are Lumen's wells and plates. Off, every fill is flat, as Zen's.
inline constexpr char kTabDepthPref[] = "zelium.tab_depth";

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_TABS_ZELIUM_TAB_ROW_PREFS_H_
