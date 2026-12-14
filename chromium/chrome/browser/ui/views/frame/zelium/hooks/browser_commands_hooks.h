// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_BROWSER_COMMANDS_HOOKS_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_BROWSER_COMMANDS_HOOKS_H_

class BrowserWindowInterface;

// zelium: what browser_commands.cc calls of zelium's code, besides
// common_hooks.h, which says why. Each declaration is a copy of one in the
// header named above it, which has its documentation.
namespace zelium {

// powerbar.h
bool TakePowerbarNavigation(BrowserWindowInterface* browser);

// sidebar_hide.h
void ToggleSidebar(BrowserWindowInterface* browser);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_BROWSER_COMMANDS_HOOKS_H_
