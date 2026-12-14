// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_SIDEBAR_ROW_STATE_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_SIDEBAR_ROW_STATE_H_

namespace zelium {

// How a row of the strip (a tab or an Essentials tile) is filled, see
// sidebar_surface.h. A header of its own, for the hooks headers too, see
// hooks/common_hooks.h.
enum class SidebarRowState { kActive, kSelected, kInactive };

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_SIDEBAR_ROW_STATE_H_
