// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_TABS_ZELIUM_TAB_STRIP_PREFS_H_
#define CHROME_BROWSER_UI_TABS_ZELIUM_TAB_STRIP_PREFS_H_

#include <utility>

#include "base/values.h"
#include "chrome/browser/ui/helium/helium_layout_state_controller.h"
#include "chrome/browser/ui/omnibox/zelium/powerbar_state.h"
#include "chrome/browser/ui/tabs/zelium/corner_style_prefs.h"
#include "chrome/browser/ui/tabs/zelium/glass_prefs.h"
#include "chrome/browser/ui/tabs/zelium/media_player_prefs.h"
#include "chrome/browser/ui/tabs/zelium/tab_row_prefs.h"
#include "chrome/browser/ui/tabs/zelium/tree_tabs_prefs.h"
#include "chrome/browser/ui/tabs/zelium/unloaded_tabs_prefs.h"
#include "chrome/browser/ui/tabs/zelium/workspace_prefs.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_hide.h"
#include "chrome/browser/ui/views/frame/zelium/toolbar_place.h"
#include "chrome/common/pref_names.h"
#include "components/pref_registry/pref_registry_syncable.h"

namespace zelium {

// Registers zelium's profile prefs of the browser's UI, and gives two of
// Helium's the defaults zelium has. tabs::RegisterProfilePrefs() calls it
// after it registered its own, and is the only one to include this header. A
// new pref of zelium's is registered here.
inline void RegisterTabStripPrefs(user_prefs::PrefRegistrySyncable* registry) {
  // On by default, as zelium's user has it.
  registry->SetDefaultPrefValue(prefs::kVerticalTabsExpandOnHoverEnabled,
                                base::Value(true));
  // The vertical layout is the one zelium is built around.
  registry->SetDefaultPrefValue(
      prefs::kHeliumLayout,
      base::Value(
          static_cast<int>(std::to_underlying(HeliumLayoutType::kVertical))));

  // zelium::kDefaultWindowCornerRadius. Of this desktop, so not synced.
  registry->RegisterIntegerPref(prefs::kZeliumWindowCornerRadius, 20);
  // See docs/squircles.md.
  registry->RegisterIntegerPref(kCornerStylePref,
                                static_cast<int>(CornerStyle::kSquircle));
  // Glass by default. See docs/glass.md.
  registry->RegisterBooleanPref(kGlassEnabledPref, true);
  registry->RegisterBooleanPref(kGlassLowGpuPref, false);
  registry->RegisterBooleanPref(kGlassWindowPref, true);
  registry->RegisterIntegerPref(kGlassWindowBlurPref,
                                static_cast<int>(WindowBlur::kStandard));
  registry->RegisterIntegerPref(kGlassWindowOpacityPref,
                                kDefaultGlassWindowOpacity);
  // See docs/top-bar.md.
  registry->RegisterBooleanPref(kToolbarOnTopPref, false);
  // See docs/sidebar-hide.md.
  registry->RegisterBooleanPref(kSidebarHiddenPref, false);
  // See docs/frameless.md.
  registry->RegisterIntegerPref(kSidebarHidePref,
                                static_cast<int>(HideMode::kInCompactMode));
  registry->RegisterIntegerPref(kTopBarHidePref,
                                static_cast<int>(HideMode::kNever));
  // Read once into kTopBarHidePref, see sidebar_hide.h.
  registry->RegisterBooleanPref(kHideTopBarPref, false);
  // See docs/compact-layout.md.
  registry->RegisterBooleanPref(kWindowControlsPref, true);
  // See docs/toolbar-zones.md.
  registry->RegisterDictionaryPref(kToolbarZonesPref);
  // See docs/top-bar.md.
  registry->RegisterBooleanPref(kCenteredAddressBarPref, true);
  // See docs/powerbar.md.
  registry->RegisterBooleanPref(kPowerbarCompactPref, false);
  registry->RegisterBooleanPref(kPowerbarClassicPref, false);
  // See unloaded_tabs_prefs.h.
  registry->RegisterBooleanPref(kDimUnloadedTabsPref, true);
  registry->RegisterBooleanPref(kDimUnloadedEssentialsPref, true);
  // See docs/media-player.md.
  registry->RegisterBooleanPref(kMediaPlayerPref, true);
  // See docs/tab-rows.md.
  registry->RegisterIntegerPref(kTabRowStylePref,
                                static_cast<int>(TabRowStyle::kComfortable));
  // On by default since 2026-12-12, see docs/defaults.md.
  registry->RegisterBooleanPref(kTabDepthPref, true);
  // See docs/tree-tabs.md.
  registry->RegisterBooleanPref(kTreeTabsPref, false);
  // See docs/workspaces.md.
  registry->RegisterListPref(kWorkspacesPref);
  registry->RegisterBooleanPref(kShowWorkspaceCreatePref, true);
  registry->RegisterBooleanPref(kNewTabAtBottomPref, false);
}

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_TABS_ZELIUM_TAB_STRIP_PREFS_H_
