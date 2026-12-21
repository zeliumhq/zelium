// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_ZEN_MODE_REVEAL_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_ZEN_MODE_REVEAL_H_

#include "base/functional/callback_helpers.h"

class BrowserView;

// What the chrome that comes and goes is told from outside BrowserView: the
// chrome zen mode hides, and outside zen mode a hidden sidebar
// (sidebar_hide.h), which ZenModeController shows and hides the same way.
// Defined in browser_view_parts.cc.
namespace zelium {

// Shows the strip that zen mode hides or the user hid, at once and laid out,
// when the toolbar is in it: what
// ZenModeController::RevealTopChromeImmediately() is to a toolbar on top.
// For something about to be shown at the toolbar, which a strip out of sight
// can't anchor. See docs/frameless.md.
void RevealZenModeSideChromeImmediately(BrowserView& browser_view);

// Has `browser_view` look again at what keeps that chrome in sight, for
// something that changed without an event of the pointer.
void RefreshZenModeReveal(BrowserView& browser_view);

// Keeps the strip that zen mode hides or the user hid in sight, wherever the
// pointer goes, until the returned runner runs or goes: for a menu opened in
// the floating strip, which takes the pointer and may reach past the strip or
// out of the window. The pointer decides again a moment later. The runner may
// outlive `browser_view`.
[[nodiscard]] base::ScopedClosureRunner HoldZenModeSideChromeReveal(
    BrowserView& browser_view);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_ZEN_MODE_REVEAL_H_
