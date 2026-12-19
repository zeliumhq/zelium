// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_SIDEBAR_CONTEXT_MENU_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_SIDEBAR_CONTEXT_MENU_H_

#include "ui/base/mojom/menu_source_type.mojom-forward.h"

class BrowserView;
class TabStripRegionView;

namespace gfx {
class Point;
}  // namespace gfx

// zelium: the sidebar's own menu, for a right click on the room of the
// vertical tab strip that has no menu of its own: below the last tab, between
// tabs and tiles, around the workspaces' dots, and the empty room of the
// toolbar's rows in the strip. New tab, Reopen closed tab and New split view;
// Create space; Hide/Show sidebar, Sidebar on the right, Toolbar on top and
// Tree-style tabs (the last three checked while on); Customize toolbar,
// Sidebar settings and Settings. Tabs, Essentials, a workspace's header and
// dots, the New Tab row, tab groups and the toolbar's buttons keep their
// menus. See docs/menus.md.
namespace zelium {

// Gives `region`, the vertical tab strip region of `browser_view`, the
// sidebar's menu, in a normal window. For a click on the room of the strip
// that no view under it takes. It lives as long as `region`.
void InstallSidebarContextMenu(TabStripRegionView& region,
                               BrowserView& browser_view);

// Shows the sidebar's menu for a click at `point_in_screen` that the window
// was given as a click on its caption, as the room of the strip below the
// tabs is (it moves the window): on Linux the desktop's right click there
// asks the frame for the window's menu, and no view sees the click. The empty
// room of the toolbar's rows in the strip is such a caption too. Returns
// whether it showed the menu, not for a click outside the strip, on a view of
// the toolbar in it, nor from the keyboard.
bool ShowSidebarContextMenuAt(BrowserView& browser_view,
                              const gfx::Point& point_in_screen,
                              ui::mojom::MenuSourceType source_type);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_SIDEBAR_CONTEXT_MENU_H_
