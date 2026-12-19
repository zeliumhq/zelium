// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_ESSENTIALS_ESSENTIALS_CONSTANTS_H_
#define CHROME_BROWSER_UI_ESSENTIALS_ESSENTIALS_CONSTANTS_H_

#include <cstddef>

namespace zelium {

// Most Essentials (Helium persistent pins) a profile can have. See
// docs/essentials-behaviour.md, "Limit".
inline constexpr size_t kMaxEssentials = 12;

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_ESSENTIALS_ESSENTIALS_CONSTANTS_H_
