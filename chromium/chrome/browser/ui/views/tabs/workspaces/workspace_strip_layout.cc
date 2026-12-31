// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

// The rows of the unpinned tabs' container in the workspaces' columns:
// WorkspaceColumns, the column of a row and how far a switch moved it, and
// the rows of collapsed pinned tabs, which fold away. Part of the workspace
// strip, see workspace_strip_internal.h.

#include "chrome/browser/ui/views/tabs/workspaces/workspace_strip_internal.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "base/auto_reset.h"
#include "base/logging.h"
#include "base/time/time.h"
#include "chrome/browser/ui/tabs/workspaces/workspace_model.h"
#include "chrome/browser/ui/views/frame/zelium/tab_rows.h"
#include "chrome/browser/ui/views/tabs/common/split_tab_view.h"
#include "chrome/browser/ui/views/tabs/common/tab_group_view.h"
#include "chrome/browser/ui/views/tabs/common/tab_strip_collection_controller.h"
#include "chrome/browser/ui/views/tabs/common/tab_strip_utils.h"
#include "chrome/browser/ui/views/tabs/common/tab_view.h"
#include "chrome/browser/ui/views/tabs/common/unpinned_tab_container_view.h"
#include "chrome/browser/ui/views/tabs/workspaces/workspace_strip.h"
#include "chrome/browser/ui/views/tabs/workspaces/workspace_strip_views.h"
#include "components/tabs/public/tab_interface.h"
#include "ui/base/class_property.h"
#include "ui/compositor/layer.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/slide_animation.h"
#include "ui/gfx/animation/tween.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/layout/proposed_layout.h"
#include "ui/views/view.h"
#include "ui/views/view_tracker.h"
#include "ui/views/view_utils.h"

namespace zelium::workspace_strip_internal {

namespace {

const TabView* FindFirstTabView(const views::View* view) {
  if (const auto* const tab_view = views::AsViewClass<TabView>(view)) {
    return tab_view->collection_node() ? tab_view : nullptr;
  }
  for (const views::View* const child : view->children()) {
    if (const TabView* const found = FindFirstTabView(child)) {
      return found;
    }
  }
  return nullptr;
}

}  // namespace

const tabs::TabInterface* GetRowTab(const views::View* row) {
  if (!views::IsViewClass<TabView>(row) &&
      !views::IsViewClass<SplitTabView>(row) &&
      !views::IsViewClass<TabGroupView>(row)) {
    return nullptr;
  }
  const TabView* const tab_view = FindFirstTabView(row);
  return tab_view ? tab_view->GetTabInterface() : nullptr;
}

}  // namespace zelium::workspace_strip_internal

namespace zelium {

using workspace_strip_internal::GetRowTab;
using workspace_strip_internal::kFoldDuration;
using workspace_strip_internal::kHeaderHeight;

namespace {

constexpr int kLineHeight = 22;
// The gap below a row in the container's layout, kTabVerticalPadding there.
constexpr int kRowGap = 2;
// Rows of collapsed pinned tabs fade over Zen's 180 ms while they fold.
constexpr base::TimeDelta kFoldFadeDuration = base::Milliseconds(180);

// Set on the rows of collapsed pinned tabs while they fold away.
DEFINE_UI_CLASS_PROPERTY_KEY(bool, kWorkspaceRowFoldingKey, false)

}  // namespace

// The rows of collapsed pinned tabs.

bool WorkspaceStrip::IsRowFolded(const views::View* row) const {
  // A single workspace has no header to unfold its pins. Its layout never
  // needs to search a row or group for the tab to check for a fold.
  if (!model_ || model_->workspaces().size() < 2) {
    return false;
  }
  const tabs::TabInterface* const tab = GetRowTab(row);
  if (!tab || !model_->IsPinned(tab)) {
    return false;
  }
  const std::string id = model_->GetWorkspaceOf(tab);
  const Workspace* const workspace = model_->Find(id);
  if (!workspace || !workspace->pins_collapsed) {
    return false;
  }
  const tabs::TabInterface* const shown = model_->GetLastActiveTab(id);
  return !shown || !RowHasTab(row, shown);
}

// static
bool WorkspaceStrip::RowHasTab(const views::View* view,
                               const tabs::TabInterface* tab) {
  if (const auto* const tab_view = views::AsViewClass<TabView>(view)) {
    return tab_view->collection_node() && tab_view->GetTabInterface() == tab;
  }
  return std::ranges::any_of(view->children(),
                             [tab](const views::View* child) {
                               return RowHasTab(child, tab);
                             });
}

void WorkspaceStrip::UpdateFold() {
  UnpinnedTabContainerView* const container = GetContainer();
  if (!model_ || !container) {
    return;
  }
  std::vector<views::View*> folding;
  std::vector<views::View*> unfolding;
  std::set<tabs::TabHandle> rows;
  std::set<tabs::TabHandle> folded_rows;
  for (views::View* const row : container->children()) {
    const tabs::TabInterface* const tab = GetRowTab(row);
    if (!tab) {
      continue;
    }
    const tabs::TabHandle handle = tab->GetHandle();
    const bool folded = IsRowFolded(row);
    rows.insert(handle);
    if (folded) {
      folded_rows.insert(handle);
    }
    if (rows_.contains(handle) && folded != folded_rows_.contains(handle)) {
      (folded ? folding : unfolding).push_back(row);
    }
  }
  rows_ = std::move(rows);
  folded_rows_ = std::move(folded_rows);

  std::optional<base::AutoReset<bool>> animate_layout;
  if ((!folding.empty() || !unfolding.empty()) &&
      gfx::Animation::ShouldRenderRichAnimation()) {
    StartFold(folding, unfolding);
    if (TabStripCollectionController* const controller =
            GetCollectionController()) {
      animate_layout.emplace(controller->ScopedAnimateLayout());
    }
  }
  container->InvalidateLayout();
}

// static
void WorkspaceStrip::SetOpacity(const Rows& rows, double opacity) {
  for (const auto& tracker : rows) {
    if (views::View* const row = tracker->view(); row && row->layer()) {
      row->layer()->SetOpacity(static_cast<float>(opacity));
    }
  }
}

void WorkspaceStrip::StartFold(const std::vector<views::View*>& folding,
                               const std::vector<views::View*>& unfolding) {
  FinishFold(/*relayout=*/false);
  for (views::View* const row : folding) {
    row->SetProperty(kWorkspaceRowFoldingKey, true);
    AcquireViewLayer(row);
    folding_rows_.push_back(std::make_unique<views::ViewTracker>(row));
  }
  for (views::View* const row : unfolding) {
    AcquireViewLayer(row);
    unfolding_rows_.push_back(std::make_unique<views::ViewTracker>(row));
  }
  SetOpacity(unfolding_rows_, 0);
  fold_.Reset(0);
  fold_.Show();
}

void WorkspaceStrip::FinishFold(bool relayout) {
  for (Rows* rows : {&folding_rows_, &unfolding_rows_}) {
    for (const auto& tracker : *rows) {
      views::View* const row = tracker->view();
      if (!row) {
        continue;
      }
      if (row->GetProperty(kWorkspaceRowFoldingKey)) {
        row->ClearProperty(kWorkspaceRowFoldingKey);
        if (relayout && row->parent()) {
          row->parent()->InvalidateLayout();
        }
      }
      if (row->layer()) {
        row->layer()->SetOpacity(1);
      }
      ReleaseViewLayer(row);
    }
    rows->clear();
  }
}

void WorkspaceStrip::FadeFoldingRows() {
  // Zen fades the rows as they shrink, and in as they grow.
  const double fade = std::min(
      1.0, fold_.GetCurrentValue() * (kFoldDuration / kFoldFadeDuration));
  const double value =
      gfx::Tween::CalculateValue(gfx::Tween::EASE_IN_OUT, fade);
  SetOpacity(folding_rows_, 1 - value);
  SetOpacity(unfolding_rows_, value);
}

// The rows in the workspaces' columns.

bool IsRowInShownWorkspace(const views::View* child) {
  WorkspaceStrip* const strip = WorkspaceStrip::For(child);
  WorkspaceModel* const model = strip ? strip->model() : nullptr;
  const tabs::TabInterface* const tab = model ? GetRowTab(child) : nullptr;
  return !tab || model->IsTabIn(tab, model->active_id());
}

bool IsWorkspaceRowFolding(const views::View* row) {
  return row->GetProperty(kWorkspaceRowFoldingKey);
}

std::optional<int> GetWorkspaceRowXOffset(const views::View* row) {
  WorkspaceStrip* const strip = WorkspaceStrip::For(row);
  if (!strip || !strip->model()) {
    return 0;
  }
  const tabs::TabInterface* const tab = GetRowTab(row);
  if (!tab) {
    return std::nullopt;
  }
  // A dragged row the strip carries stays under the pointer, as the layout
  // keeps it (WorkspaceColumns::XOffset()).
  if (strip->IsLiftedRow(row)) {
    return 0;
  }
  const std::optional<int> column =
      strip->ColumnOfWorkspace(strip->model()->GetWorkspaceOf(tab));
  return column ? std::make_optional(strip->XOffset(*column)) : std::nullopt;
}

float GetWorkspaceRowSlideX(const views::View* row) {
  WorkspaceStrip* const strip = WorkspaceStrip::For(row);
  return strip ? strip->GetRowSlideX(row) : 0.0f;
}

struct WorkspaceColumns::Column {
  std::string id;
  int y = 0;
  bool creating = false;
  bool header_done = false;
  bool line_done = false;
  // Whether the line shows once the column has unpinned tabs: with one
  // workspace, only under pinned tabs of its own.
  bool line_shows = false;
  int line_y = -1;
  int new_tab_y = -1;
  bool has_unpinned = false;
};

WorkspaceColumns::WorkspaceColumns(const views::View& container,
                                   int x,
                                   int width)
    : x_(x), width_(width) {
  WorkspaceStrip* const strip = WorkspaceStrip::For(&container);
  if (!strip || !strip->model()) {
    return;
  }
  strip_ = strip;
  for (const std::string* id : {&strip->primary(), &strip->secondary()}) {
    if (id->empty()) {
      continue;
    }
    Column column;
    column.id = *id;
    column.line_shows = strip->model()->workspaces().size() >= 2 ||
                        strip->model()->HasPinnedTabs(*id);
    columns_.push_back(std::move(column));
  }
  if (columns_.empty()) {
    strip_ = nullptr;
    return;
  }
  // With one workspace its header, the name "Space" over the tabs, says
  // nothing; it shows once there is a second (docs/workspaces.md).
  header_height_ =
      strip->model()->workspaces().size() >= 2 ? kHeaderHeight : 0;
  new_tab_ = !strip->ShowsNewTab()       ? NewTabPlace::kNone
             : strip->IsNewTabAtBottom() ? NewTabPlace::kBottom
                                         : NewTabPlace::kTop;
  // Pages come after a layout, when a workspace is new.
  for (Column& column : columns_) {
    const auto* page = strip_->FindPage(column.id);
    if (!page) {
      strip_->SchedulePages();
    } else if (page->form) {
      // Keep any tabs opened during creation above the form.
      column.creating = true;
      column.header_done = true;
      column.line_done = true;
    }
  }
}

WorkspaceColumns::~WorkspaceColumns() = default;

std::optional<int> WorkspaceColumns::ColumnOf(const views::View* child) const {
  if (!strip_) {
    return 0;
  }
  const tabs::TabInterface* const tab = GetRowTab(child);
  if (!tab) {
    return std::nullopt;
  }
  // A row the strip carries shows in the column going away, with room only
  // when it came from there (NextRowY()).
  if (strip_->IsLiftedRow(child)) {
    return 0;
  }
  const std::string workspace = strip_->model()->GetWorkspaceOf(tab);
  VLOG(2) << "workspaces: row " << child->GetClassName() << " in '"
          << workspace << "', columns " << columns_.size() << " primary '"
          << strip_->primary() << "'";
  for (size_t i = 0; i < columns_.size(); ++i) {
    if (columns_[i].id == workspace) {
      return static_cast<int>(i);
    }
  }
  return std::nullopt;
}

bool WorkspaceColumns::IsRowFolded(const views::View* child) const {
  return strip_ && strip_->IsRowFolded(child);
}

int WorkspaceColumns::NextRowY(int index, const views::View* child) {
  Column& column = columns_[index];
  // Below the separator only a row carried between workspaces needs its tab.
  const bool lifted = strip_->IsLiftedRow(child);
  const tabs::TabInterface* const tab =
      lifted || !column.line_done ? GetRowTab(child) : nullptr;
  skip_room_ =
      tab && lifted && strip_->model()->GetWorkspaceOf(tab) != column.id;
  if (skip_room_) {
    return column.y;
  }
  if (!column.header_done) {
    column.header_done = true;
    column.y += header_height_;
  }
  const bool pinned = tab && strip_->model()->IsPinned(tab);
  if (!pinned && !column.line_done) {
    // The line shows once the workspace has an unpinned tab, as in Zen; the
    // "New Tab" row always, here when it is over the tabs. A hidden line
    // takes no room: the first tab is as close under the Essentials as the
    // first pinned tab would be.
    column.line_done = true;
    column.has_unpinned = true;
    column.line_y = column.y;
    if (column.line_shows) {
      column.y += kLineHeight;
    }
    if (new_tab_ == NewTabPlace::kTop) {
      column.new_tab_y = column.y;
      column.y += GetTabRowViewHeight() + kRowGap;
    }
  }
  return column.y;
}

int WorkspaceColumns::XOffset(int column, const views::View* child) const {
  if (!strip_ || (child && strip_->IsLiftedRow(child))) {
    return 0;
  }
  return strip_->XOffset(column);
}

void WorkspaceColumns::AddRow(int column, int height) {
  if (std::exchange(skip_room_, false)) {
    return;
  }
  columns_[column].y += height;
}

int WorkspaceColumns::Finish(views::ProposedLayout& layout) {
  int height = 0;
  for (size_t i = 0; i < columns_.size(); ++i) {
    Column& column = columns_[i];
    if (!column.header_done) {
      column.header_done = true;
      column.y += header_height_;
    }
    if (!column.line_done) {
      // Without unpinned tabs the line takes no room, the "New Tab" row does.
      column.line_done = true;
      column.line_y = column.y;
      if (new_tab_ == NewTabPlace::kTop) {
        column.new_tab_y = column.y;
        column.y += GetTabRowViewHeight() + kRowGap;
      }
    }
    if (new_tab_ == NewTabPlace::kBottom && !column.creating) {
      column.new_tab_y = column.y;
      column.y += GetTabRowViewHeight() + kRowGap;
    }
    height = std::max(height, column.y);
  }
  if (!strip_) {
    return height;
  }
  strip_->set_pin_line_y(columns_.size() == 1 && columns_[0].line_y >= 0
                             ? std::make_optional(columns_[0].line_y +
                                                  kLineHeight / 2)
                             : std::nullopt);
  for (const Workspace& workspace : strip_->model()->workspaces()) {
    WorkspaceStrip::Page* const page = strip_->FindPage(workspace.id);
    if (!page || !page->header) {
      continue;
    }
    auto it = std::ranges::find(columns_, workspace.id, &Column::id);
    if (it == columns_.end()) {
      if (page->form) {
        layout.child_layouts.emplace_back(page->form.get(), false,
                                          gfx::Rect());
      }
      layout.child_layouts.emplace_back(page->header.get(), false, gfx::Rect());
      layout.child_layouts.emplace_back(page->line.get(), false, gfx::Rect());
      layout.child_layouts.emplace_back(page->new_tab.get(), false,
                                        gfx::Rect());
      continue;
    }
    const int x = x_ + XOffset(static_cast<int>(it - columns_.begin()));
    if (page->form) {
      // Place the card just above the footer. If the rows need more
      // room, let the column scroll instead of covering them.
      constexpr int kMaxCardWidth = 304;
      constexpr int kGap = 8;
      const int width = std::min(width_, kMaxCardWidth);
      const int card_height = page->form->CardHeight(width);
      const int bottom = std::max(strip_->GetViewportHeight(),
                                  it->y + kGap + card_height);
      const gfx::Rect card(x + width_ - width, bottom - card_height, width,
                           card_height);
      layout.child_layouts.emplace_back(page->header.get(), false, gfx::Rect());
      layout.child_layouts.emplace_back(page->line.get(), false, gfx::Rect());
      layout.child_layouts.emplace_back(page->new_tab.get(), false,
                                        gfx::Rect());
      layout.child_layouts.emplace_back(page->form.get(), true, card);
      height = std::max(height, bottom);
      continue;
    }
    layout.child_layouts.emplace_back(page->header.get(), header_height_ > 0,
                                      gfx::Rect(x, 0, width_, header_height_));
    // With one workspace the line parts its pinned tabs from the others
    // only: under the Essentials alone it parted nothing the gap doesn't
    // (docs/workspaces.md).
    const bool line = it->has_unpinned && it->line_shows;
    layout.child_layouts.emplace_back(
        page->line.get(), line,
        gfx::Rect(x, it->line_y, width_, line ? kLineHeight : 0));
    const bool new_tab = new_tab_ != NewTabPlace::kNone;
    layout.child_layouts.emplace_back(
        page->new_tab.get(), new_tab,
        gfx::Rect(x, std::max(0, it->new_tab_y), width_,
                  new_tab ? GetTabRowViewHeight() : 0));
  }
  return height;
}

}  // namespace zelium
