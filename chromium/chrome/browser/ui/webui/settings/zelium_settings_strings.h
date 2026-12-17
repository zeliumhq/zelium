// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_WEBUI_SETTINGS_ZELIUM_SETTINGS_STRINGS_H_
#define CHROME_BROWSER_UI_WEBUI_SETTINGS_ZELIUM_SETTINGS_STRINGS_H_

#include "chrome/grit/zelium_strings.h"
#include "content/public/browser/web_ui_data_source.h"
#include "ui/base/webui/web_ui_util.h"

namespace settings {

// Adds the strings of zelium's own settings to chrome://settings: the
// Appearance page's groups, cards and rows, and the areas and short item
// names of the sidebar.
inline void AddZeliumStrings(content::WebUIDataSource* html_source) {
  static constexpr webui::LocalizedString kLocalizedStrings[] = {
      {"zeliumLayoutOnlySidebar", IDS_SETTINGS_ZELIUM_LAYOUT_ONLY_SIDEBAR},
      {"zeliumLayoutOnlySidebarDescription",
       IDS_SETTINGS_ZELIUM_LAYOUT_ONLY_SIDEBAR_DESCRIPTION},
      {"zeliumLayoutTopToolbar", IDS_SETTINGS_ZELIUM_LAYOUT_TOP_TOOLBAR},
      {"zeliumCompactModeDescription",
       IDS_SETTINGS_ZELIUM_COMPACT_MODE_DESCRIPTION},
      {"zeliumHideSidebar", IDS_SETTINGS_ZELIUM_HIDE_SIDEBAR},
      {"zeliumHideSidebarDescription",
       IDS_SETTINGS_ZELIUM_HIDE_SIDEBAR_DESCRIPTION},
      {"zeliumHideTopBar", IDS_SETTINGS_ZELIUM_HIDE_TOP_BAR},
      {"zeliumHideTopBarDescription", IDS_SETTINGS_ZELIUM_HIDE_TOP_BAR_DESCRIPTION},
      {"zeliumHideNever", IDS_SETTINGS_ZELIUM_HIDE_NEVER},
      {"zeliumHideInCompactMode", IDS_SETTINGS_ZELIUM_HIDE_IN_COMPACT_MODE},
      {"zeliumHideAlways", IDS_SETTINGS_ZELIUM_HIDE_ALWAYS},
      {"zeliumSystemTitleBar", IDS_SETTINGS_ZELIUM_SYSTEM_TITLE_BAR},
      {"zeliumSystemTitleBarDescription",
       IDS_SETTINGS_ZELIUM_SYSTEM_TITLE_BAR_DESCRIPTION},
      {"zeliumWindowControls", IDS_SETTINGS_ZELIUM_WINDOW_CONTROLS},
      {"zeliumWindowControlsDescription",
       IDS_SETTINGS_ZELIUM_WINDOW_CONTROLS_DESCRIPTION},
      {"zeliumSidebarOnRight", IDS_SETTINGS_ZELIUM_SIDEBAR_ON_RIGHT},
      {"zeliumRoundedFrame", IDS_SETTINGS_ZELIUM_ROUNDED_FRAME},
      {"zeliumSidebarAtEdge", IDS_SETTINGS_ZELIUM_SIDEBAR_AT_EDGE},
      {"zeliumSidebarAtEdgeDescription",
       IDS_SETTINGS_ZELIUM_SIDEBAR_AT_EDGE_DESCRIPTION},
      {"zeliumSidebarShortcut", IDS_SETTINGS_ZELIUM_SIDEBAR_SHORTCUT},
      {"zeliumGroupSidebar", IDS_SETTINGS_ZELIUM_GROUP_SIDEBAR},
      {"zeliumGroupTabs", IDS_SETTINGS_ZELIUM_GROUP_TABS},
      {"zeliumGroupAddressBar", IDS_SETTINGS_ZELIUM_GROUP_ADDRESS_BAR},
      {"zeliumGroupWindow", IDS_SETTINGS_ZELIUM_GROUP_WINDOW},
      {"zeliumGroupToolbar", IDS_SETTINGS_ZELIUM_GROUP_TOOLBAR},
      {"zeliumGroupFonts", IDS_SETTINGS_ZELIUM_GROUP_FONTS},
      {"zeliumAddressCenteredBar", IDS_SETTINGS_ZELIUM_ADDRESS_CENTERED_BAR},
      {"zeliumAddressCenteredBarName",
       IDS_SETTINGS_ZELIUM_ADDRESS_CENTERED_BAR_NAME},
      {"zeliumAddressCenteredBarDescription",
       IDS_SETTINGS_ZELIUM_ADDRESS_CENTERED_BAR_DESCRIPTION},
      {"zeliumAddressCentered", IDS_SETTINGS_ZELIUM_ADDRESS_CENTERED},
      {"zeliumAddressCenteredName", IDS_SETTINGS_ZELIUM_ADDRESS_CENTERED_NAME},
      {"zeliumAddressMinimalUrl", IDS_SETTINGS_ZELIUM_ADDRESS_MINIMAL_URL},
      {"zeliumAddressLoadingProgress",
       IDS_SETTINGS_ZELIUM_ADDRESS_LOADING_PROGRESS},
      {"zeliumAddressZoomIndicator",
       IDS_SETTINGS_ZELIUM_ADDRESS_ZOOM_INDICATOR},
      {"zeliumWindowCornerRadius", IDS_SETTINGS_ZELIUM_WINDOW_CORNER_RADIUS},
      {"zeliumWindowCornerRadiusDescription",
       IDS_SETTINGS_ZELIUM_WINDOW_CORNER_RADIUS_DESCRIPTION},
      {"zeliumCornerStyle", IDS_SETTINGS_ZELIUM_CORNER_STYLE},
      {"zeliumCornerStyleDescription",
       IDS_SETTINGS_ZELIUM_CORNER_STYLE_DESCRIPTION},
      {"zeliumCornerStyleSquircle", IDS_SETTINGS_ZELIUM_CORNER_STYLE_SQUIRCLE},
      {"zeliumCornerStyleRound", IDS_SETTINGS_ZELIUM_CORNER_STYLE_ROUND},
      {"zeliumToolbarOnTopDescription",
       IDS_SETTINGS_ZELIUM_TOOLBAR_ON_TOP_DESCRIPTION},
      {"zeliumPowerbarCompact", IDS_SETTINGS_ZELIUM_POWERBAR_COMPACT},
      {"zeliumPowerbarCompactDescription",
       IDS_SETTINGS_ZELIUM_POWERBAR_COMPACT_DESCRIPTION},
      {"zeliumPowerbarClassic", IDS_SETTINGS_ZELIUM_POWERBAR_CLASSIC},
      {"zeliumPowerbarClassicDescription",
       IDS_SETTINGS_ZELIUM_POWERBAR_CLASSIC_DESCRIPTION},
      {"zeliumDimUnloadedTabs", IDS_SETTINGS_ZELIUM_DIM_UNLOADED_TABS},
      {"zeliumDimUnloadedTabsDescription",
       IDS_SETTINGS_ZELIUM_DIM_UNLOADED_TABS_DESCRIPTION},
      {"zeliumTabHeight", IDS_SETTINGS_ZELIUM_TAB_HEIGHT},
      {"zeliumTabHeightDescription",
       IDS_SETTINGS_ZELIUM_TAB_HEIGHT_DESCRIPTION},
      {"zeliumTabHeightComfortable",
       IDS_SETTINGS_ZELIUM_TAB_HEIGHT_COMFORTABLE},
      {"zeliumTabHeightCompact", IDS_SETTINGS_ZELIUM_TAB_HEIGHT_COMPACT},
      {"zeliumTreeTabs", IDS_SETTINGS_ZELIUM_TREE_TABS},
      {"zeliumTreeTabsDescription", IDS_SETTINGS_ZELIUM_TREE_TABS_DESCRIPTION},
      {"zeliumTabDepth", IDS_SETTINGS_ZELIUM_TAB_DEPTH},
      {"zeliumTabDepthDescription", IDS_SETTINGS_ZELIUM_TAB_DEPTH_DESCRIPTION},
      {"zeliumDimUnloadedEssentials",
       IDS_SETTINGS_ZELIUM_DIM_UNLOADED_ESSENTIALS},
      {"zeliumDimUnloadedEssentialsDescription",
       IDS_SETTINGS_ZELIUM_DIM_UNLOADED_ESSENTIALS_DESCRIPTION},
      {"zeliumMenuGroupBrowser", IDS_SETTINGS_ZELIUM_MENU_GROUP_BROWSER},
      {"zeliumMenuGroupLook", IDS_SETTINGS_ZELIUM_MENU_GROUP_LOOK},
      {"zeliumMenuGroupSafety", IDS_SETTINGS_ZELIUM_MENU_GROUP_SAFETY},
      {"zeliumMenuGroupAdvanced", IDS_SETTINGS_ZELIUM_MENU_GROUP_ADVANCED},
      {"zeliumMenuPrivacy", IDS_SETTINGS_ZELIUM_MENU_PRIVACY},
      {"zeliumStartupBoost", IDS_SETTINGS_ZELIUM_STARTUP_BOOST},
      {"zeliumStartupBoostDescription",
       IDS_SETTINGS_ZELIUM_STARTUP_BOOST_DESCRIPTION},
      {"zeliumStartupBoostAtLogin", IDS_SETTINGS_ZELIUM_STARTUP_BOOST_AT_LOGIN},
      {"zeliumStartupBoostAtLoginDescription",
       IDS_SETTINGS_ZELIUM_STARTUP_BOOST_AT_LOGIN_DESCRIPTION},
      {"zeliumBrowserLanguage", IDS_SETTINGS_ZELIUM_BROWSER_LANGUAGE},
      {"zeliumBrowserLanguageDescription",
       IDS_SETTINGS_ZELIUM_BROWSER_LANGUAGE_DESCRIPTION},
      {"zeliumBrowserLanguageManaged",
       IDS_SETTINGS_ZELIUM_BROWSER_LANGUAGE_MANAGED},
      {"zeliumBrowserLanguageSystem",
       IDS_SETTINGS_ZELIUM_BROWSER_LANGUAGE_SYSTEM},
  };
  html_source->AddLocalizedStrings(kLocalizedStrings);
}

}  // namespace settings

#endif  // CHROME_BROWSER_UI_WEBUI_SETTINGS_ZELIUM_SETTINGS_STRINGS_H_
