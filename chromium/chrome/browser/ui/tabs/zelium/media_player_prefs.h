// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_TABS_ZELIUM_MEDIA_PLAYER_PREFS_H_
#define CHROME_BROWSER_UI_TABS_ZELIUM_MEDIA_PLAYER_PREFS_H_

namespace zelium {

// Boolean pref, on by default: the sidebar shows a card for the media that
// plays in the window's other tabs above its foot, with its controls
// (media_player.h in chrome/browser/ui/views/frame/zelium). Off: no card,
// and the player follows no media session. See docs/media-player.md.
inline constexpr char kMediaPlayerPref[] = "zelium.media_player";

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_TABS_ZELIUM_MEDIA_PLAYER_PREFS_H_
