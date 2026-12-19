// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_VERTICAL_NEW_TAB_BUTTON_HOOKS_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_VERTICAL_NEW_TAB_BUTTON_HOOKS_H_

class VerticalNewTabButton;

// zelium: what vertical_new_tab_button.cc calls of zelium's code.
// common_hooks.h says why this header exists. Each declaration is a copy of one in the header named above
// it, which has its documentation.
namespace zelium {

// tab_rows.h
void StyleNewTabRow(VerticalNewTabButton& button);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_VERTICAL_NEW_TAB_BUTTON_HOOKS_H_
