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
// button and whatever else collapsed it turn compact mode on and off, and
// compact mode hides what the settings say it hides: the sidebar, the bar
// across the top, or both (kSidebarHidePref, kTopBarHidePref). Either can also
// hide always or never. A hidden sidebar floats over the page as the unpinned
// sidebar of Helium's zen mode did, and what showed and hid that one in
// BrowserView drives it: it comes at the strip's edge of the window, for the
// focus in the address field and for a bubble of the toolbar, when the
// toolbar is in the strip. A hidden top bar comes at the window's top edge
// and slides over the page. Zen mode is never on. See docs/sidebar-hide.md
// and docs/frameless.md.
namespace zelium {

// A boolean pref: compact mode is on. It holds for every window of the
// profile. The name is from when it hid the sidebar alone.
inline constexpr char kSidebarHiddenPref[] = "zelium.sidebar_hidden";

// When the sidebar or the top bar hides: the values of kSidebarHidePref and
// kTopBarHidePref.
enum class HideMode {
  kNever = 0,
  kInCompactMode = 1,
  kAlways = 2,
};

// Integer prefs, a HideMode each: when the sidebar hides, in compact mode by
// default, and when the bar across the top of the window does, never by
// default. The bar is the toolbar on top (toolbar_place.h); the layout with
// the toolbar in the strip has none, and kTopBarHidePref does nothing there.
// "Hide the sidebar" and "Hide the top bar" in the settings.
inline constexpr char kSidebarHidePref[] = "zelium.sidebar_hide";
inline constexpr char kTopBarHidePref[] = "zelium.top_bar_hide";

// A boolean pref until 2026-12-17, "Hide the top bar too": the top bar hid
// with the sidebar in compact mode. A profile that has it set gets
// kTopBarHidePref in compact mode for it, and the pref cleared.
inline constexpr char kHideTopBarPref[] = "zelium.hide_top_bar";

// The HideMode of a part whose pref holds `value`. An unknown value is the
// part's default, `fallback`.
inline HideMode ToHideMode(int value, HideMode fallback) {
  switch (value) {
    case static_cast<int>(HideMode::kNever):
    case static_cast<int>(HideMode::kInCompactMode):
    case static_cast<int>(HideMode::kAlways):
      return static_cast<HideMode>(value);
    default:
      return fallback;
  }
}

// Whether a part that hides by `mode` is hidden while compact mode is
// `compact_mode`.
inline bool IsHiddenBy(HideMode mode, bool compact_mode) {
  return mode == HideMode::kAlways ||
         (mode == HideMode::kInCompactMode && compact_mode);
}

// Whether the sidebar of `browser_view`'s window is hidden: its HideMode
// says so with compact mode as it is, the window has a vertical tab strip and
// zen mode is off. False for null. Defined in browser_view_parts.cc.
bool IsSidebarHidden(const BrowserView* browser_view);

// Whether the top bar of `browser_view`'s window is hidden: its HideMode says
// so with compact mode as it is, the window has a vertical tab strip, zen mode
// is off and the layout has a bar across the top. BrowserView then shows and
// hides its top chrome as in zen mode, with the sidebar hidden or docked.
// False for null. Defined in browser_view_parts.cc.
bool IsTopBarHidden(const BrowserView* browser_view);

// Whether compact mode hides the sidebar of `browser_view`'s window, so that
// the sidebar button and the sidebar's menu hide and put back the sidebar
// when they turn compact mode on and off. They have no other use and are
// not offered otherwise. False for null. Defined in browser_view_parts.cc.
bool CompactModeHidesSidebar(const BrowserView* browser_view);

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

// Whether the docked sidebar of `browser_view`'s window is sliding out of the
// window, as GetSidebarDockMotion() tells, to be hidden at the end: the page
// takes all of its room then. False as it slides in. Defined in
// browser_view_parts.cc.
bool IsSidebarSlidingOut(const BrowserView* browser_view);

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

// Turns compact mode on or off, which hides or shows what it hides in every
// window of the profile of `browser`.
void ToggleSidebar(BrowserWindowInterface* browser);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_SIDEBAR_HIDE_H_
