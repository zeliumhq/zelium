// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_TOOLBAR_VIEW_HOOKS_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_TOOLBAR_VIEW_HOOKS_H_

#include <memory>

#include "ui/gfx/geometry/insets.h"

class BrowserView;
class PinnedActionToolbarButton;
class PinnedToolbarActionsContainer;
class ToolbarView;

namespace views {
class View;
}  // namespace views

// zelium: what toolbar_view.cc and pinned_toolbar_actions_container.cc, its
// container of the pinned buttons, call of zelium's code, besides
// common_hooks.h, which says why. Each declaration is a copy of one in the
// header named above it, which has its documentation.
namespace zelium {

// sidebar_hide.h
bool IsSidebarFloating(const BrowserView* browser_view);
bool IsTopBarHidden(const BrowserView* browser_view);
bool CompactModeHidesSidebar(const BrowserView* browser_view);

// sidebar_toolbar.h
gfx::Insets GetToolbarInteriorMargin(const views::View& view);
const char* GetCenteredAddressBarPref();
gfx::Insets PrepareSidebarToolbarLayout(ToolbarView& toolbar,
                                        const gfx::Insets& interior_margin);
void LayoutSidebarToolbar(ToolbarView& toolbar);
bool CanToolbarButtonBeVisible(const views::View& button);
void ReturnToolbarButtonToActionsContainer(
    PinnedToolbarActionsContainer& actions,
    PinnedActionToolbarButton& button);
views::View* ReleaseToolbarButtonFromStrip(PinnedActionToolbarButton& button);
PinnedActionToolbarButton* AddPinnedToolbarButton(
    PinnedToolbarActionsContainer& actions,
    std::unique_ptr<PinnedActionToolbarButton> button);
void PinPoppedOutToolbarButton(PinnedToolbarActionsContainer& actions,
                               PinnedActionToolbarButton& button);
views::View* GetHiddenToolbarButtonAnchor(views::View* button);

// zen_mode_reveal.h
void RevealZenModeSideChromeImmediately(BrowserView& browser_view);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_TOOLBAR_VIEW_HOOKS_H_
