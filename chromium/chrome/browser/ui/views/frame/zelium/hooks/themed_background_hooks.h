// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_THEMED_BACKGROUND_HOOKS_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_THEMED_BACKGROUND_HOOKS_H_

#include "chrome/browser/ui/views/frame/zelium/hooks/common_hooks.h"

class BrowserView;

// zelium: what themed_background.cc calls of zelium's code, besides
// common_hooks.h, which this includes and which says why. Each declaration is
// a copy of one in the header named above it, which has its documentation.
namespace zelium {

// window_glass.h
bool IsWindowGlass(const BrowserView* browser_view);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_THEMED_BACKGROUND_HOOKS_H_
