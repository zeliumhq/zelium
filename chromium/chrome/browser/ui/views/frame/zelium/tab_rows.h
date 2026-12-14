// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_TAB_ROWS_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_TAB_ROWS_H_

class BrowserView;
class VerticalNewTabButton;

namespace gfx {
class Insets;
class RectF;
}  // namespace gfx

namespace views {
class Label;
class View;
}  // namespace views

// zelium: the rows of the vertical tab strip and the Essentials tiles measure
// as the style in the pref kTabRowStylePref says (tab_row_prefs.h):
// comfortable, Zen's measures, or compact, zelium's older ones. Every function
// here answers for the style in force. See docs/tab-rows.md for the values
// and where they come from.
namespace zelium {

// The height of a row's view, LayoutConstant::kVerticalTabHeight. The
// containers put 2 DIP between two rows.
int GetTabRowViewHeight();

// How much lower than its view a row's fill starts: a line in the comfortable
// style, none in the compact one.
int GetTabRowFillInsetTop();

// The fill of a row whose view has `bounds`: a line less at the top and the
// bottom in the comfortable style, at the bottom alone in the compact one.
gfx::RectF GetTabRowFillBounds(const gfx::RectF& bounds);

// The radius of a row's corners.
int GetTabRowCornerRadius();

// The room between a row's view and what is in it: where the favicon starts
// and how far the close button is from the trailing edge.
gfx::Insets GetTabRowContentsInsets();

// The gap between the favicon and the title.
int GetTabRowIconGap();

// Whether rows and tiles are filled flat, as Zen's: the depth pref
// (kTabDepthPref) is off. With depth, at either style, the active row is a
// card of the base colour with an edge and a shadow, the tiles Lumen's plates
// and wells (docs/essentials-behaviour.md), and the titles Chromium's tab
// colours.
bool UsesFlatTabRows();

// Whether the active row shows its close button without the pointer on it,
// as in the compact style.
bool ShowsCloseButtonOnActiveRow();

// The height and corner radius of the tiles of the expanded Essentials grid.
int GetEssentialTileExpandedHeight();
int GetEssentialTileExpandedCornerRadius();

// The corner radius of an expanded Essentials tile in `view`'s window:
// concentric with the corner of the sidebar's floating card, which has the
// page card's radius and follows the Corner Radius setting
// (GetFloatingSidebarCornerRadius()): the card's radius less the
// kSidebarEdgeInset the first tile keeps from the card's edges, down to
// square corners (the user, 2026-12-14). The same docked or floating, with
// Helium's rounded frame on or off, so the tiles keep their shape as the
// sidebar hides and comes back. No more than half the tile's height, which
// that passes only at the setting's largest values. The style's own radius,
// GetEssentialTileExpandedCornerRadius(), in a window without the sidebar
// surface and for a view in none (a dragged tab).
int GetEssentialTileExpandedCornerRadius(const views::View& view);

// The gap between two tiles, across and down: the room the strip's content
// keeps from its edges, kSidebarEdgeInset (sidebar_metrics.h), so the tiles
// are as far from each other as from the strip's edges.
int GetEssentialTileExpandedGap();

// Gives a row's title the style's font: the system's family at 13 DIP in the
// comfortable style, Chromium's label font in the compact one. Called when
// the row's layout is installed and when the style changes.
void StyleTabRowTitle(views::Label& title);

// Gives the "New Tab" row of the strip a tab row's height, corners, favicon
// place and font, and its colour: the text colour at 60% when flat, Helium's
// dim icon colour with depth. Called when the button is made and when the
// style or the depth pref changes.
void StyleNewTabRow(VerticalNewTabButton& button);

// Takes the style and the depth from the prefs of `browser_view`'s profile,
// now and whenever they change, and lays the window out again with them. Once per BrowserView,
// before its tab strip is made. The style in force is one for the whole
// browser, so a window of another profile takes a new style the next time it
// is laid out. Also repaints the window's Essentials tiles whenever their
// radius changes (GetEssentialTileExpandedCornerRadius(const views::View&)).
void WatchTabRowStyle(BrowserView& browser_view);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_TAB_ROWS_H_
