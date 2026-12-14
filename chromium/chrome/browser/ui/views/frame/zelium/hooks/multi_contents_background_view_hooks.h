// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_MULTI_CONTENTS_BACKGROUND_VIEW_HOOKS_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_MULTI_CONTENTS_BACKGROUND_VIEW_HOOKS_H_

#include "chrome/browser/ui/views/frame/zelium/hooks/common_hooks.h"

class BrowserView;

namespace gfx {
class Canvas;
}  // namespace gfx

namespace views {
class View;
}  // namespace views

// zelium: what multi_contents_background_view.cc calls of zelium's code,
// besides common_hooks.h, which this includes and which says why. Each
// declaration is a copy of one in the header named above it, which has its
// documentation.
namespace zelium {

// sidebar_surface.h
void PaintPageShadows(gfx::Canvas& canvas,
                      const views::View& background,
                      const BrowserView* browser_view);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_MULTI_CONTENTS_BACKGROUND_VIEW_HOOKS_H_
