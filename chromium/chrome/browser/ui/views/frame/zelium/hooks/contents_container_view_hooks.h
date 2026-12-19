// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_CONTENTS_CONTAINER_VIEW_HOOKS_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_CONTENTS_CONTAINER_VIEW_HOOKS_H_

class BrowserView;

namespace views {
class View;
}  // namespace views

// zelium: what contents_container_view.cc calls of zelium's code, besides
// common_hooks.h, which says why. Each declaration is a copy of one in the
// header named above it, which has its documentation.
namespace zelium {

// sidebar_surface.h
bool UpdatePageCardRadius(views::View& page,
                          const BrowserView* browser_view,
                          bool rounded);
int GetPageCardRadiusOf(const views::View& page);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_CONTENTS_CONTAINER_VIEW_HOOKS_H_
