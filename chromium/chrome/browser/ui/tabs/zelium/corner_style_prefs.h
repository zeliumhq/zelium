// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_TABS_ZELIUM_CORNER_STYLE_PREFS_H_
#define CHROME_BROWSER_UI_TABS_ZELIUM_CORNER_STYLE_PREFS_H_

namespace zelium {

// The shape of the corners of what zelium paints, in the browser's chrome
// and in its WebUI pages. The values are those of the integer pref
// kCornerStylePref. See docs/squircles.md.
enum class CornerStyle {
  // Squircles: CSS's superellipse(1.45), as Zen's (views::SquircleRect). The
  // default.
  kSquircle = 0,
  // Chromium's circular corners.
  kRound = 1,
};

// An integer pref of the profile, a CornerStyle. Any other value counts as
// kSquircle. Settings > Appearance > Layout > Window > "Corner shape".
inline constexpr char kCornerStylePref[] = "zelium.corner_style";

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_TABS_ZELIUM_CORNER_STYLE_PREFS_H_
