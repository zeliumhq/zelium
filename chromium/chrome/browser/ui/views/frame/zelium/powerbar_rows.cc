// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/frame/zelium/powerbar_rows.h"

#include "chrome/browser/ui/views/frame/zelium/powerbar.h"
#include "chrome/browser/ui/views/frame/zelium/powerbar_panel.h"
#include "chrome/browser/ui/views/location_bar/location_bar_view.h"
#include "ui/base/class_property.h"
#include "ui/gfx/animation/animation.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"

// Compared, never followed.
DEFINE_UI_CLASS_PROPERTY_TYPE(OmniboxPopupView*)

namespace zelium {

namespace {

// On the suggestions' rows while they are open in the card, see Hold().
DEFINE_UI_CLASS_PROPERTY_KEY(bool, kPowerbarRowsKey, false)

// On a location bar: its OmniboxPopupViewViews, see OnPowerbarRowsCreated().
DEFINE_UI_CLASS_PROPERTY_KEY(OmniboxPopupView*,
                             kPowerbarRowsOfFieldKey,
                             nullptr)

}  // namespace

PowerbarRows::PowerbarRows() = default;

PowerbarRows::~PowerbarRows() = default;

void PowerbarRows::Hold(PowerbarPanel& panel, views::View& rows) {
  rows.SetProperty(kPowerbarRowsKey, true);
  panel.AddRows(rows);
  state_ = State::kInCard;
}

// static
bool PowerbarRows::MarkClosed(views::View& rows) {
  if (!ArePowerbarRows(rows)) {
    return false;
  }
  rows.ClearProperty(kPowerbarRowsKey);
  return true;
}

PowerbarRows::Followup PowerbarRows::Release(PowerbarPanel& panel,
                                             bool stays) {
  if (!stays || !gfx::Animation::ShouldRenderRichAnimation()) {
    Drop(panel, /*even_open=*/false);
    return Followup::kNone;
  }
  panel.FreezeRows();
  state_ = State::kClosedPendingSettle;
  return Followup::kSettle;
}

PowerbarRows::Followup PowerbarRows::SetPopupHeight(int height,
                                                    bool field_focused) {
  if (popup_height_ == height) {
    return Followup::kNone;
  }
  if (height == 0) {
    if (!field_focused) {
      return Followup::kNone;
    }
    // Release() came first and keeps the rows for Settle().
    if (gfx::Animation::ShouldRenderRichAnimation()) {
      return Followup::kSettle;
    }
  }
  popup_height_ = height;
  return Followup::kResize;
}

PowerbarRows::Followup PowerbarRows::Settle(PowerbarPanel& panel) {
  if (state_ == State::kClosedPendingSettle) {
    Drop(panel, /*even_open=*/false);
  }
  // Rows that are open have their height. Without any, the card is the
  // field's: also when nothing was pending, as rows that closed as the
  // focus left the field went at once without animations, and the card
  // kept their height for a fade that doesn't come now that the focus is
  // back.
  if (state_ != State::kInCard && popup_height_ != 0) {
    popup_height_ = 0;
    return Followup::kResize;
  }
  return Followup::kNone;
}

void PowerbarRows::Clear(PowerbarPanel* panel) {
  if (panel) {
    Drop(*panel, /*even_open=*/true);
  }
  state_ = State::kNone;
  popup_height_ = 0;
}

void PowerbarRows::Drop(PowerbarPanel& panel, bool even_open) {
  views::View* const rows = panel.rows();
  if (rows && (even_open || !ArePowerbarRows(*rows))) {
    rows->ClearProperty(kPowerbarRowsKey);
    panel.RemoveRows();
  }
  // Rows still in the card are open: they opened again since they closed.
  state_ = panel.rows() ? State::kInCard : State::kNone;
}

bool CanHoldPowerbarRows(LocationBarView& location_bar) {
  const OmniboxPopupView* const rows =
      location_bar.GetProperty(kPowerbarRowsOfFieldKey);
  return rows && rows == location_bar.GetOmniboxPopupView();
}

void OnPowerbarRowsCreated(LocationBarView* location_bar,
                           OmniboxPopupView& rows) {
  if (location_bar) {
    location_bar->SetProperty(kPowerbarRowsOfFieldKey, &rows);
  }
}

bool ArePowerbarRows(const views::View& rows) {
  return rows.GetProperty(kPowerbarRowsKey);
}

namespace {

const PowerbarPanel* GetCard(const views::View& view) {
  for (const views::View* v = &view; v; v = v->parent()) {
    if (const auto* const panel = views::AsViewClass<PowerbarPanel>(v)) {
      return panel;
    }
  }
  return nullptr;
}

}  // namespace

bool IsInPowerbarCard(const views::View& view) {
  return GetCard(view) != nullptr;
}

bool IsInClassicPowerbarCard(const views::View& view) {
  const PowerbarPanel* const panel = GetCard(view);
  return panel && panel->classic();
}

bool HasPowerbarRowLook(const views::View& view) {
  const PowerbarPanel* const panel = GetCard(view);
  return panel && !panel->classic();
}

}  // namespace zelium
