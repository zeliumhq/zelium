// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_SIDEBAR_TOOLBAR_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_SIDEBAR_TOOLBAR_H_

#include <memory>
#include <optional>

#include "chrome/browser/ui/views/frame/zelium/sidebar_metrics.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/views/controls/menu/menu_types.h"

class BrowserView;
class PinnedActionToolbarButton;
class PinnedToolbarActionsContainer;
class ToolbarView;
class VerticalTabStripRegionView;

namespace gfx {
class Point;
class Rect;
}  // namespace gfx

namespace views {
struct ProposedLayout;
class View;
}  // namespace views

namespace zelium {

// zelium: in a normal browser window with a vertical tab strip, the toolbar
// leaves the top of the window and spans the whole strip instead. Its
// first row holds the app menu, the sidebar toggle and the profile at the
// window's edge and back, forward and reload at its other end, the address
// field sits below them, and the extensions and the workspaces' dots and plus
// go to the strip's foot. The page then takes the window's full height; for
// the window buttons see window_controls.h. The buttons are in six zones, two
// in the first row, three in the foot (its start, its middle and its end) and
// one in the row above it, empty by default, and the user drags them from one
// to another, see
// docs/toolbar-zones.md. The toolbar keeps all its views, so everything that
// finds the omnibox or anchors a bubble to a toolbar button keeps working;
// only where they are placed changes. Other window types keep the toolbar on
// top, and so does a window whose user asked for a bar there
// (toolbar_place.h). In a hidden sidebar (sidebar_hide.h) and in zen mode
// ("Compact mode") the toolbar comes and goes with the strip, see
// docs/sidebar-hide.md and docs/frameless.md.

// The metrics of the toolbar in the strip are those of sidebar_metrics.h,
// which the workspaces' foot of their own (workspace_switcher.h) and the bars
// with the window buttons share. Its first row, with the app menu, the
// sidebar toggle, back, forward and reload, and its foot at the strip's
// bottom edge are bars of GetBarHeight(), as the toolbar on top and the bar
// with the window buttons are, in the strip beside the first row or over the
// page: their buttons are kBarVerticalPadding from the strip's top and bottom
// edges, from the address field below the first row, and from the window's
// top edge in the bar over the page, and the outermost ones kSidebarEdgeInset
// from the strip's sides. kSidebarAddressGap is the gap below the address
// field, part of the toolbar's top inset, into which what comes below may go
// with room of its own, as the Essentials grid does around its tiles. Until
// 2026-12-13 the first row was 44 DIP and the foot 36, 4 above the strip's
// bottom edge, for 8 DIP above and below the 28 DIP buttons as at the sides;
// since then the top row is 2 DIP less and the foot keeps the same, as
// worked out with a pixel grid over a screenshot.

// Whether `toolbar` (the browser's ToolbarView) lives in the tab strip.
bool IsToolbarInSidebar(const views::View* toolbar);
bool IsToolbarInSidebar(const BrowserView* browser_view);

// Whether the toolbar of `browser_view` is in the strip and neither the top
// container, which then holds the bookmarks bar at most, nor an infobar shows
// above the page; or the top bar slides over the page (top_bar_over_page.h)
// and no infobar shows.
bool IsNothingAbovePage(BrowserView& browser_view);

// Whether the user is dragging one of the buttons of the toolbar in the
// strip, which the strip then keeps in compact mode.
bool IsToolbarItemDragged(const BrowserView& browser_view);

// Moves the toolbar between the top container and `region` as the window's
// state asks for, and brings the window buttons in line with where the strip
// is. Cheap when nothing changes; call it whenever the tab strip's mode or
// side, zen mode, whether the sidebar is hidden or the window type may have
// changed.
void UpdateSidebarToolbar(BrowserView& browser_view,
                          VerticalTabStripRegionView* region);

// BrowserView's destructor, before any of its views is deleted: the toolbar's
// items leave the strip's zones for their places among the toolbar's
// children and in Chromium's container of the pinned buttons, as when the
// toolbar moves to the top, and the toolbar is no longer the strip's. It
// stays in the strip, which it is deleted with: Chromium's views then go as
// Chromium's do, the pinned buttons with the container that lists them. That
// takes laying out the views around them, which needs the toolbar whole; the
// zones' destructors are too late for it (sidebar_toolbar_zones.h).
void TearDownSidebarToolbar(BrowserView& browser_view);

// The toolbar child of `region`, if the toolbar is in it.
views::View* FindSidebarToolbar(const views::View& region);

// The height the toolbar takes at the top (the two rows and the gap below
// them) and at the foot of the strip.
gfx::Insets GetSidebarToolbarInsets(const views::View& toolbar);

// Whether `point`, in the coordinates of `region`, is on an empty part of the
// rows of the toolbar in it, which moves the window. Null when the strip has
// no toolbar or the point is not on it. The room the strip keeps at the
// window's edge counts as the toolbar's edge.
std::optional<bool> IsSidebarToolbarCaption(const views::View& region,
                                            const gfx::Point& point);

// The strip's part of its layout that depends on the toolbar, the
// workspaces' foot and the sidebar surface. Takes from `available`, the room
// of the tabs in `region`, what the strip keeps at the window's edge and, for
// a card that floats, towards the page, and returns those insets. A toolbar
// in the strip is added to `layout` across that room, and the tabs go between
// its top rows and its foot. Without one, the workspaces' foot of their own
// (FindWorkspaceFoot()), while it shows, is added across that room at the
// strip's bottom, where the toolbar's foot would be, and the tabs end above
// it. This is the one place that places a foot in the strip: a bar of
// GetBarHeight() at the strip's bottom edge, whose buttons are
// kBarVerticalPadding from that edge and the outermost ones kSidebarEdgeInset
// from the strip's sides, whichever foot it is, in any density, docked or
// floating. Above the foot, or at the bottom of the tabs' room without one,
// goes the media player (PlaceSidebarMediaPlayer(), media_player.h), and the
// tabs end above its card. `pinned_tabs` is the strip's pinned
// container, which may be an Essentials grid with room of its own around its
// tiles.
gfx::Insets LayOutStripAroundToolbar(const views::View& region,
                                     bool right_aligned,
                                     const views::View* pinned_tabs,
                                     views::ProposedLayout& layout,
                                     gfx::Rect& available);

// The height the strip's foot keeps at the bottom of `region`, the
// toolbar's or the workspaces' own, as LayOutStripAroundToolbar() lays it
// out, with the media player's card above it while it shows; 0 with neither.
// The tabs end, and are dragged, down to there.
int GetSidebarFootReservedHeight(const views::View& region);

// The interior margin of the toolbar that has `view`, for ToolbarView's
// layout and the Fitts' law margins of its buttons at the window's edges
// (ToolbarButton::SetLeadingMargin(), AppMenuButton's trailing one), which
// have to be as wide as it for a button to reach the edge. The toolbar on top
// beside the sidebar surface has kSidebarEdgeInset at its ends, as the
// sidebar's rows have, and kTopBarVerticalPadding above and below: 2 DIP less
// tall than GetBarHeight(). Helium's TOOLBAR_INTERIOR_MARGIN otherwise: its toolbar with
// horizontal tabs, a window without the surface, and outside a browser
// window's toolbar. The toolbar in the strip lays itself out
// (PrepareSidebarToolbarLayout()) and gets Helium's margin here too.
gfx::Insets GetToolbarInteriorMargin(const views::View& view);

// kCenteredAddressBarPref, for ToolbarView, which keeps the field in the
// middle of the window while it is set (toolbar_place.h).
const char* GetCenteredAddressBarPref();

// ToolbarView's layout hooks. Before the flex layout runs: moves the buttons
// the toolbar has got into their zones, leaves the flex layout nothing to
// place and returns the interior margin to use. After it: places the address
// field and the zones. Both do nothing while the toolbar is on top.
gfx::Insets PrepareSidebarToolbarLayout(ToolbarView& toolbar,
                                        const gfx::Insets& interior_margin);
void LayoutSidebarToolbar(ToolbarView& toolbar);

// Whether the layout that places `button`, a button of the toolbar, lets it
// show: the toolbar's, or in the strip that of the zone that has it. A
// button may hide itself, and a layout may hide it for lack of room.
bool CanToolbarButtonBeVisible(const views::View& button);

// Chromium's pinned toolbar buttons (PinnedToolbarActionsContainer, History
// and Downloads among them) are items of the zones of their own in the strip,
// out of the container. These two are the one way back from there: from a
// zone, from a drag (ItemDragger) or a motion (ZoneMotion) under way, and
// from everything the strip set on the button, its flex rule, its transform,
// its layer's clip and its ignoring by the layout; a button a zone's layout
// hid for lack of room shows again, one that hid itself stays hidden. Both
// may be called for a button that no zone has, which they leave where it is.
//
// ReturnToolbarButtonToActionsContainer() then puts `button` back into
// `actions`, the container it belongs to: the strip gives the pinned buttons
// back as the toolbar leaves it, as a window closes, and as an action that
// is unpinned stays popped out in the container, as that of an open side
// panel.
void ReturnToolbarButtonToActionsContainer(
    PinnedToolbarActionsContainer& actions,
    PinnedActionToolbarButton& button);
// ReleaseToolbarButtonFromStrip() leaves `button` where it is and returns
// its parent, for the container to take it out of and delete or keep: not
// back into the container first, whose layout would animate a view that is
// gone by its next frame.
views::View* ReleaseToolbarButtonFromStrip(PinnedActionToolbarButton& button);

// And the ways in. As the toolbar moves into the strip, the zones take the
// pinned buttons the container has then, in one go (AdoptItems()). These two
// are for the buttons the user pins while it is in the strip, which go
// straight to their zones: the container's animating layout never has a
// button the strip would take out of it on its next layout. Where a button
// goes is in docs/toolbar-zones.md.
//
// AddPinnedToolbarButton() adds `button`, which `actions` made for an action
// the user pinned, and returns it for the container's list: to `actions`, as
// Chromium does, while the toolbar is on top, and to its zone in the strip.
PinnedActionToolbarButton* AddPinnedToolbarButton(
    PinnedToolbarActionsContainer& actions,
    std::unique_ptr<PinnedActionToolbarButton> button);
// PinPoppedOutToolbarButton() moves `button`, which showed for a while in
// `actions` (popped out, as that of an open side panel) and whose action the
// user pinned, from there into its zone, once the container lists it as
// pinned. Nothing while the toolbar is on top, where it stays in the
// container.
void PinPoppedOutToolbarButton(PinnedToolbarActionsContainer& actions,
                               PinnedActionToolbarButton& button);

// The view the bubbles of `button`, one of Chromium's pinned buttons, are
// anchored to while the toolbar is in the strip and the button doesn't show
// there, as when its zone hid it for lack of room. Chromium anchors them to
// its overflow button then, which the strip has hidden, and otherwise to the
// button, which has no bounds to point at. Its zone, while that shows the
// rest of its items; otherwise the app menu. Null when the toolbar is on top,
// when the button shows, and when nothing of the strip does.
views::View* GetHiddenToolbarButtonAnchor(views::View* button);

// The side the menu of `button` opens to: `anchor` unless the button is in a
// toolbar in the strip. Chromium opens the app menu leftwards, which suits
// the end of a top toolbar. From the window's edge in a strip on the left
// that is out of the window, so there the menu opens over the page:
// rightwards from a strip on the left, leftwards from one on the right.
views::MenuAnchorPosition GetSidebarToolbarMenuAnchor(
    const views::View& button,
    views::MenuAnchorPosition anchor);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_SIDEBAR_TOOLBAR_H_
