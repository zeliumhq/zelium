// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_TOOLBAR_BUTTON_HOOKS_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_TOOLBAR_BUTTON_HOOKS_H_

#include <optional>

#include "third_party/skia/include/core/SkColor.h"

namespace views {
class View;
}  // namespace views

// zelium: what toolbar_button.cc calls of zelium's code. Each declaration is
// a copy of one in the header named above it, which has its documentation;
// common_hooks.h says why.
namespace zelium {

// glass_material.h
std::optional<SkColor> GetDisabledIconColorOnGlass(const views::View& button,
                                                   SkColor normal);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_TOOLBAR_BUTTON_HOOKS_H_
