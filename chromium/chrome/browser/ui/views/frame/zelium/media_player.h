// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_MEDIA_PLAYER_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_MEDIA_PLAYER_H_

#include <memory>

class BrowserView;

namespace gfx {
class Rect;
}  // namespace gfx

namespace views {
struct ProposedLayout;
class View;
}  // namespace views

// zelium: the media player at the bottom of the vertical tab strip, after
// Zen's. While a tab of the window that is not in sight plays audio or video, a
// card of 56 DIP above the strip's foot shows its artwork, its title and its
// artist, and play/pause; a click on the card goes to the tab. Under the
// pointer, but not on play/pause, the card grows upward over the tabs, without
// moving them, into three rows: the artwork and the text with close, a
// progress bar that seeks, and one row of mute, previous track, play/pause,
// next track and picture-in-picture, those the page has and there is room
// for. Up to three sessions show as a stack: the
// one that played last in front, the others as slivers behind it, which fan out
// above it as rows of their own under the pointer. The tabs end above the card
// and its slivers. Which sessions show, and when, is the tracker's and its
// policy's (media_sessions.h, media_session_policy.h). The switch "Media
// player" in the Sidebar group of the Appearance settings (kMediaPlayerPref)
// turns it off. See docs/media-player.md.
namespace zelium {

// The player of `region`, the vertical strip's region of the normal window of
// `browser_view`. A child of `region` itself, as the workspaces' foot is
// (workspace_switcher.h), so it lies above the content area with the tabs
// and grows over them; LayOutStripAroundToolbar() (sidebar_toolbar.h) puts it
// with PlaceSidebarMediaPlayer().
std::unique_ptr<views::View> CreateSidebarMediaPlayer(
    views::View* region,
    BrowserView& browser_view);

// The player that CreateSidebarMediaPlayer() gave `region`; null in a window
// that has none.
views::View* FindSidebarMediaPlayer(const views::View& region);

// How much room the player of `region` takes below the tabs, the gaps above
// its card and below it, to the foot, included: 0 while it shows nothing. It
// changes on a spring as cards come and go, and not as a card grows under
// the pointer.
int GetSidebarMediaPlayerReservedHeight(const views::View& region);

// For LayOutStripAroundToolbar(): puts the player of `region`, if it has one,
// at the bottom of `available`, the room left for the tabs above the strip's
// foot, across its width, and takes the player's room
// (GetSidebarMediaPlayerReservedHeight()) from the bottom of `available`. The
// player's bounds reach as high as its tallest card, within `available`, and
// down to the foot, kMediaPlayerFootGap below its card; it takes events only
// on its cards, where they show.
void PlaceSidebarMediaPlayer(const views::View& region,
                             views::ProposedLayout& layout,
                             gfx::Rect& available);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_MEDIA_PLAYER_H_
