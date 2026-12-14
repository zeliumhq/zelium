// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/tabs/essentials/essentials_tab_icon.h"

#include <memory>

#include "cc/paint/color_filter.h"
#include "cc/paint/paint_flags.h"
#include "third_party/skia/include/effects/SkColorMatrix.h"
#include "ui/base/class_property.h"
#include "ui/views/view.h"

DEFINE_UI_CLASS_PROPERTY_TYPE(zelium::EssentialIconTreatment*)

namespace zelium {

namespace {

DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(EssentialIconTreatment,
                                   kEssentialIconTreatmentKey)

// Bits of kUnloadedIconDimmingKey.
constexpr int kDimTabs = 1 << 0;
constexpr int kDimEssentials = 1 << 1;
// On a browser view; both by default, which is also what a view outside one
// gets.
DEFINE_UI_CLASS_PROPERTY_KEY(int,
                             kUnloadedIconDimmingKey,
                             kDimTabs | kDimEssentials)

int GetUnloadedIconDimming(const views::View& view) {
  for (const views::View* ancestor = &view; ancestor;
       ancestor = ancestor->parent()) {
    // A view that has the default has nothing set, or what is set is the
    // default.
    if (const int dimming = ancestor->GetProperty(kUnloadedIconDimmingKey);
        dimming != (kDimTabs | kDimEssentials)) {
      return dimming;
    }
  }
  return kDimTabs | kDimEssentials;
}

// Repaints `view` and all below it. View::SchedulePaint() alone leaves out
// the views below that paint to layers of their own, as the tabs do.
void RepaintWithLayers(views::View& view) {
  if (view.layer()) {
    view.SchedulePaint();
  }
  for (views::View* const child : view.children()) {
    RepaintWithLayers(*child);
  }
}

}  // namespace

void SetEssentialIconTreatment(
    views::View& icon,
    const std::optional<EssentialIconTreatment>& treatment) {
  const EssentialIconTreatment* const current =
      icon.GetProperty(kEssentialIconTreatmentKey);
  if (!treatment) {
    if (current) {
      icon.ClearProperty(kEssentialIconTreatmentKey);
      icon.SchedulePaint();
    }
    return;
  }
  if (current && *current == *treatment) {
    return;
  }
  icon.SetProperty(kEssentialIconTreatmentKey,
                   std::make_unique<EssentialIconTreatment>(*treatment));
  icon.SchedulePaint();
}

bool HidesIconAttention(const views::View& icon) {
  const EssentialIconTreatment* const treatment =
      icon.GetProperty(kEssentialIconTreatmentKey);
  return treatment && treatment->hide_attention_indicator;
}

cc::PaintFlags GetEssentialIconFlags(const views::View& icon,
                                     const cc::PaintFlags& default_flags) {
  const EssentialIconTreatment* const treatment =
      icon.GetProperty(kEssentialIconTreatmentKey);
  const int dimming = GetUnloadedIconDimming(icon);
  if (!treatment) {
    return (dimming & kDimTabs) ? default_flags : cc::PaintFlags();
  }
  cc::PaintFlags flags;
  if (!(dimming & kDimEssentials)) {
    return flags;
  }
  if (treatment->opacity < 1.0f) {
    flags.setAlphaf(treatment->opacity);
  }
  if (treatment->saturation < 1.0f) {
    SkColorMatrix color_matrix;
    color_matrix.setSaturation(treatment->saturation);
    // 4x5 matrix expected by cc::ColorFilter.
    float matrix_data[20];
    color_matrix.getRowMajor(matrix_data);
    flags.setColorFilter(cc::ColorFilter::MakeMatrix(matrix_data));
  }
  return flags;
}

void SetUnloadedIconDimming(views::View& browser_view,
                            bool tabs,
                            bool essentials) {
  const int dimming =
      (tabs ? kDimTabs : 0) | (essentials ? kDimEssentials : 0);
  if (browser_view.GetProperty(kUnloadedIconDimmingKey) == dimming) {
    return;
  }
  browser_view.SetProperty(kUnloadedIconDimmingKey, dimming);
  browser_view.SchedulePaint();
  RepaintWithLayers(browser_view);
}

bool DimsUnloadedEssentials(const views::View& view) {
  return GetUnloadedIconDimming(view) & kDimEssentials;
}

}  // namespace zelium
