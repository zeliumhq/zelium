// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_MEDIA_PLAYER_ICONS_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_MEDIA_PLAYER_ICONS_H_

namespace gfx {
struct VectorIcon;
}  // namespace gfx

// zelium: the transport icons of the sidebar's media player (media_player.h),
// lucide's "play", "pause", "skip-back" and "skip-forward" (ISC licence, see
// ui/views/controls/menu/LUCIDE_LICENSE) filled rather than stroked, as a
// player's controls are: the outlined set of menus (menu_icons.h) has the
// others the player shows, the speaker, picture-in-picture and the cross.
// Here and not in menu_icons.h, which much of views includes.
namespace zelium {

extern const gfx::VectorIcon kMediaPlayIcon;
extern const gfx::VectorIcon kMediaPauseIcon;
extern const gfx::VectorIcon kMediaPreviousIcon;
extern const gfx::VectorIcon kMediaNextIcon;

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_MEDIA_PLAYER_ICONS_H_
