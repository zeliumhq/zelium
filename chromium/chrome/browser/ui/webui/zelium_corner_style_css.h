// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_WEBUI_ZELIUM_CORNER_STYLE_CSS_H_
#define CHROME_BROWSER_UI_WEBUI_ZELIUM_CORNER_STYLE_CSS_H_

#include <string>

#include "chrome/browser/ui/tabs/zelium/corner_style_prefs.h"
#include "components/prefs/pref_service.h"

namespace zelium {

// zelium: what chrome://theme/colors.css adds for the corner style of
// `prefs`, the profile's (kCornerStylePref): the shape and the radius scale
// that zelium_tokens.css takes for every radius of 6 px or more: the
// superellipse closest to the continuous corner views::SquircleRect draws,
// iOS's, or Chromium's round corners. superellipse(1.68) with a radius 1.52
// times as large leaves the edges where the continuous corner does and stays
// within 1.5% of its radius of it. colors.css is the one sheet every WebUI page loads from the
// browser and fetches again when the window's colors change, which the
// corner style's watcher makes them do (WatchCornerStyle()), so an open page
// follows the setting at once. `html:not(#z)` outranks the tokens' `html`, as
// colors.css' colors do. See docs/squircles.md.
inline std::string GetCornerStyleCss(const PrefService& prefs) {
  const bool round =
      prefs.FindPreference(kCornerStylePref) &&
      prefs.GetInteger(kCornerStylePref) == static_cast<int>(CornerStyle::kRound);
  return round ? "\nhtml:not(#z) {\n  --zl-corner-shape: round;\n"
                 "  --zl-corner-scale: 1;\n}\n"
               : "\nhtml:not(#z) {\n  --zl-corner-shape: superellipse(1.68);\n"
                 "  --zl-corner-scale: 1.52;\n}\n";
}

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_WEBUI_ZELIUM_CORNER_STYLE_CSS_H_
