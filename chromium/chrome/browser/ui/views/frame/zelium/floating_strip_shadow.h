// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_FLOATING_STRIP_SHADOW_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_FLOATING_STRIP_SHADOW_H_

namespace views {
class View;
}  // namespace views

namespace zelium {

// zelium: compact mode (zen mode) floats the vertical tab strip over the
// page as a card, see docs/frameless.md. The card casts a shadow on the page.
//
// The shadow is a nine-patch layer of its own right under the strip's, which
// moves with the strip. It can't be inside the strip's layer: the strip clips
// that to what of itself is in sight. It is cut where `window_area` ends, as
// the strip is: the widget reaches past the window's edge where the desktop
// leaves it room for the window's own shadow, and the strip slides in from
// there.
//
// `floating` turns the shadow of `strip` on or off; `corner_radius` is the
// card's.
void UpdateFloatingStripShadow(views::View& strip,
                               views::View& window_area,
                               bool floating,
                               int corner_radius);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_FLOATING_STRIP_SHADOW_H_
