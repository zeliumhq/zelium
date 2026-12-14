// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_WINDOW_CORNERS_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_WINDOW_CORNERS_H_

class BrowserView;

namespace zelium {

// zelium: a desktop may round the corners of the window more than Chromium
// knows: a KWin effect, Hyprland, niri. A card that is a few DIP inside the
// window's edges, as the floating tab strip and the page card are, then has
// its own small corner in the window's large one. See docs/window-corners.md.
//
// No Wayland protocol tells a client how its window is rounded, and a client
// can't see what the compositor made of its window, so the radius is a
// setting (prefs::kZeliumWindowCornerRadius, Settings > Appearance > Layout).

// The pref's default: that of the "Rounded Corners" KWin effect, which
// zelium's user has.
inline constexpr int kDefaultWindowCornerRadius = 20;
// The largest radius the pref is taken for: what is in a card's corner was
// looked at up to a card radius of 24, and has no room of its own there.
inline constexpr int kMaxWindowCornerRadius = 40;

// The corner radius of a card whose edges are `gap` DIP inside the window's:
// that of a corner concentric with the window's as the pref says it is
// rounded, down to square corners. A maximized or fullscreen window has no
// rounded corner to follow, and the card has `own_radius` there, but no more
// than in the window's corner: a square one stays square. `own_radius` too
// when `browser_view` is null.
int GetRadiusInWindowCorner(const BrowserView* browser_view,
                            int gap,
                            int own_radius);

// Has `browser_view` laid out and its cards rounded again whenever the radius
// of its window's corners changes: the pref, the window's state. For the life
// of the view.
void WatchWindowCorners(BrowserView& browser_view);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_WINDOW_CORNERS_H_
