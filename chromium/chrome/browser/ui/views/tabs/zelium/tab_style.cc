// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/tabs/zelium/tab_style.h"

#include "chrome/browser/ui/layout_constants.h"
#include "chrome/browser/ui/views/frame/zelium/glass_material.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_row_state.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_surface.h"
#include "chrome/browser/ui/views/frame/zelium/tab_rows.h"
#include "chrome/browser/ui/views/tabs/essentials/essentials_tile.h"
#include "chrome/browser/ui/views/tabs/zelium/hooks/tab_view_hooks.h"
#include "ui/color/color_provider.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/views/view.h"

namespace zelium {

namespace {

SidebarRowState ToSidebarRowState(TabStyle::TabSelectionState state) {
  switch (state) {
    case TabStyle::TabSelectionState::kActive:
      return SidebarRowState::kActive;
    case TabStyle::TabSelectionState::kSelected:
      return SidebarRowState::kSelected;
    case TabStyle::TabSelectionState::kInactive:
      return SidebarRowState::kInactive;
  }
}

}  // namespace

bool PaintSidebarTab(gfx::Canvas* canvas,
                     const views::View& tab,
                     float radius,
                     TabStyle::TabSelectionState state,
                     double hover) {
  const ui::ColorProvider* const color_provider = tab.GetColorProvider();
  if (!UsesSidebarSurface(tab) || !color_provider) {
    return false;
  }
  PaintSidebarRow(canvas, gfx::RectF(tab.GetLocalBounds()), radius,
                  *color_provider, ToSidebarRowState(state), hover,
                  IsOnFrostedGlass(tab));
  return true;
}

void AdjustSidebarTabColors(const views::View& tab,
                            TabStyle::TabSelectionState state,
                            bool hovering,
                            TabStyle::TabColors& colors) {
  const ui::ColorProvider* const color_provider = tab.GetColorProvider();
  if (!UsesSidebarSurface(tab) || !color_provider) {
    return;
  }
  const SidebarRowState row_state = ToSidebarRowState(state);
  colors.background_color = GetSidebarRowBackgroundColor(
      *color_provider, row_state, hovering ? 1.0 : 0.0);
  colors.foreground_color = GetSidebarRowTextColor(*color_provider, row_state,
                                                   colors.background_color);
}

int GetTabStyleRadiusDelta(const views::View& tab) {
  const int radius = GetEssentialTileCornerRadius(tab).value_or(
      GetVerticalTabRowCornerRadius());
  return radius - GetLayoutConstant(LayoutConstant::kVerticalTabCornerRadius);
}

}  // namespace zelium
