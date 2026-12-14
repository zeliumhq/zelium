// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_TABS_ZELIUM_HOOKS_TAB_DRAG_CONTROLLER_HOOKS_H_
#define CHROME_BROWSER_UI_VIEWS_TABS_ZELIUM_HOOKS_TAB_DRAG_CONTROLLER_HOOKS_H_

// zelium: what tab_drag_controller.cc calls of zelium's code.
#include "base/functional/callback_helpers.h"
#include "chrome/browser/ui/tabs/tree/tab_tree_model.h"

class TabDragContext;
class TabStripModel;

namespace ui {
class KeyEvent;
}  // namespace ui

namespace views {
class Widget;
}  // namespace views

namespace zelium {

// Returns a runner that releases the mouse capture of `widget`, if it still
// exists, when it goes out of scope, or does nothing if `mouse_drag` is
// false. A mouse drag ended by a key while the button is down needs that, or
// the pressed tab stays hovered and the next click goes nowhere.
base::ScopedClosureRunner ReleaseCaptureAfterDrag(views::Widget& widget,
                                                  bool mouse_drag);

// Puts the tabs of a canceled drag in `model` back in their places in the
// tab tree.
void CancelTabTreeDrag(TabStripModel* model);

// Whether `event`, a key pressed during a tab drag from `source_context`,
// leaves the drag running, where Chromium ends a drag at any key. In a window
// with workspaces Ctrl+1 to Ctrl+9 show another workspace and the dragged
// tabs go along, so Ctrl and those keys don't end a drag that has started.
bool KeepsTabDragAtKey(TabDragContext* source_context,
                       const ui::KeyEvent& event);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_TABS_ZELIUM_HOOKS_TAB_DRAG_CONTROLLER_HOOKS_H_
