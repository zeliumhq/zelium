// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_SIDEBAR_ANIMATIONS_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_SIDEBAR_ANIMATIONS_H_

#include "chrome/browser/ui/animation/browser_animation_provider.h"
#include "chrome/browser/ui/animation/browser_animation_types.h"
#include "ui/base/interaction/safe_castable.h"

namespace zelium {

// zelium: the slide of the docked sidebar as it is hidden and put back, see
// sidebar_hide.h, on the browser's BrowserAnimationController as Chromium's
// side panel and vertical tab strip have theirs (SidePanelAnimations,
// TabStripAnimations): ticked by the compositor at the display's rate, with
// the side panel's curve, so that the two slide alike, and a quarter less of
// its duration (kSlideDurationMs).
//
// BrowserViewParts registers it once per browser and subscribes to
// kSidebarDock; the browser's layout reads the sequences through
// GetSidebarDockMotion().
class ZeliumSidebarAnimations : public CachingBrowserAnimationProvider {
 public:
  DECLARE_SAFE_CAST_TARGET()

  ZeliumSidebarAnimations();
  ~ZeliumSidebarAnimations() override;

  // The docked sidebar's slide.
  DECLARE_CLASS_BROWSER_ANIMATION_GROUP(kSidebarDock);

  // Out of the window as it is hidden, and into it as it is put back. Either
  // starts where the other one is when it turns it round.
  DECLARE_CLASS_BROWSER_ANIMATION_MOTION(kHide);
  DECLARE_CLASS_BROWSER_ANIMATION_MOTION(kShow);

  // How much of the docked sidebar is in the window: 1 docked, 0 out.
  DECLARE_CLASS_BROWSER_ANIMATION_SEQUENCE(kStripReveal);
  // How much of the sidebar's room the page leaves it: 1 docked, 0 none.
  DECLARE_CLASS_BROWSER_ANIMATION_SEQUENCE(kPageRoom);

  // How long a slide takes: a quarter less than a side panel's 350 ms
  // (SidePanelAnimations), which the user found slow for the sidebar
  // (2026-12-13). Not the slide of compact mode's card, or of a hidden
  // sidebar's, as the pointer brings it out over the page
  // (kZenModeRevealAnimationDuration in browser_view.cc), which stays as it is.
  static constexpr int kSlideDurationMs = 260;

  // CachingBrowserAnimationProvider:
  GroupInfos GenerateAnimations() const override;
};

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_SIDEBAR_ANIMATIONS_H_
