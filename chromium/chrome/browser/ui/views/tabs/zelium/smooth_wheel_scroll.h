// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_TABS_ZELIUM_SMOOTH_WHEEL_SCROLL_H_
#define CHROME_BROWSER_UI_VIEWS_TABS_ZELIUM_SMOOTH_WHEEL_SCROLL_H_

namespace views {
class ScrollView;
}  // namespace views

namespace zelium {

// Makes a mouse wheel scroll `scroll_view` vertically in a short eased glide
// instead of a jump per notch. Touchpads, which scroll smoothly already, and
// sideways scrolling are left alone.
void EnableSmoothWheelScrolling(views::ScrollView* scroll_view);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_TABS_ZELIUM_SMOOTH_WHEEL_SCROLL_H_
