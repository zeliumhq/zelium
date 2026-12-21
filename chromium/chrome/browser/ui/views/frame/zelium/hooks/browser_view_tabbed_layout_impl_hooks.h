// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_BROWSER_VIEW_TABBED_LAYOUT_IMPL_HOOKS_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_BROWSER_VIEW_TABBED_LAYOUT_IMPL_HOOKS_H_

#include <optional>

#include "chrome/browser/ui/views/frame/zelium/window_controls_bar_layout.h"

class BrowserView;
class MultiContentsView;
struct BrowserLayoutParams;

namespace gfx {
class Rect;
}  // namespace gfx

namespace views {
class View;
}  // namespace views

// zelium: what browser_view_tabbed_layout_impl.cc calls of zelium's code,
// besides common_hooks.h, which says why. Each declaration is a copy of one
// in the header named above it, which has its documentation.
namespace zelium {

// sidebar_hide.h
bool IsSidebarHidden(const BrowserView* browser_view);
bool IsSidebarFloating(const BrowserView* browser_view);
bool GetSidebarDockMotion(const BrowserView* browser_view,
                          float& strip,
                          float& page);
bool GetSidebarCardMorph(const BrowserView* browser_view,
                         gfx::Rect& card_bounds);

// page_pacer.h
void UpdatePageSlide(MultiContentsView& contents,
                     std::optional<int> sidebar_room,
                     std::optional<int> side_panel_room,
                     bool side_panel_closing);

// sidebar_surface.h
int GetPageCardInset();
int GetFloatingSidebarCornerRadius(const BrowserView* browser_view);
void UpdatePageInsetsBesideStrip(MultiContentsView& contents,
                                 double strip_leading,
                                 double strip_trailing,
                                 bool side_panel_leading,
                                 double side_panel_reveal);

// top_bar_over_page.h
bool IsTopBarOverPage(const BrowserView* browser_view);

// window_controls.h
std::optional<WindowControlsBarLayout> GetWindowControlsBarLayout(
    const views::View& browser_view,
    const gfx::Rect& page_area,
    const gfx::Rect& strip_bounds);
void PutStripUnderWindowControlsBar(const WindowControlsBarLayout& controls,
                                    int padding,
                                    gfx::Rect& strip_bounds);
void MoveBelowWindowControlsBar(const WindowControlsBarLayout& controls,
                                BrowserLayoutParams& params,
                                BrowserLayoutParams& top_container_params,
                                gfx::Rect& contents_region);
std::optional<WindowControlsBarLayout> GetWindowControlsOnTopBarLayout(
    const views::View& top_container,
    const gfx::Rect& area,
    const gfx::Rect& toolbar);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_BROWSER_VIEW_TABBED_LAYOUT_IMPL_HOOKS_H_
