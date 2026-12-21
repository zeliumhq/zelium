// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_TABS_WORKSPACES_WORKSPACE_STRIP_H_
#define CHROME_BROWSER_UI_VIEWS_TABS_WORKSPACES_WORKSPACE_STRIP_H_

#include <optional>
#include <string>
#include <vector>

#include "base/memory/raw_ptr.h"

class TabStripCollectionController;
enum class EndDragReason;
class TabStripModel;
class TabView;

namespace gfx {
class Point;
class Rect;
}  // namespace gfx

namespace views {
struct ProposedLayout;
class View;
}  // namespace views

namespace zelium {

class WorkspaceStrip;

// The workspaces in the vertical tab strip, see docs/workspaces.md. Each
// workspace is a column of the unpinned tabs' container: its header with the
// icon and the name, its pinned tabs, a line with Zen's "Clear" button, a "New
// Tab" row and its other tabs. The strip shows the column of the workspace
// the window shows. Switching slides the columns sideways together, the way
// Zen slides its spaces, and a swipe on a touchpad moves them with the
// fingers.

// Installs the workspaces on `tab_strip_view`, the vertical TabStripView of a
// browser whose strip is `model`. `controller` animates the strip's layout
// while collapsed pinned tabs fold away or open.
void InstallWorkspaceStrip(views::View* tab_strip_view,
                           TabStripModel* model,
                           TabStripCollectionController* controller);

// Starts creating a workspace in the window whose strip is `model`.
void CreateWorkspaceInStrip(TabStripModel* model);

// Shows the menu of workspace `id` of the window whose strip is `model`, from
// the switcher's button `anchor`, at `point` in screen coordinates.
void ShowWorkspaceMenuInStrip(TabStripModel* model,
                              const std::string& id,
                              views::View* anchor,
                              const gfx::Point& point);

// The title `tab_view` shows: `title`, the page's, unless the user gave the
// tab one of their own.
std::u16string GetWorkspaceTabTitle(const TabView& tab_view,
                                    std::u16string title);

// A tab drag starts in the strip of `model`, or comes into it.
void StartWorkspaceDrag(TabStripModel& model);

// A tab drag in the strip of `model` ended or left the window.
void EndWorkspaceDrag(TabStripModel& model);


// A step of a tab drag in the strip of `model`, after the drag moved the
// tabs. Over a dot of the switcher the window shows its workspace, and after
// half a second at the strip's side edge the workspace on that side, the
// dragged tabs going along. Then the dragged tabs are pinned in the workspace
// shown while the pointer, at `point_in_screen`, is above the workspace's
// line, and unpinned below it.
void UpdateWorkspaceDrag(TabStripModel& model,
                         const gfx::Point& point_in_screen);

// Whether the strip of `model` slides to another workspace during a tab drag.
// The drag moves no tabs and the rows don't spring until the columns are
// still, when the dragged tabs join the workspace shown under the pointer.
bool IsWorkspaceDragHeld(const TabStripModel& model);

// Called when a tab drag in the strip of `model` would end for `reason`.
// Returns true, and keeps the drag running, while the strip slides to another
// workspace and the pointer let go: the dragged tabs drop there under the
// pointer once the columns are still. Without it they dropped back into the
// workspace going away and jumped over once the slide ended. Any other end
// of the drag, a press or a switch lands such a drop at once.
bool DeferWorkspaceDrop(TabStripModel& model, EndDragReason reason);

// Whether a tab drag in the strip of `model`, whose tabs are draggable in
// `draggable_bounds`, stays in the strip with the pointer at
// `point_in_screen` outside those bounds: over the workspaces' dots, or
// between the tabs and the dots. Without it the drag would take the tabs out
// into a window of their own on the way to the dots.
bool IsInWorkspaceDragArea(TabStripModel& model,
                           const gfx::Rect& draggable_bounds,
                           const gfx::Point& point_in_screen);

// Whether `child`, a row of the unpinned tabs' container, belongs to the
// workspace the window shows. Rows of other workspaces have no height.
bool IsRowInShownWorkspace(const views::View* child);

// Whether `row` is a pinned tab of collapsed pinned tabs that is folding
// away. It stays visible while it shrinks and fades.
bool IsWorkspaceRowFolding(const views::View* row);

// How far the layout puts the column of `row`, a row of the unpinned tabs'
// container, sideways from where it rests: the column coming in during a
// switch between workspaces is a strip's width beside the one shown. Nullopt
// for a row with no tab, which a closing row no longer has, and for a row of a
// workspace with no column shown.
std::optional<int> GetWorkspaceRowXOffset(const views::View* row);

// How far the slide between workspaces draws `row`, a child of the unpinned
// tabs' container, sideways beyond where the layout puts it. The slide moves
// the columns by their rows' transforms; a row it doesn't move, such as a
// dragged one, has 0.
float GetWorkspaceRowSlideX(const views::View* row);

// Whether the slide between workspaces moves `row` by its transform now.
bool IsWorkspaceRowSliding(const views::View* row);

// The unpinned tabs' container lays its rows out in the workspaces' columns
// through this, row by row in strip order.
class WorkspaceColumns {
 public:
  // `container` is the UnpinnedTabContainerView, `x` and `width` where a row
  // without indent goes.
  WorkspaceColumns(const views::View& container, int x, int width);
  WorkspaceColumns(const WorkspaceColumns&) = delete;
  WorkspaceColumns& operator=(const WorkspaceColumns&) = delete;
  ~WorkspaceColumns();

  // Whether the window has workspaces; without, the container lays out as
  // Chromium does.
  bool enabled() const { return strip_ != nullptr; }

  // The column `child` is in, or nullopt when no column shown has it.
  std::optional<int> ColumnOf(const views::View* child) const;

  // Whether `child` is a pinned tab that collapsed pinned tabs hide. It takes
  // no room in its column.
  bool IsRowFolded(const views::View* child) const;

  // Where the next row of `column`, `child`, goes along y, after the room the
  // column's header, line and "New Tab" row take before it. Its x moves by
  // XOffset().
  int NextRowY(int column, const views::View* child);
  // How far `column` is put sideways: the column coming in during a switch
  // is a strip's width beside the one shown, and the slide moves both from
  // there by transforms. A row of a tab drag that the strip carries to
  // another workspace is not moved: it stays under the pointer.
  int XOffset(int column, const views::View* child = nullptr) const;
  // The row took `height`, its gap below included. A row of a tab drag that
  // the strip carries from another workspace takes none.
  void AddRow(int column, int height);

  // Adds the layouts of the headers, lines and "New Tab" rows to `layout` and
  // returns the height of the tallest column.
  int Finish(views::ProposedLayout& layout);

  // How far the headers and "New Tab" rows reach from the container's leading
  // edge. Without it a workspace with no tabs gives the container no width,
  // and the scroll view then keeps the contents' old height.
  int GetWidth() const { return x_ + width_; }

 private:
  struct Column;

  raw_ptr<WorkspaceStrip> strip_ = nullptr;
  int x_ = 0;
  int width_ = 0;
  // A workspace's header, none while there is one workspace.
  int header_height_ = 0;
  // Where a workspace's "New Tab" row is: over its tabs, under them, or
  // nowhere while the user hides it.
  enum class NewTabPlace { kTop, kBottom, kNone };
  NewTabPlace new_tab_ = NewTabPlace::kTop;
  std::vector<Column> columns_;
  // The row NextRowY() placed last takes no room, see AddRow().
  bool skip_room_ = false;
};

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_TABS_WORKSPACES_WORKSPACE_STRIP_H_
