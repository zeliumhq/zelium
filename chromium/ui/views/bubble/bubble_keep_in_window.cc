// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "ui/views/bubble/bubble_keep_in_window.h"

#include "ui/views/view.h"
#include "ui/views/widget/widget.h"

namespace views {

DEFINE_UI_CLASS_PROPERTY_KEY(bool, kKeepAnchoredBubblesInWindowKey, false)

bool KeepsAnchoredBubblesInWindow(const View* anchor) {
  for (const View* view = anchor; view; view = view->parent()) {
    if (view->GetProperty(kKeepAnchoredBubblesInWindowKey)) {
      return true;
    }
  }
  return false;
}

std::optional<gfx::Rect> GetWindowBoundsForKeptBubbles(const View* anchor) {
  if (!KeepsAnchoredBubblesInWindow(anchor) || !anchor->GetWidget()) {
    return std::nullopt;
  }
  return anchor->GetWidget()->GetWindowBoundsInScreen();
}

}  // namespace views
