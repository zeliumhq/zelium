// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_WINDOW_CONTROLS_BAR_LAYOUT_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_WINDOW_CONTROLS_BAR_LAYOUT_H_

#include "base/memory/raw_ptr.h"
#include "ui/gfx/geometry/rect.h"

namespace views {
class View;
}  // namespace views

namespace zelium {

// How the browser's layout places the view with the window buttons, see
// GetWindowControlsBarLayout() in window_controls.h. A header of its own, for
// the hooks headers too, see hooks/common_hooks.h.
struct WindowControlsBarLayout {
  raw_ptr<views::View> view;
  gfx::Rect bounds;
  bool visible = false;
  // What the bar takes off the top of `page_area` from everything else in
  // it: only the bar that stays open. The view lies over the room the page
  // keeps above itself, so it is taller than this.
  int height = 0;
  // How far down the bar that opens for the pointer reaches over the page,
  // which it slides over without moving it: the row with the buttons.
  int overlay_height = 0;
};

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_WINDOW_CONTROLS_BAR_LAYOUT_H_
