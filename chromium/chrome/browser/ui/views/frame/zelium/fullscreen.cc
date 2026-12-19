// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/frame/zelium/fullscreen.h"

#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/exclusive_access/exclusive_access_manager.h"
#include "chrome/browser/ui/exclusive_access/fullscreen_controller.h"
#include "chrome/browser/ui/tabs/vertical_tab_strip_state_controller.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_hide.h"

namespace zelium {

namespace {

// Whether the window has the sidebar layout, from what decides it rather
// than BrowserView::ShouldDrawVerticalTabStrip(), which asks the window's
// features and so whether fullscreen hides them: from here that would ask
// this again. The toolbar tab strip, Helium's compact layout, has none.
bool HasSidebarLayout(BrowserView& browser_view) {
  if (!browser_view.GetIsNormalType() ||
      browser_view.ShouldDrawToolbarTabStrip()) {
    return false;
  }
  const tabs::VerticalTabStripStateController* const controller =
      tabs::VerticalTabStripStateController::From(browser_view.browser());
  return controller && controller->ShouldDisplayVerticalTabs();
}

// A page's own fullscreen or an extension's, entered or on its way, as
// fullscreen_utils::IsInContentFullscreen() has it on Mac.
bool IsInContentFullscreen(BrowserView& browser_view) {
  ExclusiveAccessManager* const manager =
      ExclusiveAccessManager::From(browser_view.browser());
  FullscreenController* const controller =
      manager ? manager->fullscreen_controller() : nullptr;
  return controller && (controller->IsWindowFullscreenForTabOrPending() ||
                        controller->IsExtensionFullscreenOrPending());
}

}  // namespace

bool ShouldHideTopUIInFullscreen(BrowserView& browser_view) {
  return !HasSidebarLayout(browser_view) || IsInContentFullscreen(browser_view);
}

bool DropsRoundedFrameInFullscreen(BrowserView& browser_view) {
  return ShouldHideTopUIInFullscreen(browser_view) ||
         IsSidebarHidden(&browser_view);
}

}  // namespace zelium
