// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_EXTENSIONS_API_SETTINGS_PRIVATE_ZELIUM_PREFS_H_
#define CHROME_BROWSER_EXTENSIONS_API_SETTINGS_PRIVATE_ZELIUM_PREFS_H_

#include "chrome/browser/background/zelium/startup_boost_prefs.h"
#include "chrome/browser/extensions/api/settings_private/prefs_util.h"
#include "chrome/browser/ui/omnibox/zelium/powerbar_state.h"
#include "chrome/browser/ui/tabs/zelium/corner_style_prefs.h"
#include "chrome/browser/ui/tabs/zelium/glass_prefs.h"
#include "chrome/browser/ui/tabs/zelium/media_player_prefs.h"
#include "chrome/browser/ui/tabs/zelium/tab_row_prefs.h"
#include "chrome/browser/ui/tabs/zelium/tree_tabs_prefs.h"
#include "chrome/browser/ui/tabs/zelium/unloaded_tabs_prefs.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_hide.h"
#include "chrome/browser/ui/views/frame/zelium/toolbar_place.h"
#include "chrome/common/extensions/api/settings_private.h"
#include "chrome/common/pref_names.h"

namespace zelium {

// Adds the prefs of zelium that its settings pages read and write to
// `allowlist`, the prefs chrome.settingsPrivate gives a page. A pref a page
// is to set goes here, next to its registration in tab_strip_prefs.cc.
inline void AllowlistSettingsPrefs(
    extensions::PrefsUtil::TypedPrefMap& allowlist) {
  using extensions::api::settings_private::PrefType;
  allowlist[prefs::kZeliumWindowCornerRadius] = PrefType::kNumber;
  allowlist[kCornerStylePref] = PrefType::kNumber;
  allowlist[kGlassEnabledPref] = PrefType::kBoolean;
  allowlist[kGlassLowGpuPref] = PrefType::kBoolean;
  allowlist[kGlassWindowPref] = PrefType::kBoolean;
  allowlist[kGlassWindowBlurPref] = PrefType::kNumber;
  allowlist[kGlassWindowOpacityPref] = PrefType::kNumber;
  allowlist[kToolbarOnTopPref] = PrefType::kBoolean;
  allowlist[kCenteredAddressBarPref] = PrefType::kBoolean;
  allowlist[kSidebarHiddenPref] = PrefType::kBoolean;
  allowlist[kSidebarHidePref] = PrefType::kNumber;
  allowlist[kTopBarHidePref] = PrefType::kNumber;
  allowlist[kWindowControlsPref] = PrefType::kBoolean;
  allowlist[kPowerbarCompactPref] = PrefType::kBoolean;
  allowlist[kPowerbarClassicPref] = PrefType::kBoolean;
  allowlist[kDimUnloadedTabsPref] = PrefType::kBoolean;
  allowlist[kDimUnloadedEssentialsPref] = PrefType::kBoolean;
  allowlist[kMediaPlayerPref] = PrefType::kBoolean;
  allowlist[kTabRowStylePref] = PrefType::kNumber;
  allowlist[kTabDepthPref] = PrefType::kBoolean;
  allowlist[kTreeTabsPref] = PrefType::kBoolean;
  // Local State's, which chrome.settingsPrivate finds there.
  allowlist[startup_boost::kEnabledPref] = PrefType::kBoolean;
  allowlist[startup_boost::kLaunchAtLoginPref] = PrefType::kBoolean;
}

}  // namespace zelium

#endif  // CHROME_BROWSER_EXTENSIONS_API_SETTINGS_PRIVATE_ZELIUM_PREFS_H_
