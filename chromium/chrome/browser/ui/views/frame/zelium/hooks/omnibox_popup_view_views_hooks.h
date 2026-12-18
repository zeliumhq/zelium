// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_OMNIBOX_POPUP_VIEW_VIEWS_HOOKS_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_OMNIBOX_POPUP_VIEW_VIEWS_HOOKS_H_

#include "third_party/skia/include/core/SkColor.h"

class LocationBarView;
class OmniboxPopupView;

namespace gfx {
class Rect;
}  // namespace gfx

namespace views {
class View;
}  // namespace views

// zelium: what omnibox_popup_view_views.cc calls of zelium's code, besides
// common_hooks.h, which says why. Each declaration is a copy of one in the
// header named above it, which has its documentation.
namespace zelium {

// glass_material.h
bool IsOnFrostedGlass(const views::View& view);
SkColor GetGlassRowWash(SkColor surface, bool active, double hover);

// powerbar.h
void OnPowerbarPopupBounds(LocationBarView& location_bar,
                           const gfx::Rect& bounds);
bool HoldPowerbarRows(LocationBarView& location_bar, views::View& rows);
bool ArePowerbarRows(const views::View& rows);
void ShowPowerbarRows(LocationBarView& location_bar);
void ReleasePowerbarRows(LocationBarView& location_bar, views::View& rows);
bool DeferPowerbarRowsUpdate(LocationBarView& location_bar,
                             views::View& rows,
                             bool results_done);
void FlushPowerbarRowsUpdate(LocationBarView& location_bar);
int GetPowerbarRowsTop(const LocationBarView& location_bar);

// powerbar_rows.h
void OnPowerbarRowsCreated(LocationBarView* location_bar,
                           OmniboxPopupView& rows);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_HOOKS_OMNIBOX_POPUP_VIEW_VIEWS_HOOKS_H_
