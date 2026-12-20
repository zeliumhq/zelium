// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/tabs/zelium/tab_row_buttons.h"

#include <algorithm>
#include <cmath>
#include <memory>

#include "base/callback_list.h"
#include "base/functional/bind.h"
#include "cc/paint/paint_flags.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_surface.h"
#include "chrome/browser/ui/views/frame/zelium/tab_rows.h"
#include "chrome/browser/ui/views/tabs/tab/tab_close_button.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/size_f.h"
#include "ui/gfx/text_constants.h"
#include "ui/views/animation/ink_drop.h"
#include "ui/views/animation/ink_drop_host.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/view_utils.h"
#include "ui/views/zelium_squircle.h"

namespace zelium {

namespace {

// Alphas of the glyph's colour.
constexpr float kHoverAlpha = 0.1f;
constexpr float kPressedAlpha = 0.2f;

// Keep the plate clear of the row's edges without shrinking the hit target.
constexpr int kMinPlateMargin = 5;

// In Compact the concentric radius is only 3 DIP on a 20 DIP plate.
constexpr float kMinPlateRadius = 5.0f;

// Follow the nearest corner of the row's fill down to kMinPlateRadius.
float GetPlateRadius(const views::Button& button, gfx::RectF plate) {
  const float largest = std::min(plate.width(), plate.height()) / 2;
  const views::View* const row = button.parent();
  if (!row) {
    return std::min<float>(GetVerticalTabRowCornerRadius(), largest);
  }
  const gfx::RectF fill =
      GetTabRowFillBounds(gfx::RectF(row->GetLocalBounds()));
  plate.Offset(button.x(), button.y());
  const float dx =
      std::min(plate.x() - fill.x(), fill.right() - plate.right());
  const float dy =
      std::min(plate.y() - fill.y(), fill.bottom() - plate.bottom());
  const float gap = std::max({dx, dy, 0.0f});
  const float radius =
      GetConcentricRadius(GetVerticalTabRowCornerRadius(), gap);
  return std::min(largest, std::max(kMinPlateRadius, radius));
}

// The close button's background: the plate under its glyph. It repaints the
// button whenever the button's state changes, which the button alone does not
// once its ink drop is off.
class ClosePlateBackground : public views::Background {
 public:
  explicit ClosePlateBackground(TabCloseButton& button)
      : state_subscription_(button.AddStateChangedCallback(
            base::BindRepeating(&views::View::SchedulePaint,
                                base::Unretained(&button)))) {}
  ClosePlateBackground(const ClosePlateBackground&) = delete;
  ClosePlateBackground& operator=(const ClosePlateBackground&) = delete;
  ~ClosePlateBackground() override = default;

  // views::Background:
  void Paint(gfx::Canvas* canvas, views::View* view) const override {
    const TabCloseButton* const button =
        views::AsViewClass<TabCloseButton>(view);
    if (button) {
      PaintTabRowButtonPlate(*canvas, *button,
                             button->GetColors().foreground_color);
    }
  }

 private:
  base::CallbackListSubscription state_subscription_;
};

}  // namespace

void PaintTabRowButtonPlate(gfx::Canvas& canvas,
                            const views::Button& button,
                            SkColor glyph_color) {
  const views::Button::ButtonState state = button.GetState();
  if (state != views::Button::STATE_HOVERED &&
      state != views::Button::STATE_PRESSED) {
    return;
  }
  const float alpha =
      state == views::Button::STATE_PRESSED ? kPressedAlpha : kHoverAlpha;
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setColor(SkColorSetA(
      glyph_color, static_cast<U8CPU>(
                       std::lround(SkColorGetA(glyph_color) * alpha))));
  gfx::RectF plate(button.GetLocalBounds());
  const int limit = GetTabRowViewHeight() - 2 * kMinPlateMargin;
  plate.ClampToCenteredSize(gfx::SizeF(limit, limit));
  views::DrawSquircleRect(canvas, plate, GetPlateRadius(button, plate), flags);
}

void StyleTabRowCloseButton(TabCloseButton& button) {
  views::InkDrop::Get(&button)->SetMode(views::InkDropHost::InkDropMode::OFF);
  // Without padding the button's contents, which TabCloseButton takes as its
  // hit target, are all of it. The padding was what centred the glyph.
  button.SetBorder(views::CreateEmptyBorder(0));
  button.SetHorizontalAlignment(gfx::ALIGN_CENTER);
  button.SetBackground(std::make_unique<ClosePlateBackground>(button));
}

}  // namespace zelium
