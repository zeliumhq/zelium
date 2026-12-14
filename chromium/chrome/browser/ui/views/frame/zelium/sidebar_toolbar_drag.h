// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_SIDEBAR_TOOLBAR_DRAG_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_SIDEBAR_TOOLBAR_DRAG_H_

class ToolbarView;

namespace views {
class Button;
class View;
}  // namespace views

// The drag of the items of the toolbar in the strip from one of its zones
// (sidebar_toolbar_zones.h) to another, in the window, see
// docs/toolbar-zones.md. One ItemDragger watches the presses on every
// toolbar in a strip; these are the ways the strip's other parts have to it.
// Only for the sidebar_toolbar*.cc files.
namespace zelium::sidebar_toolbar_internal {

// Whether the toolbar's items can be dragged: in the strip, and not in an
// incognito or guest window, which has no prefs of its own to keep their
// places in.
bool CanDragItemsIn(ToolbarView& toolbar);

// A button that opens something on a press would open it before the press
// could become a drag. In the strip it opens on the release, as the buttons
// Chromium lets the user drag do (PinnedActionToolbarButton): a click is a
// click all the same, and a press that moves is a drag.
void SetOpensOnRelease(views::Button* button, bool on_release);

// The app menu, the profile button, and the extensions button, by which the
// extensions move.
void SetMenusOpenOnRelease(ToolbarView& toolbar, bool on_release);

// The ItemDragger starts or stops watching the events of `toolbar`, which
// moves into the strip or out of it. Detaching puts an item dragged in it
// back first, as AbortItemDrag() does.
void AttachItemDragger(ToolbarView& toolbar);
void DetachItemDragger(ToolbarView& toolbar);

// Whether one of the items of `toolbar` is being dragged.
bool IsDraggingItemIn(const views::View* toolbar);

// Puts an item dragged in `toolbar` back at once, with no layout: the
// toolbar is on its way out of the strip.
void AbortItemDrag(ToolbarView& toolbar);

// `item` leaves the zones, as a pinned button Chromium takes back: a drag
// of it ends at once, before the item has no zone to be drawn over, and
// the rest of the press is swallowed, as when an item goes away under the
// pointer.
void DropDraggedItem(const views::View& item);

}  // namespace zelium::sidebar_toolbar_internal

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_SIDEBAR_TOOLBAR_DRAG_H_
