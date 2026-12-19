// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_LOCATION_BAR_VIEW_HOOKS_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_LOCATION_BAR_VIEW_HOOKS_H_

#include "chrome/browser/ui/views/frame/zelium/address_icons_mode.h"
#include "third_party/skia/include/core/SkColor.h"

class LocationBarView;

namespace gfx {
class FontList;
}  // namespace gfx

namespace views {
class View;
}  // namespace views

// zelium: what location_bar_view.cc calls of zelium's code, besides
// common_hooks.h, which says why. Each declaration is a copy of one in the
// header named above it, which has its documentation.
namespace zelium {

// address_icons.h
AddressIcons GetAddressIcons(const views::View& location_bar);
void SetAddressIconShown(views::View& icon, bool shown, bool animate);
void ResetAddressIcon(views::View& icon);
void UpdateAddressIcons(views::View& location_bar);
void OnAddressLaidOut(views::View& location_bar);

// glass_material.h
bool IsOnFrostedGlass(const views::View& view);
SkColor GetGlassFieldWash(SkColor surface, double hover);

// powerbar.h
void OnPowerbarAddressBlurred(LocationBarView& location_bar);
void ClosePowerbarOf(LocationBarView& location_bar);
bool IsInPowerbarCard(const views::View& view);
int GetPowerbarFieldPadding(const LocationBarView& location_bar);
bool HasPowerbarFieldLook(const LocationBarView& location_bar);
float GetPowerbarFieldTopRadius(const LocationBarView& location_bar);
gfx::FontList GetPowerbarFieldFont(const LocationBarView& location_bar,
                                   const gfx::FontList& font_list);
void FitPowerbarFieldLayout(const LocationBarView& location_bar,
                            bool leading_decoration,
                            int& text_left,
                            int& text_right,
                            int& vertical_padding);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_LOCATION_BAR_VIEW_HOOKS_H_
