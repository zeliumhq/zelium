// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/tabs/zelium/strip_motion.h"

#include <algorithm>
#include <cmath>
#include <optional>

#include "base/functional/bind.h"
#include "base/location.h"
#include "base/memory/weak_ptr.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "chrome/browser/ui/views/tabs/common/tab_collection_animating_layout_manager.h"
#include "chrome/browser/ui/views/tabs/zelium/hooks/tab_strip_hooks.h"
#include "ui/base/class_property.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/slide_animation.h"
#include "ui/gfx/animation/tween.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/layout/proposed_layout.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"

namespace zelium {

namespace {

// How long the rows take to come to rest. Tabs closed in a row wait for the
// next row to slide under the pointer, so it stays short. kFoldDuration in
// workspace_strip_internal.h follows it.
constexpr base::TimeDelta kSpringDuration = base::Milliseconds(200);

// Set on a widget's root view while a hover refresh is posted for it, which
// coalesces the calls of the several layouts of one pass into one refresh.
DEFINE_UI_CLASS_PROPERTY_KEY(bool, kHoverRefreshPendingKey, false)

void RefreshHover(base::WeakPtr<views::Widget> widget) {
  // The first move hovers the row under the pointer, which then lays out its
  // close button. The second one reaches that button, which lights up. The
  // flag stays set until the end, so the layout in between posts no refresh.
  // A handler of the moves may close the widget, hence the checks.
  if (!widget) {
    return;
  }
  widget->SynthesizeMouseMoveEvent();
  if (!widget) {
    return;
  }
  widget->LayoutRootViewIfNecessary();
  if (!widget) {
    return;
  }
  widget->SynthesizeMouseMoveEvent();
  if (!widget) {
    return;
  }
  widget->GetRootView()->ClearProperty(kHoverRefreshPendingKey);
}

}  // namespace

void SortRowsByY(views::ProposedLayout& layout) {
  std::stable_sort(
      layout.child_layouts.begin(), layout.child_layouts.end(),
      [](const views::ChildLayout& lhs, const views::ChildLayout& rhs) {
        const int lhs_midpoint = lhs.bounds.y() + lhs.bounds.height() / 2;
        const int rhs_midpoint = rhs.bounds.y() + rhs.bounds.height() / 2;
        return lhs_midpoint < rhs_midpoint;
      });
}

void MoveClosingRowTarget(const views::ProposedLayout& start,
                          const views::ProposedLayout& target,
                          const views::View* row,
                          gfx::Rect& target_bounds) {
  // Where the run of closing rows being walked starts, and whether `row` is
  // one of them.
  std::optional<int> run_y;
  bool row_in_run = false;
  // How far the bottom of the last row that stays moves.
  std::optional<int> prev_offset;
  for (const views::ChildLayout& start_layout : start.child_layouts) {
    const views::View* const view = start_layout.child_view;
    // A row not shown, such as a tab of a workspace out of sight, has no
    // height and lies where the rows shown before it end, which may be
    // between two rows of the column in sight. It moves up with a row that
    // closes before it, and as the row before a closing one it would take
    // that one up over the row above.
    if (view->GetProperty(kIgnoredByAnimatingBoundsCalculationsKey) ||
        !start_layout.visible) {
      continue;
    }
    const views::ChildLayout* const target_layout = target.GetLayoutFor(view);
    if (!target_layout) {
      run_y = run_y.value_or(start_layout.bounds.y());
      row_in_run |= view == row;
      continue;
    }
    if (row_in_run) {
      // The run moves as far as the row before it. A run at the top of the
      // container doesn't slide down onto the next row, over the rows added
      // above that one (a group's tabs when it is ungrouped): it shrinks
      // where it starts.
      target_bounds.set_y(prev_offset
                              ? *run_y + *prev_offset
                              : std::min(target_layout->bounds.y(), *run_y));
      return;
    }
    run_y.reset();
    prev_offset =
        target_layout->bounds.bottom() - start_layout.bounds.bottom();
  }
  // No row stays after the run.
  if (row_in_run) {
    target_bounds.set_y(*run_y + prev_offset.value_or(0));
  }
}

void PrepareStripSpring(gfx::SlideAnimation& animation) {
  animation.SetTweenType(gfx::Tween::LINEAR);
  animation.SetSlideDuration(
      gfx::Animation::RichAnimationDuration(kSpringDuration));
}

double SpringProgress(const gfx::Animation& animation) {
  // x = 1 - (1 + wt) e^-wt. The time ends at wt = 7.5, where under half a
  // percent of the way is left, which the division takes up.
  constexpr double kEnd = 7.5;
  const auto position = [](double wt) {
    return 1.0 - (1.0 + wt) * std::exp(-wt);
  };
  return std::clamp(
      position(kEnd * animation.GetCurrentValue()) / position(kEnd), 0.0, 1.0);
}

void RefreshHoverAfterLayout(views::View* host) {
  views::Widget* const widget = host->GetWidget();
  if (!widget || widget->GetRootView()->GetProperty(kHoverRefreshPendingKey) ||
      !host->IsMouseHovered()) {
    return;
  }
  widget->GetRootView()->SetProperty(kHoverRefreshPendingKey, true);
  // A posted task runs after the whole pass, when the containers inside
  // `host` are laid out as well.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&RefreshHover, widget->GetWeakPtr()));
}

}  // namespace zelium
