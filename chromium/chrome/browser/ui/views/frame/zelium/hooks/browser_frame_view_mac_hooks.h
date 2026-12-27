// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_BROWSER_FRAME_VIEW_MAC_HOOKS_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_BROWSER_FRAME_VIEW_MAC_HOOKS_H_

#include "build/build_config.h"
#include "chrome/browser/ui/views/frame/zelium/hooks/common_hooks.h"

class BrowserView;

// zelium: what the code of macOS' window calls of zelium's code, besides
// common_hooks.h, which this includes and which says why:
// browser_frame_view_mac.mm, browser_native_widget_mac.mm and, on macOS,
// browser_view_layout_delegate_impl.cc. Each declaration is a copy of one in
// the header named above it, which has its documentation.
namespace zelium {

#if BUILDFLAG(IS_MAC)
// window_controls.h
bool FrameButtonsTakeRoom(const BrowserView& browser_view);
int GetTitleBarHeightInStrip(const BrowserView& browser_view);
float GetFrameButtonsOpacity(const BrowserView& browser_view);
bool ShowsFrameButtonsInFullscreen(const BrowserView& browser_view);
#endif  // BUILDFLAG(IS_MAC)

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_BROWSER_FRAME_VIEW_MAC_HOOKS_H_
