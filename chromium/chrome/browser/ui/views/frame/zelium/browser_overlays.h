// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_BROWSER_OVERLAYS_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_BROWSER_OVERLAYS_H_

class BrowserView;

namespace views {
class View;
class Widget;
}  // namespace views

namespace zelium {

// Centralized Z-order management for overlays that are direct children of
// BrowserView. Views tag themselves with SetBrowserOverlayRole() and call
// RestackBrowserOverlays() whenever an overlay is added, shown, hidden, or
// changes mode — no feature reorders BrowserView's children directly.
//
// Canonical bottom-to-top child order in BrowserView:
//   1. top_container_ (at top_container_insertion_index_, when !top_bar_hidden)
//   2. kWindowControlsOverPage (directly below vertical_tab_strip_region_view_,
//      so a floating sidebar card always paints cleanly over the controls bar)
//   3. vertical_tab_strip_region_view_ (left in place)
//   4. kWindowControlsInStrip (directly above vertical_tab_strip_region_view_,
//      still below organizer_tray_, top bar overlay, powerbar, and find bar)
//   5. organizer_tray_ (left in place)
//   6. top_container_ (when top_bar_hidden, sliding over page)
//   7. kTopBarCardTops (directly above top_container_ when top_bar_hidden)
//   8. kPowerbar (directly below find_bar_host_view_, above all other overlays)
//   9. find_bar_host_view_ (Chromium's anchor)
//  10. kTabCyclePreview (last, over everything while Ctrl+Tab is held)
enum class BrowserOverlayRole {
  kNone = 0,
  kWindowControlsOverPage,
  kWindowControlsInStrip,
  kTopBarCardTops,
  kPowerbar,
  kTabCyclePreview,
};

// Tags `view` with its BrowserView overlay stacking role.
// Defined in browser_view_parts.cc.
void SetBrowserOverlayRole(views::View& view, BrowserOverlayRole role);
BrowserOverlayRole GetBrowserOverlayRole(const views::View& view);

// Enforces the canonical Z-order of all BrowserView overlay children and
// DCHECKs the ordering invariants. Idempotent and cheap to call on any state
// transition. Defined in browser_view_parts.cc (friend of BrowserView).
void RestackBrowserOverlays(BrowserView& browser_view);

// Whether the pointer is currently over `root` or any widget it owns (bubbles,
// menus), distinguishing a true window exit from moving into a child aura
// window such as WebContents. Defined in browser_view_parts.cc.
bool IsPointerOverWidgetOrOwned(const views::Widget& root);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_BROWSER_OVERLAYS_H_
