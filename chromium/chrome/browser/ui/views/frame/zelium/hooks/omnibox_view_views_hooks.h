// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_OMNIBOX_VIEW_VIEWS_HOOKS_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_OMNIBOX_VIEW_VIEWS_HOOKS_H_

#include <optional>
#include <string>
#include <string_view>

namespace views {
class View;
}  // namespace views

// zelium: what omnibox_view_views.cc calls of zelium's code, besides
// common_hooks.h, which says why. Each declaration is a copy of one in the
// header named above it, which has its documentation.
namespace zelium {

// address_icons.h
void FormatOmniboxPlaceholder(
    const views::View& location_bar,
    std::u16string_view search_engine,
    std::u16string& placeholder_text,
    std::optional<std::u16string>& a11y_placeholder_text);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_OMNIBOX_VIEW_VIEWS_HOOKS_H_
