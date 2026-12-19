// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_TABS_ZELIUM_TAB_STYLE_H_
#define CHROME_BROWSER_UI_VIEWS_TABS_ZELIUM_TAB_STYLE_H_

#include "chrome/browser/ui/tabs/tab_style.h"

namespace gfx {
class Canvas;
}  // namespace gfx

namespace views {
class View;
}  // namespace views

// zelium: how VerticalTabStyleViews draws a tab of the vertical strip. On the
// sidebar surface (frame/zelium/sidebar_surface.h) the active tab is a card
// and the rest only show a wash under the pointer or when selected.
namespace zelium {

// Paints the tab `tab` as a row of the sidebar surface, with corners of
// `radius` and the pointer `hover` of the way onto it. Returns false off the
// sidebar surface, where the tab paints itself.
bool PaintSidebarTab(gfx::Canvas* canvas,
                     const views::View& tab,
                     float radius,
                     TabStyle::TabSelectionState state,
                     double hover);

// Gives `colors` of the tab `tab` what its children blend into on the sidebar
// surface, and Zen's title colour over it. Leaves them alone off the surface.
void AdjustSidebarTabColors(const views::View& tab,
                            TabStyle::TabSelectionState state,
                            bool hovering,
                            TabStyle::TabColors& colors);

// How much rounder the corners of the tab `tab` are than
// LayoutConstant::kVerticalTabCornerRadius, the radius of Helium's: a tab
// row has the tab row style's corners (frame/zelium/tab_rows.h) and a tile of
// the expanded Essentials grid its own.
int GetTabStyleRadiusDelta(const views::View& tab);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_TABS_ZELIUM_TAB_STYLE_H_
