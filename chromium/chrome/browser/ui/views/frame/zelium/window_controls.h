// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_WINDOW_CONTROLS_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_WINDOW_CONTROLS_H_

#include <optional>

#include "build/build_config.h"
#include "chrome/browser/ui/views/frame/zelium/window_controls_bar_layout.h"

class BrowserView;
struct BrowserLayoutParams;

namespace gfx {
class Point;
class Rect;
}  // namespace gfx

namespace views {
class View;
}  // namespace views

namespace zelium {

// zelium: with the toolbar in the tab strip the window has no title bar row.
// Where minimize, maximize and close go depends on the side of the strip.
//
// When the strip is on the side of the window buttons, they are in the strip,
// always there, at the end of its first row at the window's edge: the
// toolbar's buttons in that row leave them their room. The button at the edge
// reaches the window's corner.
//
// Otherwise they are in a bar above the page that is closed most of the time.
// It opens when the pointer rests on the window's top edge above the page,
// and slides down over the page, which stays where it is, and closes shortly
// after the pointer leaves it. It lies over the page's column alone, between
// the strip and a side panel: the side panel's header with its close button
// stays as it is, and its top edge doesn't open the bar. The open bar is as
// tall as the toolbar's first row in the strip and has the buttons in its
// corner, which is the window's, or the column's beside a side panel; the
// rest of it moves the window as a title bar does. Over a page card the
// row takes in the room the card keeps from the window's edge, and below it
// the bar rounds the top of what shows of the card, so the page looks as it
// does under a toolbar.
//
// With the toolbar on top and the top bar hidden with the sidebar, the bar
// slides over the page (top_bar_over_page.h), and the buttons are zelium's,
// in the room the toolbar leaves at its end, where the frame's were; they
// slide with the toolbar, in its top container. The frame shows its own only
// while the top bar keeps its room.
//
// On macOS AppKit draws the buttons, in a title bar of its own over all views,
// and none are drawn here. The strip's first row and the bars leave them their
// room instead, and what is said of the buttons above holds for AppKit's, which
// the frame hides and shows (GetFrameButtonsOpacity()).
//
// None shows when the frame has no window buttons of its own: with the
// system title bar or in fullscreen; nor when the user turned them off
// (kWindowControlsPref).
//
// A strip that floats over the page is not the window's corner: a hidden
// sidebar (sidebar_hide.h) and the unpinned one of compact mode (zen mode,
// see docs/frameless.md). The buttons are then in the bar on either side,
// with the strip under the open bar. Zen mode's "Always show the top bar"
// kept the bar open above the page, moving it down; that went with zen mode,
// which zelium no longer turns on (docs/frameless.md), and no bar moves the
// page now.

// Whether the user wants window buttons: kWindowControlsPref. The frame's own
// buttons, with the toolbar on top, follow it too. True for null and for a
// window that is not a normal browser window, such as a popup.
bool AreWindowControlsShown(const BrowserView* browser_view);

// `enabled` turns the buttons on or off for `browser_view`; off also releases
// the event monitor, which mustn't outlive the window. On for a window that
// has them brings them in line with the side of the strip. Not to be called
// during a layout.
void UpdateWindowControls(BrowserView& browser_view, bool enabled);

// How the browser's layout places the view with the buttons; null when they
// are off. `page_area` is the page's column: the part of the browser view
// beside the tab strip and beside a side panel, as much of it as shows while
// it slides. `strip_bounds` is the strip's place.
std::optional<WindowControlsBarLayout> GetWindowControlsBarLayout(
    const views::View& browser_view,
    const gfx::Rect& page_area,
    const gfx::Rect& strip_bounds);

// How the top container's layout places the buttons on the top bar that
// slides over the page, see top_bar_over_page.h; null when they are not
// there. `toolbar` is the toolbar's place in `top_container` and `area` the
// part of it the toolbar is laid out in, both in the top container's layout
// coordinates.
std::optional<WindowControlsBarLayout> GetWindowControlsOnTopBarLayout(
    const views::View& top_container,
    const gfx::Rect& area,
    const gfx::Rect& toolbar);

// Moves a strip that floats over the page, with `padding` around it, from
// `strip_bounds` to below the open bar laid out at `controls`: level with the
// top of the page card that shows under the bar, see docs/compact-layout.md.
void PutStripUnderWindowControlsBar(const WindowControlsBarLayout& controls,
                                    int padding,
                                    gfx::Rect& strip_bounds);

// Moves the top of `params`, `top_container_params` and `contents_region`
// down by what the bar laid out at `controls` takes off the page area:
// nothing, as no bar stays open above the page (controls.height is 0).
void MoveBelowWindowControlsBar(const WindowControlsBarLayout& controls,
                                BrowserLayoutParams& params,
                                BrowserLayoutParams& top_container_params,
                                gfx::Rect& contents_region);

// The width the buttons take of the strip's first row, from the window's
// edge; 0 when they aren't in the strip.
int GetWindowControlsWidthInStrip(const BrowserView& browser_view);

// Whether `point`, in the coordinates of `browser_view`, is on a window
// button in the strip. The toolbar under it is empty there and would have
// the window moved.
bool IsOverWindowControlsInStrip(const BrowserView& browser_view,
                                 const gfx::Point& point);

// Whether `point`, in the coordinates of `browser_view`, is on the open bar,
// its buttons included.
bool IsOverWindowControlsBar(const BrowserView& browser_view,
                             const gfx::Point& point);

// Whether `point`, in the coordinates of `browser_view`, is on the open bar
// and not on a button: there the window is moved.
bool IsWindowControlsBarCaption(const BrowserView& browser_view,
                                const gfx::Point& point);

#if BUILDFLAG(IS_MAC)
// Whether the layout keeps the top row of the window clear of AppKit's
// buttons. Not with the toolbar in the strip, whose first row leaves them
// their room itself, nor while the user has them off.
bool FrameButtonsTakeRoom(const BrowserView& browser_view);

// The height of the title bar AppKit centers its buttons in, for them to be
// level with the toolbar's in the strip's first row. 0 with the toolbar on
// top, which has a height of its own.
int GetTitleBarHeightInStrip(const BrowserView& browser_view);

// How much of AppKit's buttons shows, from 0, where they must not take the
// pointer either, to 1: all with the toolbar on top or with them in a docked
// strip, else as far as the bar with them is open.
float GetFrameButtonsOpacity(const BrowserView& browser_view);

// Whether the toolbar has the window buttons in fullscreen. Otherwise AppKit
// brings them with the menu bar.
bool ShowsFrameButtonsInFullscreen(const BrowserView& browser_view);
#endif  // BUILDFLAG(IS_MAC)

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_WINDOW_CONTROLS_H_
