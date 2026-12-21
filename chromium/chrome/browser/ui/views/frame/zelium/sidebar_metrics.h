// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_SIDEBAR_METRICS_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_SIDEBAR_METRICS_H_

namespace zelium {

// Single source of truth for the sidebar's shared geometry constants (in DIP).
// Every sidebar surface, toolbar zone, workspace foot, and window-controls bar
// computes its spacing from these constants so top, bottom, and side insets
// stay symmetric across layouts ("sidebar only" and "sidebar + top toolbar"),
// densities (normal and spacious), and docked/floating states.

// Distance from the sidebar's edges (and window's edges around the page card)
// to outermost interactive controls (buttons, address field, Essentials grid),
// at the ends of every bar (GetBarHeight()).
inline constexpr int kSidebarEdgeInset = 8;

// A toolbar button's size with normal density (kToolbarButtonHeight), which
// the window buttons in the strip and their highlight keep with either.
inline constexpr int kSidebarButtonSize = 28;

// Gap below the address field in the sidebar toolbar.
inline constexpr int kSidebarAddressGap = 8;

// Horizontal gap between adjacent items in the sidebar footer.
inline constexpr int kSidebarFootItemSpacing = 2;

// Space above and below the controls of a centered bar: the window-controls
// bar over the page, level with the strip's first row. Its ends keep
// kSidebarEdgeInset. 6 rather than Helium's 3 (4 when spacious), as much room
// above and below a 28 DIP button or address field as
// kVerticalTabStripHorizontalPadding leaves beside the tabs.
inline constexpr int kBarVerticalPadding = 6;

// The same for the toolbar on top ("sidebar and top toolbar"), and the window
// buttons on it, which take its height: 1 DIP less, a bar of 38 DIP (42 when
// spacious). Since 2026-12-17 the bar is 2 px shorter, 1 px off its top and
// 1 px off its bottom. Nothing beside it has to be level with it: the strip
// starts below it.
inline constexpr int kTopBarVerticalPadding = 5;

// Inner vertical gap inside the sidebar's top and bottom bars: between the
// first-row controls and the address field below them, and between the tabs
// (or the row above the foot) and the foot's controls. Together with
// kSidebarEdgeInset on the outer edge (8 + 4 == 2 * 6), the sidebar's top and
// bottom bars keep the same GetBarHeight() as a centered top toolbar while
// placing every outer corner control at a square kSidebarEdgeInset x
// kSidebarEdgeInset corner (8 x 8 DIP) in both normal and spacious densities.
inline constexpr int kSidebarInnerGap = 4;
static_assert(kSidebarEdgeInset + kSidebarInnerGap == 2 * kBarVerticalPadding);

// The media player's card at rest, above the strip's foot (media_player.h),
// the gap between it and the tabs above it, and the one between it and the
// foot below it, which has kBarVerticalPadding of its own above its buttons.
// The card is its 36 DIP artwork with 10 DIP above and below it. It grows
// over the tabs under the pointer without moving them.
inline constexpr int kMediaCardHeight = 56;
inline constexpr int kMediaPlayerGap = 8;
inline constexpr int kMediaPlayerFootGap = 4;

// The height of every bar but the toolbar on top (kTopBarVerticalPadding): a
// toolbar button, kToolbarButtonHeight (the address field's kLocationBarHeight
// is the same), plus 2 * kBarVerticalPadding (= kSidebarEdgeInset +
// kSidebarInnerGap). 40 DIP, 44 with spacious density, whose buttons are 32. A
// function, as the density is known only at run time.
int GetBarHeight();

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_SIDEBAR_METRICS_H_
