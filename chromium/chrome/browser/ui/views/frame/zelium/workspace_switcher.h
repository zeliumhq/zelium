// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_WORKSPACE_SWITCHER_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_WORKSPACE_SWITCHER_H_

#include <memory>
#include <optional>
#include <string>

class TabStripModel;

namespace gfx {
class Point;
class Rect;
}  // namespace gfx

namespace views {
class View;
}  // namespace views

namespace zelium {

// The workspaces' switcher, as in Zen: a dot, or the workspace's emoji, for
// each workspace, the one shown on a plate, and a plus button that creates a
// workspace. With one workspace the dots are hidden. In the toolbar in the
// strip they are two of its items, the dots in the foot's middle and the plus
// at its end unless the user dragged them elsewhere (docs/toolbar-zones.md);
// with the toolbar on top they have a foot of their own. The user hides the
// plus with the Create Space switch of the side panel's toolbar list
// (kShowWorkspaceCreatePref), and the foot of their own hides while neither
// shows. See docs/workspaces.md.

// The dots of the window whose strip is `model`.
std::unique_ptr<views::View> CreateWorkspaceSwitcher(TabStripModel* model);
// The plus button of the window whose strip is `model`.
std::unique_ptr<views::View> CreateWorkspaceCreateButton(TabStripModel* model);

// The dots and the plus as a foot of their own for `region`, the vertical
// strip's region of the window whose strip is `model`, while the toolbar is on
// top of the window. It hides while the toolbar is in the region, whose foot
// has them then. A child of `region` itself, as the toolbar in the strip is,
// not of its content area, whose bottom padding it would add to its own:
// LayOutStripAroundToolbar() (sidebar_toolbar.h) puts it where the toolbar's
// foot would be, a bar of GetBarHeight() at the strip's bottom edge
// (sidebar_metrics.h), and the tabs end above it.
std::unique_ptr<views::View> CreateWorkspaceFoot(views::View* region,
                                                 TabStripModel* model);

// The foot that CreateWorkspaceFoot() gave `region`, shown or not; null in a
// window that has none.
views::View* FindWorkspaceFoot(const views::View& region);

// Where the foot that CreateWorkspaceFoot() gave `region` starts along y in
// `region`, which is where the tabs end, or nullopt while that foot is
// hidden.
std::optional<int> GetWorkspaceFootTop(const views::View& region);

// During a tab drag in the window whose strip is `model`, with the pointer at
// `point_in_screen`: the dot under the pointer shows as hovered, the others
// not, and the id of its workspace is returned. The drag holds the mouse, so
// the dots get no events of their own.
std::optional<std::string> HoverWorkspaceDotInDrag(
    const TabStripModel* model,
    const gfx::Point& point_in_screen);

// A tab drag in the window whose strip is `model` ended: no dot shows as
// hovered for it any more.
void ClearWorkspaceDotHoverInDrag(const TabStripModel* model);

// Whether `point_in_screen` is on the dots of the window whose strip is
// `model`, or between them and `strip_bounds`, the strip's in screen
// coordinates: the box around both.
bool IsInWorkspaceSwitcherArea(const TabStripModel* model,
                               const gfx::Rect& strip_bounds,
                               const gfx::Point& point_in_screen);

// Whether `view` is one of the two, and whether it is the plus button.
bool IsWorkspaceSwitcherPart(const views::View* view);
bool IsWorkspaceCreateButton(const views::View* view);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_WORKSPACE_SWITCHER_H_
