// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "base/functional/bind.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/tabs/tree/tab_tree_model.h"
#include "chrome/browser/ui/tabs/workspaces/workspace_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/tabs/common/tab_strip_collection_controller.h"
#include "chrome/browser/ui/views/tabs/common/tab_view.h"
#include "chrome/browser/ui/views/tabs/dragging/tab_drag_context.h"
#include "chrome/browser/ui/views/tabs/dragging/tab_drag_controller.h"
#include "chrome/browser/ui/views/tabs/essentials/essentials_tile.h"
#include "chrome/browser/ui/views/tabs/tree/tab_tree_views.h"
#include "chrome/browser/ui/views/tabs/zelium/hooks/tab_drag_controller_hooks.h"
#include "chrome/browser/ui/views/tabs/zelium/hooks/tab_strip_hooks.h"
#include "chrome/browser/ui/views/tabs/zelium/hooks/tab_view_hooks.h"
#include "chrome/browser/ui/views/tabs/zelium/smooth_wheel_scroll.h"
#include "chrome/browser/ui/views/tabs/zelium/tab_selection_reset.h"
#include "ui/compositor/paint_recorder.h"
#include "ui/events/event.h"
#include "ui/events/event_constants.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/paint_info.h"
#include "ui/views/widget/widget.h"

namespace zelium {

void SetUpVerticalTabStrip(views::View* tab_strip_view,
                           TabStripCollectionController* controller,
                           views::ScrollView* scroll_view) {
  InstallTabTreeViewController(tab_strip_view, controller);
  EnableSmoothWheelScrolling(scroll_view);
  // The rows move as on a spring, see docs/strip-motion.md.
  controller->animation_coordinator().set_spring(true);
  // A press away from the tabs drops a selection of several.
  EnableTabSelectionReset(tab_strip_view,
                          controller->GetBrowserView()->browser()
                              ->GetTabStripModel());
}

void PaintTabViewOverlays(TabView& tab_view,
                          const gfx::Rect& icon_bounds,
                          const views::PaintInfo& info) {
  ui::PaintRecorder recorder(info.context(), tab_view.size());
  PaintTabTreeDecorations(tab_view, icon_bounds, recorder.canvas());
  PaintEssentialTileBadges(tab_view, recorder.canvas());
}

base::ScopedClosureRunner ReleaseCaptureAfterDrag(views::Widget& widget,
                                                  bool mouse_drag) {
  if (!mouse_drag) {
    return base::ScopedClosureRunner();
  }
  return base::ScopedClosureRunner(
      base::BindOnce(&views::Widget::ReleaseCapture, widget.GetWeakPtr()));
}

void CancelTabTreeDrag(TabStripModel* model) {
  if (TabTreeModel* const tree = TabTreeModel::ForModel(model)) {
    tree->CancelDrag();
  }
}

bool KeepsTabDragAtKey(TabDragContext* source_context,
                       const ui::KeyEvent& event) {
  // A press that has not moved far enough is no drag yet: a key ends it as
  // in Chromium.
  if (!source_context || !source_context->GetDragController() ||
      !source_context->GetDragController()->started_drag() ||
      !WorkspaceModel::ForModel(source_context->GetTabStripModel())) {
    return false;
  }
  const ui::KeyboardCode key = event.key_code();
  if (key == ui::VKEY_CONTROL || key == ui::VKEY_LCONTROL ||
      key == ui::VKEY_RCONTROL) {
    return true;
  }
  constexpr int kModifiers = ui::EF_CONTROL_DOWN | ui::EF_ALT_DOWN |
                             ui::EF_SHIFT_DOWN | ui::EF_COMMAND_DOWN;
  if ((event.flags() & kModifiers) != ui::EF_CONTROL_DOWN) {
    return false;
  }
  return (key >= ui::VKEY_1 && key <= ui::VKEY_9) ||
         (key >= ui::VKEY_NUMPAD1 && key <= ui::VKEY_NUMPAD9);
}

}  // namespace zelium
