// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_BROWSER_WIDGET_HOOKS_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_BROWSER_WIDGET_HOOKS_H_

#include "ui/base/mojom/menu_source_type.mojom-forward.h"

class BrowserView;

namespace gfx {
class Point;
}  // namespace gfx

// zelium: what browser_widget.cc calls of zelium's code, besides
// common_hooks.h, which says why. Each declaration is a copy of one in the
// header named above it, which has its documentation.
namespace zelium {

// sidebar_context_menu.h
bool ShowSidebarContextMenuAt(BrowserView& browser_view,
                              const gfx::Point& point_in_screen,
                              ui::mojom::MenuSourceType source_type);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_BROWSER_WIDGET_HOOKS_H_
