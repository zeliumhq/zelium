// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_LOCATION_BAR_ZELIUM_LOCATION_BAR_HOOKS_H_
#define CHROME_BROWSER_UI_VIEWS_LOCATION_BAR_ZELIUM_LOCATION_BAR_HOOKS_H_

// Everything of zelium's that location_bar_view.cc calls. It includes this
// header alone, so a patch that adds a call there adds no include.

#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/views/essentials/essential_home_icon_view.h"
#include "chrome/browser/ui/views/frame/zelium/hooks/common_hooks.h"
#include "chrome/browser/ui/views/frame/zelium/hooks/location_bar_view_hooks.h"
#include "chrome/browser/ui/views/location_bar/location_bar_view.h"
#include "chrome/browser/ui/views/location_bar/zelium_address_icons_layout.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/color/color_provider.h"

namespace zelium {

// For LocationBarView::RefreshBackground(): the colours of the field's
// background, `normal` and `hovered`, which come in as Chromium's. On the
// sidebar surface the field is lighter than the surface and becomes a card
// under the pointer. In the powerbar the field is the panel, which has the
// colour of the suggestions that open under it.
inline void GetFieldColors(const LocationBarView& location_bar,
                           const ui::ColorProvider& color_provider,
                           SkColor& normal,
                           SkColor& hovered) {
  if (UsesSidebarSurface(location_bar)) {
    normal = color_provider.GetColor(kColorZeliumSidebarField);
    hovered = color_provider.GetColor(kColorZeliumSidebarCard);
  }
  if (IsInPowerbar(location_bar)) {
    normal = hovered = color_provider.GetColor(kColorOmniboxResultsBackground);
  }
}

// For LocationBarView::RefreshBackground(): the colour the field paints,
// whose background colour is `background`, `hover` in [0, 1] of the way to
// its look under the pointer, `popup` while the suggestions are open under
// it. Over frosted glass (glass_material.h) the field is part of the glass:
// in the powerbar, whose card it is, it paints nothing, and on the sidebar
// surface it is a wash, focused or not, until it takes the look of the
// suggestions that open under it. `background` stays the field's colour for
// what goes by it, as the colour its text is read against.
inline SkColor GetFieldPaintColor(const LocationBarView& location_bar,
                                  const ui::ColorProvider& color_provider,
                                  SkColor background,
                                  double hover,
                                  bool popup) {
  if (!IsOnFrostedGlass(location_bar)) {
    return background;
  }
  if (IsInPowerbar(location_bar)) {
    return SK_ColorTRANSPARENT;
  }
  if (popup || !UsesSidebarSurface(location_bar)) {
    return background;
  }
  return GetGlassFieldWash(color_provider.GetColor(kColorZeliumSidebar),
                           hover);
}

// The address field got the focus: the icons of a field in the tab strip
// come. The text is no longer centered, which LayoutAddressIcons() gave
// bounds of its own, so the field lays out again.
inline void OnAddressFocused(LocationBarView& location_bar) {
  UpdateAddressIcons(location_bar);
  location_bar.InvalidateLayout();
}

// The address field lost the focus: an open powerbar closes, the icons of a
// field in the tab strip go, and the field lays out again for a centered
// address.
inline void OnAddressBlurred(LocationBarView& location_bar) {
  OnPowerbarAddressBlurred(location_bar);
  UpdateAddressIcons(location_bar);
  location_bar.InvalidateLayout();
}

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_LOCATION_BAR_ZELIUM_LOCATION_BAR_HOOKS_H_
