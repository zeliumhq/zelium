// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_LOCATION_ICON_VIEW_HOOKS_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_LOCATION_ICON_VIEW_HOOKS_H_

namespace views {
class View;
}  // namespace views

// zelium: what location_icon_view.cc calls of zelium's code, besides
// common_hooks.h, which says why. Each declaration is a copy of one in the
// header named above it, which has its documentation.
namespace zelium {

// address_icons.h
bool HasAddressIconsAtEnd(const views::View& location_bar);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_LOCATION_ICON_VIEW_HOOKS_H_
