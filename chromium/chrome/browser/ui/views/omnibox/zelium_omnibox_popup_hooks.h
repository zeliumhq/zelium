// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_OMNIBOX_ZELIUM_OMNIBOX_POPUP_HOOKS_H_
#define CHROME_BROWSER_UI_VIEWS_OMNIBOX_ZELIUM_OMNIBOX_POPUP_HOOKS_H_

#include <algorithm>
#include <optional>

#include "base/i18n/rtl.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/layout_constants.h"
#include "chrome/browser/ui/omnibox/zelium/powerbar_state.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/zelium/hooks/common_hooks.h"
#include "chrome/browser/ui/views/frame/zelium/hooks/omnibox_popup_view_views_hooks.h"
#include "chrome/browser/ui/views/frame/zelium/hooks/omnibox_rows_hooks.h"
#include "chrome/browser/ui/views/location_bar/location_bar_view.h"
#include "chrome/browser/ui/views/omnibox/rounded_omnibox_results_frame.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/color/color_provider.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/layout/flex_layout_types.h"
#include "ui/views/view.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/widget/widget.h"

// Everything of zelium's that omnibox_popup_view_views.cc and
// omnibox_result_view.cc call. They include this header alone, so a patch that
// adds a call there adds no include. The rows' views call the powerbar's
// functions of omnibox_rows_hooks.h.

namespace zelium {

// Fits the suggestions popup to an address field in the vertical tab strip.
// `popup_height` is the popup's height and `content_rect` its bounds on the
// screen, both for a field as tall as LayoutConstant::kLocationBarHeight.
// The field in the strip is taller, and both grow by the difference, as the
// frame's cutout does in RoundedOmniboxResultsFrame::Layout(). In a strip on
// the left the field is also as narrow as the strip, so the suggestions get
// room over the page, up to the window's edge, while the frame still only
// cuts out the field. Not in RTL, where the frame would put that cutout at the
// popup's other end.
inline void FitPopupToSidebarField(const LocationBarView& location_bar,
                                   int& popup_height,
                                   gfx::Rect& content_rect) {
  popup_height +=
      std::max(0, location_bar.height() -
                      GetLayoutConstant(LayoutConstant::kLocationBarHeight));
  content_rect.set_height(popup_height);

  if (!IsToolbarInSidebar(location_bar.parent()) || base::i18n::IsRTL()) {
    return;
  }
  const BrowserView* const browser_view =
      BrowserView::GetBrowserViewForNativeWindow(
          location_bar.GetWidget()->GetNativeWindow());
  if (!browser_view) {
    return;
  }
  const gfx::Rect window = browser_view->GetBoundsInScreen();
  if (content_rect.CenterPoint().x() < window.CenterPoint().x()) {
    constexpr int kSidebarPopupWidth = 600;
    constexpr int kSidebarPopupWindowMargin = 8;
    content_rect.set_width(std::max(
        content_rect.width(),
        std::min(
            kSidebarPopupWidth,
            window.right() - kSidebarPopupWindowMargin - content_rect.x())));
  }
}

// Fits the suggestions popup to its address field. `popup_height` and
// `content_rect` come in as OmniboxPopupViewViews::GetTargetBounds() computes
// them for a field in a toolbar, the shadow left out. In the powerbar the rows
// start where the card has them (GetPowerbarRowsTop()) and have more room
// under the last one; they are in its card, which takes only the height
// (OnPowerbarPopupBounds()). Elsewhere the field may be in the vertical tab
// strip, see FitPopupToSidebarField().
inline void FitPopupToField(const LocationBarView& location_bar,
                            int& popup_height,
                            gfx::Rect& content_rect) {
  if (IsInPowerbar(location_bar)) {
    // Chromium has the rows under the part of the popup the field is in, and
    // adds 4 under the last one, nothing without rows.
    const int field_part =
        RoundedOmniboxResultsFrame::GetNonResultSectionHeight();
    const int rows_height =
        popup_height == field_part
            ? 0
            : popup_height - field_part - 4 + GetPowerbarRowsBottomPadding();
    popup_height = GetPowerbarRowsTop(location_bar) + rows_height;
    content_rect.set_height(popup_height);
    return;
  }
  FitPopupToSidebarField(location_bar, popup_height, content_rect);
}

// The popup of `location_bar` is to take `target_bounds`, its shadow
// included. The powerbar's panel is under the popup without the shadow.
inline void OnPopupTargetBounds(LocationBarView& location_bar,
                                gfx::Rect target_bounds) {
  target_bounds.Inset(RoundedOmniboxResultsFrame::GetShadowInsets());
  OnPowerbarPopupBounds(location_bar, target_bounds);
}

// For OmniboxResultView::SetMatch(). A row of the powerbar gives the text,
// `text_view`, all of its line, which puts what follows it at the row's far
// end. Horizontal only, or the row's height would stretch too. `toolbelt` is
// whether the match is the toolbelt, whose text snaps to nothing. The rows
// are in the powerbar's card by then (HoldPowerbarRows() comes before the
// matches are set); elsewhere SetMatch()'s own rule stays.
inline void FlexPowerbarRowText(views::View& text_view, bool toolbelt) {
  if (!IsInPowerbarCard(text_view)) {
    return;
  }
  text_view.SetProperty(
      views::kFlexBehaviorKey,
      views::FlexSpecification(
          views::LayoutOrientation::kHorizontal,
          toolbelt ? views::MinimumFlexSizeRule::kPreferredSnapToMinimum
                   : views::MinimumFlexSizeRule::kScaleToMinimum,
          views::MaximumFlexSizeRule::kUnbounded)
          .WithOrder(2));
}

// For OmniboxResultView::GetPopupCellBackground(): the fill of `row` under
// the pointer, or `selected`, in the powerbar's card while the card is
// frosted glass (glass_material.h). The card's own colour is only its tint
// there, so the row's opaque fill, which is made to be seen over that colour,
// would cover the glass: the row has the translucent wash of a tab row over
// glass instead. None elsewhere.
inline std::optional<SkColor> GetPowerbarRowGlassWash(const views::View& row,
                                                       bool selected) {
  const ui::ColorProvider* const color_provider = row.GetColorProvider();
  if (!color_provider || !IsInPowerbarCard(row) || !IsOnFrostedGlass(row)) {
    return std::nullopt;
  }
  return GetGlassRowWash(
      color_provider->GetColor(kColorOmniboxResultsBackground), selected,
      /*hover=*/1.0);
}

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_OMNIBOX_ZELIUM_OMNIBOX_POPUP_HOOKS_H_
