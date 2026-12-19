// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_BROWSER_DESKTOP_WINDOW_TREE_HOST_LINUX_HOOKS_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_BROWSER_DESKTOP_WINDOW_TREE_HOST_LINUX_HOOKS_H_

#include <vector>

class BrowserView;

namespace gfx {
class Rect;
}  // namespace gfx

namespace ui {
class PlatformWindow;
}  // namespace ui

// zelium: what browser_desktop_window_tree_host_linux.cc calls of zelium's
// code. Each declaration is a copy of one in the header named above it,
// which has its documentation; common_hooks.h says why.
namespace zelium {

// window_glass.h
void UpdateWindowGlassHints(BrowserView& browser_view,
                            ui::PlatformWindow& window,
                            float scale,
                            bool showing_frame,
                            bool fullscreen,
                            std::vector<gfx::Rect>& opaque_region);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_BROWSER_DESKTOP_WINDOW_TREE_HOST_LINUX_HOOKS_H_
