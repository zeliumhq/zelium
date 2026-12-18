// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_SIDEBAR_SURFACE_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_SIDEBAR_SURFACE_H_

#include <optional>
#include <vector>

#include "base/containers/span.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_metrics.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_row_state.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/color/color_id.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/rect.h"

class BrowserView;
class MultiContentsView;

namespace gfx {
class Canvas;
class RectF;
class RoundedCornersF;
class RRectF;
}  // namespace gfx

namespace ui {
class ColorProvider;
}  // namespace ui

namespace views {
struct ProposedLayout;
class View;
}  // namespace views

namespace zelium {

// zelium: a normal browser window with a vertical tab strip, docked or
// floating over the page, paints its chrome as one tinted surface
// (kColorZeliumSidebar):
// the strip, the toolbar in it or above it, the bookmarks bar, a side panel's
// frame and the room around the page. ThemedBackground paints that colour in
// place of the theme's toolbar and frame, so a theme's images don't show on
// the surface.
// The active tab, the active Essentials tile and the address field are cards
// on the surface, and the page is a card too: inset from the window's edges,
// with rounder corners and a shadow, when Helium's rounded frame is on. The
// tab strip in the toolbar and the horizontal layouts keep Helium's look.

// The page card's distance from the window's edges, and, with the strip's own
// padding, from the content of a docked strip beside it
// (UpdatePageInsetsBesideStrip()): the room a rounded frame shows around the
// page. 1 DIP less than the sidebar's edge inset (sidebar_metrics.h), which
// keeps the strip's content from the window's edge: the user asked for a
// thinner frame on 2026-12-17 ("давай, в принципе, сделаем этот бордер
// меньше на 1 пиксель, который rounded frame"). Its corner radius follows
// the window's (GetPageCardRadius()).
inline constexpr int kPageCardInset = kSidebarEdgeInset - 1;

// kPageCardInset, for Chromium's files: a new value then rebuilds this
// feature's files alone, see hooks/common_hooks.h.
int GetPageCardInset();

// `insets`, which MultiContentsView keeps around the page or the panes of a
// split, as the page card keeps them on the sidebar surface: kPageCardInset
// where Helium has its kSplitViewContentInset. Scaled, so insets the layout
// animates still move smoothly. Unchanged without the surface.
gfx::Insets GetPageCardInsets(const BrowserView* browser_view,
                              const gfx::Insets& insets);

// What GetPageCardInsets() makes of `insets`, the room MultiContentsView
// keeps around the panes of a split. Without `top_chrome_attached` the panes
// keep kSplitViewContentInset above them where Helium leaves no room outside
// zen mode, as it counts on the toolbar there, which may be in the strip.
gfx::Insets GetSplitPaneInsets(const BrowserView* browser_view,
                               const gfx::Insets& insets,
                               bool top_chrome_attached);

// Repaints `background`, the view of `contents` that paints the shadows of
// the page card and of the panes of a split, when `layout` moves one of
// them. Does nothing without the surface.
void RepaintPageShadowsForLayout(const BrowserView* browser_view,
                                 const MultiContentsView& contents,
                                 views::View* background,
                                 const views::ProposedLayout& layout);

// The radius of the page card's corners in the window of `browser_view`:
// concentric with the window's corners as the Corner Radius setting says the
// desktop rounds them, down to square ones, in every state of the window, see
// window_corners.h. All four corners have it, also those beside the strip.
int GetPageCardRadius(const BrowserView* browser_view);

// Works out whether `page`, a ContentsContainerView that is `rounded`, is a
// page card of the sidebar surface, keeps the card's radius on it and
// returns whether that changed. GetPageCardRadiusOf() gives it, -1 while
// `page` is no card, since a card at a Corner Radius of 8 or less has 0. The
// card's shadow is painted with the same radius.
bool UpdatePageCardRadius(views::View& page,
                          const BrowserView* browser_view,
                          bool rounded);
int GetPageCardRadiusOf(const views::View& page);

// The radius of the sidebar's card while it floats over the page, hidden or
// in compact mode: the page card's, which is concentric with the window's
// corner as the setting says, as the card is as far from the window's edges.
// The two cards meet corner to corner under a bar, so neither may be rounder:
// the other one's corner would show beside it. What sits in the card's
// corners is concentric with it (GetEssentialTileExpandedCornerRadius(),
// GetCornersInStrip()). See docs/tab-rows.md.
int GetFloatingSidebarCornerRadius(const BrowserView* browser_view);

// The radius to ask for a shape `gap` inside a card whose corners have
// `outer_radius`, so the gap between the two is as wide around the corner as
// along the edges. In the Round style that is `outer_radius - gap`. A
// squircle's corner is no offset of another squircle, so the inner one is the
// squircle that crosses the diagonal `gap` from the outer one, about
// `outer_radius - 0.87 * gap`: the gap stays within 2% of `gap` along the
// whole corner. An inner corner under views::SquircleRect::kMinRadius is
// drawn as a circle and gets the circle that crosses the diagonal there, at
// most a whole DIP under kMinRadius.
float GetConcentricRadius(float outer_radius, float gap);

// The corners of a shape at `bounds`, in `view`'s coordinates, in the
// vertical tab strip: all of `radius`, except where the strip floats as a
// card and the shape sits in one of the card's corners. That corner of the
// shape is concentric with the card's (GetConcentricRadius() for the
// shape's distance from the card's edges), so the gap between the two is as
// wide around the corner as along the edges, but never less than `radius`. An
// expanded Essentials tile's own radius is already the concentric one for
// its place 8 DIP into the card's corner, so this only ever rounds the
// smaller tiles of the icon-only strip, and a tile further from the card's
// edges than that keeps its own. A sidebar put back from its card has the
// card's corners as far as it still looks like it (GetSidebarCardLook()).
// See docs/tab-rows.md.
gfx::RoundedCornersF GetCornersInStrip(const views::View& view,
                                       const gfx::RectF& bounds,
                                       float radius);

// Repaints everything in `region`, the vertical tab strip's region view,
// after its card took another radius or it started or stopped floating:
// what sits in the card's corners follows those (GetCornersInStrip()).
void RepaintCornersInStrip(views::View& region);

// Whether the window of `browser_view`, or the one `view` is in, has the
// surface. False for views outside a browser window, such as dragged tabs.
bool UsesSidebarSurface(const BrowserView* browser_view);
bool UsesSidebarSurface(const views::View& view);

// The room the page card, or a pane of a split, keeps from the vertical tab
// strip beside it: with the strip's own padding it makes kPageCardInset, the
// distance to the window's other edges. 0 without the surface and for a side
// the strip is not on; a side panel that opens on the strip's side, between
// the strip and the page, takes the room away as it comes in.
//
// The browser's layout knows what is beside the page and sets the room for
// both sides on each pass; MultiContentsView, which is laid out again when it
// changed, reads it as insets with the leading side on the left.
//
// `strip_leading` and `strip_trailing` say how far the strip is attached on
// that side, from 0, not at all, to 1, docked: a docked sidebar that slides
// out or in as it is hidden or put back is attached as far as the page makes
// room for it (GetSidebarDockMotion()). The page is as far from the strip as
// the page card is from the window's edge where no strip is attached
// (GetPageCardInsets(), which MultiContentsView keeps there itself) at the
// start, and the room above when docked, so the page moves on smoothly as the
// strip comes and goes, and keeps where it is when it stops being attached.
// It also notes whether the page keeps that room at all, a card in a rounded
// frame or a split, and lays the strip out again when that changes
// (GetStripRoomAtPageSide()).
void UpdatePageInsetsBesideStrip(MultiContentsView& contents,
                                 double strip_leading,
                                 double strip_trailing,
                                 bool side_panel_leading,
                                 double side_panel_reveal);
gfx::Insets GetPageInsetsBesideStrip(const MultiContentsView& contents);

// The room the vertical tab strip `view` is in keeps between its content and
// the window's edge beside it, on top of the strip's own padding, so the
// content is kSidebarEdgeInset from that edge. 0 without the surface.
int GetStripRoomAtWindowEdge(const views::View& view);

// The same room on the strip's other side, towards the page. As much for a
// strip that floats, a card with nothing of the window beside it, and for a
// docked one beside a page with no card's room of its own (no rounded frame
// and no split): the content is as far from either edge. 0 for a docked one
// beside a page card, which keeps that room from the strip itself
// (UpdatePageInsetsBesideStrip()). A sidebar put back from its card goes
// from the one to the other as it docks (GetSidebarCardLook()).
int GetStripRoomAtPageSide(const views::View& view);

// Recomputes that after the tab strip mode may have changed, and
// repaints what depends on it. Returns whether it changed.
bool UpdateSidebarSurface(BrowserView& browser_view);

// The colour under a row's contents, for what blends into it. Opaque.
SkColor GetSidebarRowBackgroundColor(const ui::ColorProvider& color_provider,
                                     SidebarRowState state,
                                     double hover);

// Fills `bounds`: the active tab's fill when active, a wash when selected or
// under the pointer (`hover` in [0, 1]), nothing otherwise, opaque over the
// surface. Flat without the depth effect (tab_rows.h). With it the active
// fill is a card with a highlight along the top of a dark one, and a hairline
// and a shadow a line below `bounds` around a light one. Its corners are
// squircles or circles as the corner style says (views::SquircleRect).
// `on_glass` when what is under the fill is frosted glass and not the opaque
// surface (IsOnFrostedGlass(), glass_material.h): the wash is then left as
// translucent as it is, so the glass shows through it, as Arc's rows do, and
// the depth effect's active card is a pane of glass of its own.
void PaintSidebarCard(gfx::Canvas* canvas,
                      const gfx::RectF& bounds,
                      float radius,
                      const ui::ColorProvider& color_provider,
                      SidebarRowState state,
                      double hover,
                      bool on_glass);
// The same for a shape whose corners may differ, such as a tile in a corner
// of the floating card (GetCornersInStrip()).
void PaintSidebarCard(gfx::Canvas* canvas,
                      const gfx::RRectF& shape,
                      const ui::ColorProvider& color_provider,
                      SidebarRowState state,
                      double hover,
                      bool on_glass);

// The same for a row of the strip, whose fill is a line shorter than its
// view at the top and at the bottom (tab_rows.h).
void PaintSidebarRow(gfx::Canvas* canvas,
                     const gfx::RectF& bounds,
                     float radius,
                     const ui::ColorProvider& color_provider,
                     SidebarRowState state,
                     double hover,
                     bool on_glass);

// The colour of a row's title and icons over `background`: the text colour
// on the active row, and at 85% on the others, as in Zen. With the depth
// effect, Chromium's tab colours.
SkColor GetSidebarRowTextColor(const ui::ColorProvider& color_provider,
                               SidebarRowState state,
                               SkColor background);

// Paints the shadow of the page card at `page`, with corners of `radius`,
// onto the surface.
void PaintPageShadow(gfx::Canvas* canvas,
                     const gfx::RectF& page,
                     float radius,
                     const ui::ColorProvider& color_provider);

// Paints the shadow of the page card, or of both panes of a split, onto
// `background`, the view of a MultiContentsView that is behind its pages,
// when the window of `browser_view` has the surface.
void PaintPageShadows(gfx::Canvas& canvas,
                      const views::View& background,
                      const BrowserView* browser_view);

// How far beyond the page card its shadow shows (PaintPageShadow(): 2 DIP
// down with a blur of 10).
inline constexpr int kPageShadowReach = 8;

// A page card, or a pane of a split, under a bar that slides over the page:
// its sides, the bar's lower edge, which is where the card's top shows, its
// radius, the room its outline keeps around the page in it and that page's
// radius, and the colour of its outline. In the coordinates of the canvas
// the bar paints on.
struct PageCardTop {
  float left = 0;
  float right = 0;
  float top = 0;
  float radius = 0;
  float page_inset = 0;
  float page_radius = 0;
  ui::ColorId outline_color = 0;
};

// Paints the tops of `cards` below a bar that lies over them, as a card's top
// looks under a toolbar: the surface in its corners and around it, its shadow
// and its outline, all of which the bar cut off higher up, where the card's
// own top is. The pages in the cards are left as they are. Paints within
// `area`, where the cards' shadows are, from kPageShadowReach above a card's
// top to that much below its corners, and as far to its sides.
void PaintPageCardTops(gfx::Canvas& canvas,
                       base::span<const PageCardTop> cards,
                       const gfx::RectF& area,
                       const ui::ColorProvider& color_provider);

// The cards the page is in on the surface, the page's or the two of a split,
// each with its own top, and the part of the browser view their shadows are
// in, in the browser view's coordinates.
struct PageCards {
  std::vector<PageCardTop> cards;
  gfx::Rect area;

  int GetRadius() const;
};

// The page's cards on the surface of `browser_view`, for a bar that slides
// over the page to round their tops under it; none for a page without its
// rounded frame. What ContentsContainerView gives them: its border is the
// room the outline keeps around the page, and the page's corners are that
// much less round, but in a split, where the room is wider, only by the
// outline (ContentsContainerView::UpdateBorderRoundedCorners()). The
// outline's colours are those of UpdateBorderAndOverlay(), without the one
// of a pane a tab is being dragged to.
std::optional<PageCards> FindPageCards(BrowserView& browser_view);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_SIDEBAR_SURFACE_H_
