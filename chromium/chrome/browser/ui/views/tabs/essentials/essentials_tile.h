// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_TABS_ESSENTIALS_ESSENTIALS_TILE_H_
#define CHROME_BROWSER_UI_VIEWS_TABS_ESSENTIALS_ESSENTIALS_TILE_H_

#include <optional>
#include <string_view>

class SplitTabView;
class TabIcon;
class TabView;

namespace gfx {
class Canvas;
}  // namespace gfx

namespace ui {
class KeyEvent;
}  // namespace ui

namespace views {
struct ProposedLayout;
class View;
}  // namespace views

// Essentials tiles: the pinned TabViews of the vertical tab strip, drawn as in
// docs/essentials-behaviour.md, "Tile states". The fill is Zen's, flat, the
// same for every tile but the active one, which is tinted by its favicon
// (docs/tab-rows.md). With the depth effect the tiles are Lumen's wells and
// plates. The favicon is dimmed while hibernated, attention
// is a dot in the top corner and media a glyph under the favicon. The
// icon-only strip keeps Helium's square pins and their indicators.
namespace zelium {

// Returns the height of a pinned row of the vertical tab strip.
int GetEssentialTileHeight(bool collapsed);

// Returns the corner radius of the vertical tab `tab_view` if it is a tile of
// the expanded grid, which is rounder than a tab row.
std::optional<int> GetEssentialTileCornerRadius(const views::View& tab_view);

// How much rounder than LayoutConstant::kVerticalTabCornerRadius, the radius
// of Helium's tabs, that makes the corners of `tab_view`. 0 for anything but
// a tile of the expanded grid.
int GetEssentialTileRadiusDelta(const views::View& tab_view);

// Brings the tile `tab_view`, with favicon `icon`, up to date. Called when its
// tab data, its colors (hover, activation, theme) or the tab strip's collapse
// state change.
void UpdateEssentialTile(TabView& tab_view, TabIcon& icon, bool collapsed);

// Adjusts `layout` of `tab_view` for a tile of the expanded grid: the favicon
// stays, centered, where Helium shows the alert indicator instead, and moves
// up over the alert glyph.
void LayOutEssentialTile(const TabView& tab_view,
                         bool collapsed,
                         views::ProposedLayout& layout);

// Paints the fill of tile `tab_view`, and the plate behind a dark favicon.
// Returns false for an ordinary tab, which paints its own background.
bool PaintEssentialTile(TabView& tab_view, gfx::Canvas* canvas);

// Paints the attention dot and the alert glyph over tile `tab_view`.
void PaintEssentialTileBadges(TabView& tab_view, gfx::Canvas* canvas);

// Paints the one fill that the tiles of the split `split_view` share. Returns
// false if they aren't Essentials.
bool PaintEssentialSplitTile(SplitTabView& split_view, gfx::Canvas* canvas);

// Handles Up and Down on tile `tab_view`, which move the focus to the tile
// above or below. Left and Right already move through the grid in reading
// order.
bool HandleEssentialTileKey(TabView& tab_view, const ui::KeyEvent& event);

// Whether `title` starts with an unread count followed by a space: "(n) " or
// "(n+) ", n being digits with consistent thousands separators and not zero.
bool TitleHasUnreadCount(std::u16string_view title);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_TABS_ESSENTIALS_ESSENTIALS_TILE_H_
