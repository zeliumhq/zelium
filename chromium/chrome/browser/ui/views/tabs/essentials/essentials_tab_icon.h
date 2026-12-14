// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_TABS_ESSENTIALS_ESSENTIALS_TAB_ICON_H_
#define CHROME_BROWSER_UI_VIEWS_TABS_ESSENTIALS_ESSENTIALS_TAB_ICON_H_

#include <optional>

namespace cc {
class PaintFlags;
}  // namespace cc

namespace views {
class View;
}  // namespace views

// How the favicon (TabIcon) of an Essentials tile is painted. The tile sets
// it, TabIcon reads it; TabIcon can't see the tile's code.
namespace zelium {

struct EssentialIconTreatment {
  // Applied to the favicon instead of Chromium's discarded dimming.
  float opacity = 1.0f;
  float saturation = 1.0f;
  // Whether the tile shows attention in its own corner instead.
  bool hide_attention_indicator = false;

  friend bool operator==(const EssentialIconTreatment&,
                         const EssentialIconTreatment&) = default;
};

// Sets the treatment of the tab icon `icon`, or clears it with nullopt for an
// ordinary tab. Repaints the icon if it changes.
void SetEssentialIconTreatment(
    views::View& icon,
    const std::optional<EssentialIconTreatment>& treatment);

// Whether `icon` leaves out its attention indicator.
bool HidesIconAttention(const views::View& icon);

// Returns the paint flags for the favicon of `icon`: from its treatment if it
// has one, else `default_flags`, which fade the favicon of a tab that isn't
// loaded. Plain ones where the user asked for no fading, see below.
cc::PaintFlags GetEssentialIconFlags(const views::View& icon,
                                     const cc::PaintFlags& default_flags);

// Whether the favicons of tabs, and of Essentials, that aren't loaded are
// drawn faded and grey in the window of `browser_view`: the user's settings
// (chrome/browser/ui/tabs/zelium/unloaded_tabs_prefs.h). Kept on the browser
// view, where the icons below it find it when they paint; they can't see the
// profile. Repaints the window when it changes.
void SetUnloadedIconDimming(views::View& browser_view,
                            bool tabs,
                            bool essentials);

// Whether a view under a browser view fades the favicon of an Essential that
// isn't loaded. True where nothing was set.
bool DimsUnloadedEssentials(const views::View& view);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_TABS_ESSENTIALS_ESSENTIALS_TAB_ICON_H_
