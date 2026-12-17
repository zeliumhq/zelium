// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/tabs/essentials/essentials_grid.h"

#include <algorithm>
#include <memory>
#include <utility>
#include <vector>

#include "base/memory/raw_ref.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "cc/paint/paint_flags.h"
#include "cc/paint/path_effect.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/essentials/essentials_util.h"
#include "chrome/browser/ui/layout_constants.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/zelium/tab_rows.h"
#include "chrome/browser/ui/views/tabs/common/pinned_tab_container_view.h"
#include "chrome/browser/ui/views/tabs/common/split_tab_view.h"
#include "chrome/browser/ui/views/tabs/common/tab_drag_handler.h"
#include "chrome/browser/ui/views/tabs/common/tab_view.h"
#include "chrome/browser/ui/views/tabs/dragging/drag_session_data.h"
#include "chrome/browser/ui/views/tabs/dragging/tab_drag_controller.h"
#include "chrome/browser/ui/views/tabs/zelium/hooks/tab_strip_hooks.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/class_property.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/cascading_property.h"
#include "ui/views/layout/layout_types.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"
#include "ui/views/zelium_squircle.h"

namespace zelium {

namespace {

// The drop slot: a dashed accent outline around a faint accent fill.
constexpr SkAlpha kDropSlotFillAlpha = 0x1A;    // 10%
constexpr SkAlpha kDropSlotStrokeAlpha = 0xB3;  // 70%
// The dashed outlines of the drop slot and of the full grid.
constexpr float kDashedStrokeWidth = 1.5f;
constexpr float kDashIntervals[] = {4.0f, 3.0f};
constexpr int kDashIntervalCount = 2;
// How far the full grid's outline is drawn outside its tiles.
constexpr float kFullGridOutlineOffset = 4.0f;
// How often to check whether a refused drag has ended over the grid, which
// nothing reports.
constexpr base::TimeDelta kDragEndPollInterval = base::Milliseconds(100);

int GetTileCornerRadius(const views::View& view,
                        tabs::VerticalTabStripCollapseState collapse_state) {
  return collapse_state == tabs::VerticalTabStripCollapseState::kCollapsed
             ? GetLayoutConstant(LayoutConstant::kVerticalTabCornerRadius)
             : GetEssentialTileExpandedCornerRadius(view);
}

// Returns the cells each child of a pinned container takes: two for a split,
// one for a tab, none for anything else.
std::vector<int> GetItemSlots(const views::View& host) {
  std::vector<int> item_slots;
  for (const views::View* child : host.children()) {
    if (views::IsViewClass<SplitTabView>(child)) {
      item_slots.push_back(2);
    } else if (views::IsViewClass<TabView>(child)) {
      item_slots.push_back(1);
    }
  }
  return item_slots;
}

cc::PaintFlags GetDashedStrokeFlags(SkColor color) {
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setStyle(cc::PaintFlags::kStroke_Style);
  flags.setStrokeWidth(kDashedStrokeWidth);
  flags.setColor(color);
  flags.setPathEffect(
      cc::PathEffect::MakeDash(kDashIntervals, kDashIntervalCount, 0));
  return flags;
}

// The state of an Essentials grid that its layout and drags produce, and its
// painting reads.
class EssentialsGridController {
 public:
  explicit EssentialsGridController(PinnedTabContainerView& container)
      : container_(container) {}
  EssentialsGridController(const EssentialsGridController&) = delete;
  EssentialsGridController& operator=(const EssentialsGridController&) =
      delete;
  ~EssentialsGridController() = default;

  tabs::VerticalTabStripCollapseState collapse_state() const {
    return collapse_state_;
  }
  const std::vector<gfx::Rect>& drop_slots() const { return drop_slots_; }
  bool refusing_drag() const { return refusing_drag_; }

  void OnLaidOut(tabs::VerticalTabStripCollapseState collapse_state,
                 std::vector<gfx::Rect> drop_slots) {
    if (collapse_state == collapse_state_ && drop_slots == drop_slots_) {
      return;
    }
    collapse_state_ = collapse_state;
    drop_slots_ = std::move(drop_slots);
    container_->SchedulePaint();
  }

  void SetRefusingDrag(bool refusing) {
    if (!refusing) {
      drag_end_timer_.Stop();
    } else if (!drag_end_timer_.IsRunning()) {
      drag_end_timer_.Start(FROM_HERE, kDragEndPollInterval, this,
                            &EssentialsGridController::CheckDragEnded);
    }
    if (refusing == refusing_drag_) {
      return;
    }
    refusing_drag_ = refusing;
    container_->SchedulePaint();
  }

 private:
  void CheckDragEnded() {
    if (!container_->IsDragging()) {
      SetRefusingDrag(false);
    }
  }

  const raw_ref<PinnedTabContainerView> container_;
  tabs::VerticalTabStripCollapseState collapse_state_ =
      tabs::VerticalTabStripCollapseState::kExpanded;
  std::vector<gfx::Rect> drop_slots_;
  bool refusing_drag_ = false;
  base::RepeatingTimer drag_end_timer_;
};

}  // namespace

}  // namespace zelium

DEFINE_UI_CLASS_PROPERTY_TYPE(zelium::EssentialsGridController*)

namespace zelium {

namespace {

DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(EssentialsGridController,
                                   kEssentialsGridControllerKey)

EssentialsGridController* GetGridController(const views::View* view) {
  return view ? view->GetProperty(kEssentialsGridControllerKey) : nullptr;
}

// Paints what lies between and around the tiles: the drop slot, the full
// grid's outline, and the icon-only strip's separator from the tabs.
class EssentialsGridBackground : public views::Background {
 public:
  void Paint(gfx::Canvas* canvas, views::View* view) const override {
    auto* const container = views::AsViewClass<PinnedTabContainerView>(view);
    const EssentialsGridController* const controller =
        GetGridController(container);
    const ui::ColorProvider* const color_provider = view->GetColorProvider();
    if (!controller || !color_provider || view->children().empty()) {
      return;
    }
    const tabs::VerticalTabStripCollapseState collapse_state =
        controller->collapse_state();
    const float tile_radius = GetTileCornerRadius(*view, collapse_state);

    // A hairline under the single column, as wide as its tiles.
    if (collapse_state == tabs::VerticalTabStripCollapseState::kCollapsed) {
      gfx::Rect separator = view->GetContentsBounds();
      separator.set_y(view->height() - 1);
      separator.set_height(1);
      canvas->FillRect(separator, color_provider->GetColor(
                                      kColorToolbarContentAreaSeparator));
    }

    if (controller->refusing_drag()) {
      // Concentric with the tiles' corners, in the corner style's shape.
      views::SquircleRect outline(gfx::RectF(view->GetContentsBounds()),
                                  tile_radius);
      outline.Inset(-(kFullGridOutlineOffset + kDashedStrokeWidth / 2));
      outline.Draw(*canvas,
                   GetDashedStrokeFlags(color_provider->GetColor(
                       ui::kColorAlertHighSeverity)));
      return;
    }

    if (!container->IsDragging()) {
      return;
    }
    const SkColor accent = views::GetCascadingAccentColor(view);
    for (const gfx::Rect& slot : controller->drop_slots()) {
      // A tile's shape, in by half the stroke. Square at a radius of 0, which
      // the sidebar's is at a small Corner Radius setting.
      views::SquircleRect shape(gfx::RectF(view->GetMirroredRect(slot)),
                                tile_radius);
      shape.Inset(kDashedStrokeWidth / 2);
      cc::PaintFlags fill_flags;
      fill_flags.setAntiAlias(true);
      fill_flags.setColor(SkColorSetA(accent, kDropSlotFillAlpha));
      shape.Draw(*canvas, fill_flags);
      shape.Draw(*canvas, GetDashedStrokeFlags(
                              SkColorSetA(accent, kDropSlotStrokeAlpha)));
    }
  }
};

}  // namespace

int GetEssentialsMaxColumns(int row_width) {
  const int gap = GetEssentialsExpandedGap();
  const int fit = (row_width + gap) / (kEssentialTileMinWidth + gap);
  const int squeezed_fit =
      std::max(1, (row_width + gap) / (kEssentialTileSqueezedWidth + gap));
  return std::clamp(fit, std::min(kEssentialsMinColumns, squeezed_fit),
                    kEssentialsMaxColumns);
}

int GetEssentialsColumns(base::span<const int> item_slots, int max_columns) {
  max_columns = std::max(1, max_columns);
  int cells = 0;
  for (const int slots : item_slots) {
    cells += slots;
  }
  if (cells == 0) {
    return 1;
  }
  const int rows = (cells + max_columns - 1) / max_columns;
  int columns = (cells + rows - 1) / rows;
  while (columns < max_columns &&
         GetEssentialsRows(item_slots, columns) > rows) {
    ++columns;
  }
  return columns;
}

int GetEssentialsRows(base::span<const int> item_slots, int columns) {
  if (item_slots.empty()) {
    return 0;
  }
  int rows = 1;
  int used_cells = 0;
  for (const int slots : item_slots) {
    if (used_cells > 0 && used_cells + slots > columns) {
      ++rows;
      used_cells = 0;
    }
    used_cells += slots;
  }
  return rows;
}

bool HasEssentialsTiles(const views::View* container) {
  return GetGridController(container) && !GetItemSlots(*container).empty();
}

int GetEssentialsBottomPadding(const views::View* container,
                               bool collapsed,
                               int helium_padding) {
  if (collapsed || !HasEssentialsTiles(container)) {
    return helium_padding;
  }
  return std::max(0, GetEssentialsExpandedGap() -
                         container->GetInsets().bottom() -
                         GetTabRowFillInsetTop());
}

int GetEssentialsGridHeight(int rows) {
  return rows > 0 ? rows * GetEssentialTileExpandedHeight() +
                        (rows - 1) * GetEssentialsExpandedGap()
                  : 0;
}

int GetEssentialsExpandedGap() {
  return GetEssentialTileExpandedGap();
}

int GetEssentialsGridGap(tabs::VerticalTabStripCollapseState collapse_state) {
  return collapse_state == tabs::VerticalTabStripCollapseState::kCollapsed
             ? kEssentialsCollapsedGap
             : GetEssentialsExpandedGap();
}

int GetEssentialsGridMinimumHeight(
    const views::View& host,
    tabs::VerticalTabStripCollapseState collapse_state,
    int helium_min_height) {
  if (!GetGridController(&host) ||
      collapse_state != tabs::VerticalTabStripCollapseState::kExpanded ||
      host.width() <= 0) {
    return helium_min_height;
  }
  const std::vector<int> item_slots = GetItemSlots(host);
  const gfx::Insets insets = host.GetInsets();
  const int columns = GetEssentialsColumns(
      item_slots, GetEssentialsMaxColumns(host.width() - insets.width()));
  const int rows = GetEssentialsRows(item_slots, columns);
  if (rows == 0) {
    return helium_min_height;
  }
  return std::max(helium_min_height,
                  GetEssentialsGridHeight(rows) + insets.height());
}

void InstallEssentialsGrid(PinnedTabContainerView& container) {
  container.SetBorder(
      views::CreateEmptyBorder(gfx::Insets(kEssentialsGridInset)));
  container.SetBackground(std::make_unique<EssentialsGridBackground>());
  container.SetProperty(kEssentialsGridControllerKey,
                        std::make_unique<EssentialsGridController>(container));
}

void OnEssentialsGridLaidOut(const PinnedTabContainerView& container,
                             const views::SizeBounds& size_bounds,
                             tabs::VerticalTabStripCollapseState collapse_state,
                             std::vector<gfx::Rect> drop_slots) {
  EssentialsGridController* const controller = GetGridController(&container);
  if (!controller || !size_bounds.width().is_bounded() ||
      size_bounds.width().value() != container.width()) {
    return;
  }
  controller->OnLaidOut(collapse_state, std::move(drop_slots));
}

bool WouldOverfillEssentials(TabDragHandler& drag_handler) {
  TabDragController* const drag_controller = drag_handler.GetDragController();
  const TabStripModel* const model = drag_handler.GetTabStripModel();
  if (!drag_controller || !model) {
    return false;
  }

  // Only tabs that weren't Essentials when the drag started can add tiles; the
  // ones the hover already pinned are counted as existing Essentials by the
  // shared rule, which counts the profile's tiles with a split as one tile.
  std::vector<tabs::TabInterface*> added;
  for (const TabDragData& data :
       drag_controller->GetSessionData().tab_drag_data_) {
    if (data.is_group_header || !data.contents || data.pinned_at_start) {
      continue;
    }
    const int index = model->GetIndexOfWebContents(data.contents);
    if (index != TabStripModel::kNoTab) {
      added.push_back(model->GetTabAtIndex(index));
    }
  }
  return !added.empty() && WouldExceedEssentialsLimit(*model, added);
}

bool AcceptEssentialsDrag(PinnedTabContainerView* container,
                          TabDragHandler& drag_handler,
                          bool over_container) {
  EssentialsGridController* const controller = GetGridController(container);
  if (!controller) {
    return over_container;
  }
  const bool refuse = over_container && WouldOverfillEssentials(drag_handler);
  controller->SetRefusingDrag(refuse);
  return over_container && !refuse;
}

}  // namespace zelium
