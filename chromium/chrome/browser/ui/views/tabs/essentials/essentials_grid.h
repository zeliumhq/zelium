// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_TABS_ESSENTIALS_ESSENTIALS_GRID_H_
#define CHROME_BROWSER_UI_VIEWS_TABS_ESSENTIALS_ESSENTIALS_GRID_H_

#include <utility>
#include <vector>

#include "base/containers/span.h"
#include "chrome/browser/ui/tabs/vertical_tab_strip_state_controller.h"

class PinnedTabContainerView;
class TabDragHandler;

namespace gfx {
class Rect;
}  // namespace gfx

namespace views {
class SizeBounds;
class View;
}  // namespace views

// The Essentials grid: Helium's pinned tab container in the vertical tab
// strip, laid out and painted as in docs/essentials-behaviour.md, "Layout".
namespace zelium {

// A row holds as many tiles of this width as fit, at least 3 and at most 5.
inline constexpr int kEssentialTileMinWidth = 48;
inline constexpr int kEssentialsMinColumns = 3;
inline constexpr int kEssentialsMaxColumns = 5;

// Narrower rows than three tiles of this width only occur while the strip
// animates between its widths; they get fewer columns instead.
inline constexpr int kEssentialTileSqueezedWidth = 24;

// The icon-only strip keeps Helium's single column of square pins and its
// spacing.
inline constexpr int kEssentialsCollapsedGap = 2;

// Space around the tiles, which holds the full grid's outline and, in the
// icon-only strip, the separator from the tabs. The tab strip moves the grid
// into its side padding by as much, so tiles line up with the tab rows.
inline constexpr int kEssentialsGridInset = 6;

// Whether `container`, the vertical pinned container, is a grid with tiles
// in it, and so has that space around them.
bool HasEssentialsTiles(const views::View* container);

// Returns the padding the tab strip leaves below `container`, the vertical
// pinned container, where Helium leaves `helium_padding`. Below the tiles of
// an expanded grid it is what the grid's own inset leaves of the gap between
// tiles, so the first row's fill is as far from the tiles as they are from
// each other.
int GetEssentialsBottomPadding(const views::View* container,
                               bool collapsed,
                               int helium_padding);

// Returns the most tiles a row `row_width` DIP wide holds:
// clamp(floor((row_width + gap) / (48 + gap)), 3, 5). Rows too narrow for
// three squeezed tiles hold fewer, but at least one.
int GetEssentialsMaxColumns(int row_width);

// Returns the columns of a balanced grid with at most `max_columns` columns,
// for items that take `item_slots` cells each (a split takes two):
// rows = ceil(cells / max_columns), columns = ceil(cells / rows), so no row
// has two or more empty cells. Splits don't break across rows, so the columns
// widen, up to `max_columns`, until the items fit on those rows.
int GetEssentialsColumns(base::span<const int> item_slots, int max_columns);

// Returns the rows that items taking `item_slots` cells each fill in reading
// order, `columns` cells per row. An item that doesn't fit on a row starts the
// next one; an item wider than a row takes a row of its own.
int GetEssentialsRows(base::span<const int> item_slots, int columns);

// Returns the height of `rows` rows of expanded tiles.
int GetEssentialsGridHeight(int rows);

// Returns the space between tiles of the expanded strip, across and down.
// The tiles' height, corners and gap come from the tab row style
// (frame/zelium/tab_rows.h).
int GetEssentialsExpandedGap();

// Returns the space between tiles in the tab strip `collapse_state`.
int GetEssentialsGridGap(tabs::VerticalTabStripCollapseState collapse_state);

// Returns the minimum height of the vertical pinned container `host` in the
// tab strip `collapse_state`, which Helium computes as `helium_min_height`.
// The expanded grid never scrolls: its minimum is all of its rows at the width
// it has.
int GetEssentialsGridMinimumHeight(
    const views::View& host,
    tabs::VerticalTabStripCollapseState collapse_state,
    int helium_min_height);

// Turns the vertical pinned container `container` into the Essentials grid:
// spacing instead of Helium's outline, the drop slot, the full grid's outline
// and the separator of the icon-only strip.
void InstallEssentialsGrid(PinnedTabContainerView& container);

// Records what the layout of `container` for `size_bounds` found: the tab
// strip `collapse_state`, and the cells `drop_slots` that its dragged tiles
// will land in. Layouts for another width than the container's are size
// queries and are ignored.
void OnEssentialsGridLaidOut(const PinnedTabContainerView& container,
                             const views::SizeBounds& size_bounds,
                             tabs::VerticalTabStripCollapseState collapse_state,
                             std::vector<gfx::Rect> drop_slots);

// Whether the tabs dragged by `drag_handler` would give its window more than
// `kMaxEssentials` tiles (see `zelium::WouldExceedEssentialsLimit`).
// Reordering Essentials, and moving one out and back in, is always allowed,
// also above the limit.
bool WouldOverfillEssentials(TabDragHandler& drag_handler);

// Returns whether a tab drag over the pinned container `container` (null
// without one), at a point that `over_container` says is over it, goes into
// it. A full grid refuses the drag and draws its outline until the drag leaves
// it or ends; the tabs stay in the tab list.
bool AcceptEssentialsDrag(PinnedTabContainerView* container,
                          TabDragHandler& drag_handler,
                          bool over_container);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_TABS_ESSENTIALS_ESSENTIALS_GRID_H_
