// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_BROWSER_NAVIGATOR_HOOKS_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_BROWSER_NAVIGATOR_HOOKS_H_

class BrowserView;

// zelium: what browser_navigator.cc calls of zelium's code. common_hooks.h
// says why this header exists. Each declaration is a copy of one in the
// header named above it, which has its documentation.
namespace zelium {

// sidebar_hide.h
bool IsSidebarHidden(const BrowserView* browser_view);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_BROWSER_NAVIGATOR_HOOKS_H_
