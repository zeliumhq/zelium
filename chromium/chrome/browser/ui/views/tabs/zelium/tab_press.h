// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_TABS_ZELIUM_TAB_PRESS_H_
#define CHROME_BROWSER_UI_VIEWS_TABS_ZELIUM_TAB_PRESS_H_

namespace ui {
class MouseEvent;
}  // namespace ui

namespace views {
class View;
}  // namespace views

namespace zelium {

// zelium: a row of the vertical tab strip gets a little narrower about its
// middle while the left button is held on it, and eases back when the button
// goes up, as a row does in Zen. The row's transform does it, so nothing is
// laid out or painted anew. A drag moves the row with that same transform,
// so the press ends before one starts. See docs/tab-press.md.

// `event` pressed a button on `tab`, a row of the vertical strip. The row
// narrows for the left button alone, and not for a touch.
void StartTabPress(views::View& tab, const ui::MouseEvent& event);

// The button went up, or the row lost the mouse: the row eases back.
void EndTabPress(views::View& tab);

// The row is its full width at once: a drag of it begins, or it leaves its
// container and hears of no release. A row that leaves its widget does this
// by itself.
void CancelTabPress(views::View& tab);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_TABS_ZELIUM_TAB_PRESS_H_
