// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_TAB_VIEW_VERTICAL_LAYOUT_HOOKS_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_TAB_VIEW_VERTICAL_LAYOUT_HOOKS_H_

namespace views {
class Label;
}  // namespace views

// zelium: what tab_view_vertical_layout.cc calls of zelium's code.
// common_hooks.h says why this header exists. Each declaration is a copy of one in the header named above
// it, which has its documentation.
namespace zelium {

// tab_rows.h
int GetTabRowIconGap();
bool ShowsCloseButtonOnActiveRow();
void StyleTabRowTitle(views::Label& title);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_TAB_VIEW_VERTICAL_LAYOUT_HOOKS_H_
