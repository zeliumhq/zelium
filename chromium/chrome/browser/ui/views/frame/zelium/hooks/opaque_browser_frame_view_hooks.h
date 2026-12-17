// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_OPAQUE_BROWSER_FRAME_VIEW_HOOKS_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_OPAQUE_BROWSER_FRAME_VIEW_HOOKS_H_

class BrowserView;
class SkPath;

namespace gfx {
class Canvas;
}  // namespace gfx

namespace views {
class View;
}  // namespace views

// zelium: what opaque_browser_frame_view.cc calls of zelium's code, besides
// common_hooks.h, which says why. Each declaration is a copy of one in the
// header named above it, which has its documentation.
namespace zelium {

// top_bar_over_page.h
bool IsTopBarOverPage(const BrowserView* browser_view);

// window_controls.h
bool AreWindowControlsShown(const BrowserView* browser_view);

// window_glass.h
bool IsWindowGlass(const BrowserView* browser_view);
bool PaintWindowGlass(gfx::Canvas& canvas,
                      const views::View& frame,
                      const SkPath& shape);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_OPAQUE_BROWSER_FRAME_VIEW_HOOKS_H_
