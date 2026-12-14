// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_SIDEBAR_HIDE_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_SIDEBAR_HIDE_H_

class BrowserView;
class BrowserWindowInterface;

namespace gfx {
class Rect;
}  // namespace gfx

// zelium: the vertical tab strip has no collapsed form. Ctrl+S, the sidebar
// button and whatever else collapsed it hide the sidebar, and the page takes
// its room. A hidden sidebar floats over the page as the unpinned sidebar of
// Helium's zen mode did, and what showed and hid that one in BrowserView
// drives it: it comes at the strip's edge of the window, for the focus in the
// address field and for a bubble of the toolbar, when the toolbar is in the
// strip. The top chrome stays as it is, unless the user asked for it to hide
// too (kHideTopBarPref). It is "Compact mode" in the settings, and zen mode
// is never on. See docs/sidebar-hide.md and docs/frameless.md.
namespace zelium {

// A boolean pref: the user hid the sidebar. It holds for every window of the
// profile.
inline constexpr char kSidebarHiddenPref[] = "zelium.sidebar_hidden";

// A boolean pref: while the sidebar is hidden, the bar across the top of the
// window hides too and comes at the window's top edge, as the sidebar comes
// at its side edge. The bar is the toolbar on top (toolbar_place.h); the
// layout with the toolbar in the strip has none, and the pref does nothing
// there. "Hide the top bar too" in the settings. See docs/frameless.md.
inline constexpr char kHideTopBarPref[] = "zelium.hide_top_bar";

// Whether the sidebar of `browser_view`'s window is hidden: the pref is set,
// the window has a vertical tab strip and zen mode is off. False for null.
// Defined in browser_view_parts.cc.
bool IsSidebarHidden(const BrowserView* browser_view);

// Whether the top bar of `browser_view`'s window hides with its sidebar: the
// sidebar is hidden, kHideTopBarPref is set and the layout has a bar across
// the top. BrowserView then shows and hides its top chrome as in zen mode.
// False for null. Defined in browser_view_parts.cc.
bool IsTopBarHidden(const BrowserView* browser_view);

// Whether the vertical strip floats over the page and is no column of the
// window: a hidden sidebar, or zen mode's while it is not pinned.
bool IsSidebarFloating(const BrowserView* browser_view);

// Whether the docked sidebar of `browser_view`'s window is sliding out of the
// window or in, as it is hidden or put back, as a side panel slides. `strip`
// then gets how much of the sidebar is in the window, and `page` how much of
// the sidebar's room the page leaves it, each from 0, hidden, to 1, docked.
// The sidebar counts as hidden once it is out. Defined in
// browser_view_parts.cc.
bool GetSidebarDockMotion(const BrowserView* browser_view,
                          float& strip,
                          float& page);

// Whether the sidebar of `browser_view`'s window, docking as
// GetSidebarDockMotion() tells, was put back from the card of the hidden
// sidebar while that was out, at `card_bounds` in the browser view. It then
// goes from the card's place, corners and shadow to its own as the page
// makes room, and back to the card when it is hidden again before it docked.
// Defined in browser_view_parts.cc.
bool GetSidebarCardMorph(const BrowserView* browser_view,
                         gfx::Rect& card_bounds);

// How much the docking sidebar of `browser_view`'s window still looks like
// the card it was put back from: 1 - the page's part of
// GetSidebarDockMotion() while GetSidebarCardMorph(), 0 otherwise. Defined in
// browser_view_parts.cc.
float GetSidebarCardLook(const BrowserView* browser_view);

// Hides the sidebar of `browser`'s window or puts it back docked.
void ToggleSidebar(BrowserWindowInterface* browser);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_SIDEBAR_HIDE_H_
