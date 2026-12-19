// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_TABS_WORKSPACES_WORKSPACE_MENU_H_
#define CHROME_BROWSER_UI_VIEWS_TABS_WORKSPACES_WORKSPACE_MENU_H_

#include <string>

#include "base/functional/callback_forward.h"
#include "ui/base/mojom/menu_source_type.mojom-forward.h"

namespace gfx {
class Point;
}  // namespace gfx

namespace views {
class View;
}  // namespace views

namespace zelium {

class WorkspaceModel;

// Shows Zen's menu of the workspace `id` at `point` (in screen coordinates)
// over `anchor`: Change Name…, Change Icon…, the list of workspaces when it
// is the header's menu, Unload Space, Unload All Other Spaces, Create Space
// and Delete Space. `rename` starts renaming a workspace in its header.
// `create` starts creating a workspace, see workspace_creation.h.
void ShowWorkspaceMenu(WorkspaceModel& model,
                       const std::string& id,
                       views::View* anchor,
                       const gfx::Point& point,
                       ui::mojom::MenuSourceType source_type,
                       bool from_header,
                       base::RepeatingCallback<void(const std::string&)> rename,
                       base::RepeatingClosure create);

// Shows a grid of emoji under `anchor` that sets the icon of workspace `id`,
// with a search field over it and "No icon" when it has one, as Zen's picker
// does.
void ShowWorkspaceIconPicker(WorkspaceModel& model,
                             const std::string& id,
                             views::View* anchor);

// Asks before deleting the workspace `id` with all its tabs, and deletes it.
void ConfirmDeleteWorkspace(WorkspaceModel& model, const std::string& id);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_TABS_WORKSPACES_WORKSPACE_MENU_H_
