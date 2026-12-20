// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_TABS_ZELIUM_TAB_ROW_BUTTONS_H_
#define CHROME_BROWSER_UI_VIEWS_TABS_ZELIUM_TAB_ROW_BUTTONS_H_

#include "third_party/skia/include/core/SkColor.h"

class TabCloseButton;

namespace gfx {
class Canvas;
}  // namespace gfx

namespace views {
class Button;
}  // namespace views

namespace zelium {

// zelium: the buttons at the end of a row of the vertical tab strip, the close
// button and the "−" of a pinned tab (pin_reset_button.h), show one plate
// under the pointer, as Zen's do. See docs/tab-rows.md.

// Paints the plate of `button`, a child of a row, while the pointer is on it
// or presses it. The plate is centred on the glyph, with corners concentric
// with the row's down to a radius of 5 DIP. It uses `glyph_color` at 10% on
// hover and 20% while pressed.
void PaintTabRowButtonPlate(gfx::Canvas& canvas,
                            const views::Button& button,
                            SkColor glyph_color);

// Gives `button`, the close button of a row of the vertical strip, that plate
// in place of Chromium's ink drop and keeps the entire button clickable.
// Called from TabView's constructor.
void StyleTabRowCloseButton(TabCloseButton& button);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_TABS_ZELIUM_TAB_ROW_BUTTONS_H_
