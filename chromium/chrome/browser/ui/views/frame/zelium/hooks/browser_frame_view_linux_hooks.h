// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_BROWSER_FRAME_VIEW_LINUX_HOOKS_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_BROWSER_FRAME_VIEW_LINUX_HOOKS_H_

class BrowserView;

namespace gfx {
class RoundedCornersF;
}  // namespace gfx

// zelium: what browser_frame_view_linux.cc calls of zelium's code. Each
// declaration is a copy of one in the header named above it, which has its
// documentation; common_hooks.h says why.
namespace zelium {

// window_glass.h
void UpdateWindowGlassCorners(BrowserView* browser_view,
                              gfx::RoundedCornersF& corners);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_BROWSER_FRAME_VIEW_LINUX_HOOKS_H_
