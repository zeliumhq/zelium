// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_WINDOW_GLASS_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_WINDOW_GLASS_H_

#include <vector>

#include "build/build_config.h"

class BrowserView;
class SkPath;

namespace gfx {
class Canvas;
class Rect;
class RoundedCornersF;
}  // namespace gfx

namespace ui {
class PlatformWindow;
}  // namespace ui

namespace views {
class View;
}  // namespace views

// zelium: with frosted glass on and "Transparent window" (kGlassWindowPref),
// a browser window with the sidebar surface (sidebar_surface.h) is glass
// itself, where the desktop's compositor blurs what is behind a window:
// ext-background-effect-v1 (KDE Plasma 6.x), or Hyprland, which blurs
// translucent windows of its own accord. The window is translucent all over
// but its pages, and tells the compositor so: the opaque region is the pages,
// the blur region the rest of the window inside its frame's shadow and its
// rounded corners. The frame paints the sidebar surface once, behind all of
// it, as the tint of the glass's preset (PaintWindowGlass()); what painted
// the surface over that, ThemedBackground, paints nothing; the page cards'
// shadows lie around the cards alone, and the rows, the tiles and the address
// field take their washes over glass (IsOnFrostedGlass(), glass_material.h).
// A bar that slides over the page frosts the page under it itself, as the
// floating sidebar does. Without such a compositor, in fullscreen and on
// other platforms the surface stays opaque, and what floats over the page
// keeps its own glass. See docs/glass.md.
namespace zelium {

// The command-line switch that takes the compositor's blur for there where
// it isn't announced: the window is translucent all the same, blurred or not,
// as the compositor goes by its own rules. For trying the window's glass.
inline constexpr char kForceWindowGlassSwitch[] = "zelium-force-window-glass";

// Whether the window of `browser_view`, or the one `view` is in, is glass
// now: the platform can blur behind it, it is not fullscreen, its profile
// wants it (kGlassEnabledPref and kGlassWindowPref) and it has the sidebar
// surface. Follows the prefs and the surface at once, as IsOnFrostedGlass()
// does. False for null and for views outside a browser window.
bool IsWindowGlass(const BrowserView* browser_view);
bool IsWindowGlass(const views::View& view);

#if BUILDFLAG(IS_LINUX)
// For BrowserDesktopWindowTreeHostLinux::UpdateFrameHints(), which gives
// `window`, the platform window of `browser_view`, its hints: `scale` is the
// device scale factor, `showing_frame` whether the frame shows its shadow and
// its rounded corners (a restored window with the client's frame), and
// `opaque_region` the opaque region the host worked out, in pixels. While the
// window is glass this makes the region the pages alone and gives the window
// a blur region for the rest; otherwise it leaves the region as it is and
// takes the blur away. When the window starts or stops being glass, all of it
// takes its colours again (Widget::ThemeChanged()). From then on the regions
// follow the pages as the layout moves them, until the next call.
void UpdateWindowGlassHints(BrowserView& browser_view,
                            ui::PlatformWindow& window,
                            float scale,
                            bool showing_frame,
                            bool fullscreen,
                            std::vector<gfx::Rect>& opaque_region);
#endif

// Has the window of `browser_view` work out again whether it is glass after
// its material or its surface may have changed, and give the platform window
// its hints. When it starts or stops being glass it takes its colours again,
// unless `theme_changes`: the caller has the widget's theme change itself.
void UpdateWindowGlass(BrowserView& browser_view, bool theme_changes);

// For BrowserFrameViewLinux::GetRestoredClipRegion(): a window of glass,
// whose frame shows rounded `corners` (the top ones), has each corner as
// round as the desktop rounds a window (window_corners.h), and at least as
// round as Chromium's: the glass shows in them, and a window of glass is
// translucent to its edge. Not a corner a page reaches without a card
// concentric with it, which keeps Chromium's: the page is opaque there.
void UpdateWindowGlassCorners(BrowserView* browser_view,
                              gfx::RoundedCornersF& corners);

// For OpaqueBrowserFrameView::OnPaint(): paints the glass of the window of
// `frame` in `shape`, the frame's restored clip region or its bounds: the
// sidebar surface's colour as the tint of the glass's preset at the window's
// opacity (GetWindowGlassLook()), over what the compositor blurred. Returns
// whether the window is glass; paints nothing and returns false otherwise.
bool PaintWindowGlass(gfx::Canvas& canvas,
                      const views::View& frame,
                      const SkPath& shape);

// For a bar that lies over the page, `row` in its own coordinates: while the
// window is glass, gives the bar's layer the backdrop of the glass where the
// row lies over a page, the part of a page card the row covers, so the page
// under it is frosted and the window's glass beside it is left as it is, or
// takes it away. For the bar's OnBoundsChanged() and OnThemeChanged().
void UpdateGlassOverPage(views::View& bar, const gfx::Rect& row);

// Paints that frosted part of `row` of `bar`, its tint and a hairline along
// the row's lower edge, and returns true; returns false and paints nothing
// while the window is not glass.
bool PaintGlassOverPage(gfx::Canvas& canvas,
                        const views::View& bar,
                        const gfx::Rect& row);

// For BrowserViewParts::PlaceTopContainer(): the top container of the top
// bar slides over the page (`over_page`), or no longer does. Over the page in
// a window of glass its layer frosts what lies under its background, the page
// and the window's glass beside it alike, and its background paints the tint
// over that (PaintTopBarGlass()).
void UpdateTopBarGlass(views::View& top_container, bool over_page);

// The page cards of the window `view` is in, each in its own shape, or the
// page that fills the contents area without a card, in `view`'s coordinates.
// Empty while no page is drawn.
SkPath GetPageCards(const views::View& view);

// For CustomCornersBackground::Paint(): paints the glass of the top bar over
// the page in `shape`, its background's, when `view` is that top container
// and the window is glass, and returns true. Called before the background
// looks at whether it is visible, since the layout hides it while the bar
// slides into a window with a top border.
bool PaintTopBarGlass(gfx::Canvas& canvas,
                      const views::View& view,
                      const SkPath& shape);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_WINDOW_GLASS_H_
