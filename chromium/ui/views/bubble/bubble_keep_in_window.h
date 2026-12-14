// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef UI_VIEWS_BUBBLE_BUBBLE_KEEP_IN_WINDOW_H_
#define UI_VIEWS_BUBBLE_BUBBLE_KEEP_IN_WINDOW_H_

#include <optional>

#include "ui/base/class_property.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/views_export.h"

namespace views {

// zelium: set on a view to keep the bubbles anchored in it, or in any view
// below it, inside the anchor's window. Such a bubble mirrors its arrow when
// it would leave the window, as bubbles do by default on other platforms
// (PlatformStyle::kAdjustBubbleIfOffscreen is false on Linux). The toolbar
// sets it while it lives in a vertical tab strip at the window's edge, where
// bubbles that open to the left or below their button would leave the screen.
VIEWS_EXPORT extern const ui::ClassProperty<bool>* const
    kKeepAnchoredBubblesInWindowKey;

class View;

// Whether `anchor` or a view above it has kKeepAnchoredBubblesInWindowKey.
VIEWS_EXPORT bool KeepsAnchoredBubblesInWindow(const View* anchor);

// The bounds on the screen of the window that bubbles anchored to `anchor`
// are kept in, or nothing when they are not kept in it.
VIEWS_EXPORT std::optional<gfx::Rect> GetWindowBoundsForKeptBubbles(
    const View* anchor);

}  // namespace views

#endif  // UI_VIEWS_BUBBLE_BUBBLE_KEEP_IN_WINDOW_H_
