// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_BROWSER_VIEW_HOOKS_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_BROWSER_VIEW_HOOKS_H_

#include "base/functional/callback_helpers.h"
#include "chrome/browser/ui/views/frame/zelium/browser_view_parts.h"
#include "chrome/browser/ui/views/frame/zelium/hooks/common_hooks.h"

class BrowserView;

namespace gfx {
class Point;
}  // namespace gfx

// zelium: what browser_view.cc calls of zelium's code, besides
// common_hooks.h and BrowserViewParts, which this includes. common_hooks.h
// says why. Each declaration is a copy of one in the header named above it,
// which has its documentation.
namespace zelium {

// chrome/browser/ui/tabs/workspaces/workspace_model.h
base::ScopedClosureRunner SelectTabsWithNumberKeys(bool select_tabs);

// powerbar.h
void HidePowerbar(BrowserView& browser_view);
bool IsPowerbarOpen(const BrowserView& browser_view);

// sidebar_toolbar.h
void TearDownSidebarToolbar(BrowserView& browser_view);

// window_controls.h
void UpdateWindowControls(BrowserView& browser_view, bool enabled);
bool IsOverWindowControlsInStrip(const BrowserView& browser_view,
                                 const gfx::Point& point);
bool IsWindowControlsBarCaption(const BrowserView& browser_view,
                                const gfx::Point& point);

// window_corners.h
void WatchWindowCorners(BrowserView& browser_view);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_BROWSER_VIEW_HOOKS_H_
