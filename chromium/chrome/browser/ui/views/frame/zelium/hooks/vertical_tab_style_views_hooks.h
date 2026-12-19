// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_VERTICAL_TAB_STYLE_VIEWS_HOOKS_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_VERTICAL_TAB_STYLE_VIEWS_HOOKS_H_

#include "chrome/browser/ui/views/frame/zelium/sidebar_row_state.h"
#include "third_party/skia/include/core/SkColor.h"

namespace gfx {
class Canvas;
class Insets;
class RectF;
}  // namespace gfx

namespace ui {
class ColorProvider;
}  // namespace ui

// zelium: what vertical_tab_style_views.cc calls of zelium's code, besides
// common_hooks.h, which says why. Each declaration is a copy of one in the
// header named above it, which has its documentation.
namespace zelium {

// sidebar_surface.h
SkColor GetSidebarRowBackgroundColor(const ui::ColorProvider& color_provider,
                                     SidebarRowState state,
                                     double hover);
void PaintSidebarRow(gfx::Canvas* canvas,
                     const gfx::RectF& bounds,
                     float radius,
                     const ui::ColorProvider& color_provider,
                     SidebarRowState state,
                     double hover,
                     bool on_glass);
SkColor GetSidebarRowTextColor(const ui::ColorProvider& color_provider,
                               SidebarRowState state,
                               SkColor background);

// tab_rows.h
int GetTabRowCornerRadius();
gfx::Insets GetTabRowContentsInsets();

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_VERTICAL_TAB_STYLE_VIEWS_HOOKS_H_
