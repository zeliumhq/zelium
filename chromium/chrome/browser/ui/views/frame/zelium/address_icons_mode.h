// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_ADDRESS_ICONS_MODE_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_ADDRESS_ICONS_MODE_H_

namespace zelium {

// What the icons of the address field in the strip are to be, see
// address_icons.h. A header of its own, for the hooks headers too, see
// hooks/common_hooks.h.
enum class AddressIcons {
  // A toolbar on top, or the powerbar: nothing of this.
  kAsInChromium,
  kHidden,
  kShown,
};

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_ADDRESS_ICONS_MODE_H_
