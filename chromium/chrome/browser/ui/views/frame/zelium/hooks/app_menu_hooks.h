// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_APP_MENU_HOOKS_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_APP_MENU_HOOKS_H_

#include "ui/gfx/geometry/insets.h"
#include "ui/views/controls/menu/menu_types.h"

namespace views {
class View;
}  // namespace views

// zelium: what app_menu.cc and app_menu_button.cc call of zelium's code,
// besides common_hooks.h, which says why. Each declaration is a copy of one
// in the header named above it, which has its documentation.
namespace zelium {

// sidebar_toolbar.h
views::MenuAnchorPosition GetSidebarToolbarMenuAnchor(
    const views::View& button,
    views::MenuAnchorPosition anchor);
gfx::Insets GetToolbarInteriorMargin(const views::View& view);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_APP_MENU_HOOKS_H_
