// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef UI_VIEWS_CONTROLS_MENU_ZELIUM_MENU_GLASS_H_
#define UI_VIEWS_CONTROLS_MENU_ZELIUM_MENU_GLASS_H_

#include "ui/views/views_export.h"

class SkPath;

namespace views {

class Widget;

// zelium: a menu is frosted glass, as Sonora's context menu is, where the
// desktop's compositor blurs what is behind it: its card is Sonora's popover
// fill at kMenuGlassFillOpacity, and its surface asks the compositor to blur
// what lies under the card (ext-background-effect-v1, through
// ui::ZeliumBackgroundBlurExtension). A menu is a window of its own, so a
// layer's backdrop filter could not see the page or the desktop under it.
// Elsewhere the card stays opaque. See docs/glass.md.

// The opacity of a frosted menu's fill: Sonora's POPOVER_FILL.
inline constexpr float kMenuGlassFillOpacity = 0.82f;

// Says whether menus shown from `owner` are to be frosted, given whether the
// compositor blurs behind the menu's surface (`compositor_blurs`). The
// browser answers from the profile's "Frosted glass" setting.
using MenuGlassQuery = bool (*)(const Widget& owner, bool compositor_blurs);

// Sets the query every menu asks as it is shown. Without one, menus stay
// opaque.
VIEWS_EXPORT void SetMenuGlassQuery(MenuGlassQuery query);

// Whether the menu in `menu_widget` is frosted. Decided once per widget, the
// first time it is asked, from the query, the widget's parent and its
// platform window. False for a widget without a parent.
bool IsMenuGlass(Widget& menu_widget);

// Gives the surface of `menu_widget` the blur region of `card`, the card's
// outline in the widget's DIP: the DIP whose middles lie inside it. The
// surface gets it only while the menu is shown and done fading in. Does
// nothing while the menu is not frosted.
void SetMenuBlurRegion(Widget& menu_widget, const SkPath& card);

// Call after `menu_widget` is shown. The compositor's blur can't be faded, so
// a frosted menu's surface gets its blur region only once Chromium's fade-in
// of the menu has ended, under a card that hides most of it.
void OnMenuShown(Widget& menu_widget);

// Call before `menu_widget` hides. Takes the blur away at once, so the menu
// fades out over what is behind it.
void OnMenuHiding(Widget& menu_widget);

}  // namespace views

#endif  // UI_VIEWS_CONTROLS_MENU_ZELIUM_MENU_GLASS_H_
