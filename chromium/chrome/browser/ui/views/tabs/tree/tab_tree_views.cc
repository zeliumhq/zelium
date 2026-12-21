// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/tabs/tree/tab_tree_views.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

#include "base/auto_reset.h"
#include "base/callback_list.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/i18n/rtl.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/numerics/safe_conversions.h"
#include "base/scoped_multi_source_observation.h"
#include "base/scoped_observation.h"
#include "base/strings/string_number_conversions.h"
#include "base/time/time.h"
#include "cc/paint/paint_flags.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/layout_constants.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/tree/tab_tree_model.h"
#include "chrome/browser/ui/tabs/workspaces/empty_tab.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/tabs/common/split_tab_view.h"
#include "chrome/browser/ui/views/tabs/common/tab_collection_node.h"
#include "chrome/browser/ui/views/tabs/common/tab_group_view.h"
#include "chrome/browser/ui/views/tabs/common/tab_strip_collection_controller.h"
#include "chrome/browser/ui/views/tabs/common/tab_strip_utils.h"
#include "chrome/browser/ui/views/tabs/common/tab_strip_view.h"
#include "chrome/browser/ui/views/tabs/common/tab_view.h"
#include "chrome/browser/ui/views/tabs/common/unpinned_tab_container_view.h"
#include "chrome/browser/ui/views/tabs/shared/tab_strip_types.h"
#include "chrome/browser/ui/views/tabs/workspaces/workspace_strip.h"
#include "chrome/browser/ui/views/tabs/zelium/hooks/tab_strip_hooks.h"
#include "components/tabs/public/tab_collection.h"
#include "components/tabs/public/tab_collection_types.h"
#include "components/tabs/public/tab_interface.h"
#include "third_party/skia/include/core/SkPathBuilder.h"
#include "ui/base/class_property.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/compositor/layer.h"
#include "ui/events/event.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/animation_container.h"
#include "ui/gfx/animation/animation_delegate.h"
#include "ui/gfx/animation/slide_animation.h"
#include "ui/gfx/animation/tween.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/font.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/transform.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/gfx/text_utils.h"
#include "ui/views/animation/animation_delegate_views.h"
#include "ui/views/background.h"
#include "ui/views/layout/proposed_layout.h"
#include "ui/views/view.h"
#include "ui/views/view_observer.h"
#include "ui/views/view_tracker.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"

namespace zelium {

namespace {

// Gap between vertical tab strip rows, see
// unpinned_tab_container_view_vertical_layout.cc.
constexpr int kRowGap = 2;
// How far the click target of a parent's favicon reaches past it.
constexpr int kToggleTargetOutset = 4;
// Sideways pointer travel moves dragged tabs a level in or out per tree indent,
// so the row follows the pointer; each level comes this many DIP early.
constexpr int kDragLevelSlack = 4;

// Where the pointer was pressed for the current tab drag. Only one tab drag
// runs at a time.
int g_drag_origin_x = 0;
// The strip the drag last started in, only compared. When the tabs move to
// another window, sideways travel counts from where they arrived, and the
// pointer still heading on the way it came in doesn't change their level.
uintptr_t g_drag_strip = 0;
bool g_reset_drag_origin = false;
bool g_drag_arriving = false;
int g_drag_last_x = 0;
// The way the pointer came in: -1 leftward, 1 rightward, 0 not known yet.
int g_drag_arrival_direction = 0;
base::TimeTicks g_drag_arrival_time;
// How long the pointer's way in counts as arriving, and how far it has to
// move sideways to set the way in.
constexpr base::TimeDelta kDragArrivalTime = base::Milliseconds(300);
constexpr int kDragArrivalSlop = 3;

// Returns the tab a vertical tab strip row stands for: the tab of a TabView,
// or the first tab of a split.
const tabs::TabInterface* GetRowTab(const views::View* row) {
  const TabCollectionNode* node = nullptr;
  const tabs::TabInterface* tab = nullptr;
  if (const auto* tab_view = views::AsViewClass<TabView>(row)) {
    node = tab_view->collection_node();
    if (node) {
      tab = tab_view->GetTabInterface();
    }
  } else if (const auto* split_view = views::AsViewClass<SplitTabView>(row)) {
    node = split_view->collection_node();
    // The split's tab nodes, not its collection: while a split changes, the
    // views are laid out with the collection already emptied or gone. The
    // handles, because a node's tab pointer isn't cleared when the tab goes.
    if (node) {
      for (const auto& child : node->children()) {
        const tabs::TabCollectionNodeHandle handle = child->GetHandle();
        if (const auto* const tab_handle =
                std::get_if<tabs::TabHandle>(&handle)) {
          if (const tabs::TabInterface* const live = tab_handle->Get()) {
            tab = live;
            break;
          }
        }
      }
    }
  }
  if (!node || node->orientation() != TabStripOrientation::kVertical) {
    return nullptr;
  }
  return tab;
}

SkColor GetForegroundColor(const TabView& tab_view) {
  return tab_view.GetColorProvider()->GetColor(
      tab_view.IsActive() ? kColorTabForegroundActiveFrameActive
                          : kColorTabForegroundInactiveFrameActive);
}

// The color behind the favicon, so decorations can cover it.
SkColor GetBackgroundColor(TabView& tab_view) {
  // Tab backgrounds of the vertical strip are translucent over the frame
  // colour the strip paints (VerticalTabStripRegionView), so the favicon would
  // show through them: blend them onto it.
  const ui::ColorProvider* const color_provider = tab_view.GetColorProvider();
  const SkColor frame = color_provider->GetColor(
      tab_view.GetWidget() && !tab_view.GetWidget()->ShouldPaintAsActive()
          ? ui::kColorFrameInactive
          : ui::kColorFrameActive);
  const std::optional<SkColor> color = tab_view.GetBackgroundColor();
  return color_utils::GetResultingPaintColor(
      color.value_or(
          color_provider->GetColor(kColorTabBackgroundInactiveFrameActive)),
      frame);
}

// The chevron points down over an expanded branch and right over a collapsed
// one; `turn` goes from 0 (down) to 1 (right) while it turns.
void PaintChevron(gfx::Canvas* canvas,
                  const gfx::Rect& icon_bounds,
                  double turn,
                  SkColor background,
                  SkColor foreground) {
  const gfx::RectF bounds(icon_bounds);
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setColor(background);
  canvas->DrawRoundRect(bounds, 4, flags);
  flags.setColor(SkColorSetA(foreground, 0x24));
  canvas->DrawRoundRect(bounds, 4, flags);

  const gfx::PointF center = bounds.CenterPoint();
  cc::PaintCanvas* const paint_canvas = canvas->sk_canvas();
  paint_canvas->save();
  paint_canvas->translate(center.x(), center.y());
  paint_canvas->rotate(-90 * static_cast<float>(turn));
  SkPathBuilder path;
  path.moveTo(-4, -1.5f);
  path.lineTo(0, 2.5f);
  path.lineTo(4, -1.5f);
  flags.setColor(foreground);
  flags.setStyle(cc::PaintFlags::kStroke_Style);
  flags.setStrokeWidth(1.5f);
  flags.setStrokeCap(cc::PaintFlags::kRound_Cap);
  flags.setStrokeJoin(cc::PaintFlags::kRound_Join);
  paint_canvas->drawPath(path.detach(), flags);
  paint_canvas->restore();
}

void PaintCountBadge(gfx::Canvas* canvas,
                     const gfx::Rect& icon_bounds,
                     int count,
                     SkColor background,
                     SkColor foreground) {
  const std::u16string text =
      count > 99 ? u"99+" : base::NumberToString16(count);
  const gfx::FontList font =
      gfx::FontList().DeriveWithSizeDelta(-4).DeriveWithWeight(
          gfx::Font::Weight::BOLD);
  const int height = 12;
  const int width = std::max(height, gfx::GetStringWidth(text, font) + 6);
  // Hangs off the favicon's bottom right corner by less than the gap to the
  // title, so it never covers the title's first letter.
  const gfx::Rect badge(icon_bounds.right() - width + 3,
                        icon_bounds.bottom() - height + 3, width, height);

  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  // A ring in the tab's color separates the badge from the favicon.
  gfx::RectF ring(badge);
  ring.Outset(1.5f);
  flags.setColor(background);
  canvas->DrawRoundRect(ring, ring.height() / 2, flags);
  flags.setColor(foreground);
  canvas->DrawRoundRect(gfx::RectF(badge), badge.height() / 2.f, flags);
  canvas->DrawStringRectWithFlags(
      text, font, color_utils::GetColorWithMaxContrast(foreground), badge,
      gfx::Canvas::TEXT_ALIGN_CENTER);
}

// Fades the chevron in over a parent's favicon while the pointer is on it,
// and turns it when the branch folds or unfolds. Owned by the TabView.
class TabTreeChevronAnimation : public views::AnimationDelegateViews {
 public:
  explicit TabTreeChevronAnimation(TabView* tab_view)
      : AnimationDelegateViews(tab_view), tab_view_(tab_view) {
    // AnimationDelegateViews drives one container at the display's rate.
    auto container = base::MakeRefCounted<gfx::AnimationContainer>();
    hover_.SetContainer(container.get());
    turn_.SetContainer(container.get());
    hover_.SetSlideDuration(base::Milliseconds(140));
    hover_.SetTweenType(gfx::Tween::EASE_OUT);
    turn_.SetSlideDuration(base::Milliseconds(180));
    turn_.SetTweenType(gfx::Tween::EASE_IN_OUT);
  }
  TabTreeChevronAnimation(const TabTreeChevronAnimation&) = delete;
  TabTreeChevronAnimation& operator=(const TabTreeChevronAnimation&) = delete;
  ~TabTreeChevronAnimation() override = default;

  bool hovered() const { return hover_.IsShowing(); }

  void SetHovered(bool hovered) {
    if (!gfx::Animation::ShouldRenderRichAnimation()) {
      hover_.Reset(hovered ? 1 : 0);
      tab_view_->SchedulePaint();
    } else if (hovered) {
      hover_.Show();
    } else {
      hover_.Hide();
    }
  }

  // Follows the branch's state; the first call only records it.
  void SetCollapsed(bool collapsed) {
    if (collapsed_ == collapsed) {
      return;
    }
    const bool first = !collapsed_.has_value();
    collapsed_ = collapsed;
    if (first || !gfx::Animation::ShouldRenderRichAnimation()) {
      turn_.Reset(collapsed ? 1 : 0);
    } else if (collapsed) {
      turn_.Show();
    } else {
      turn_.Hide();
    }
  }

  // 0 shows the favicon, 1 the chevron.
  double hover_value() const { return hover_.GetCurrentValue(); }
  // 0 points down, 1 right.
  double turn_value() const { return turn_.GetCurrentValue(); }

  // gfx::AnimationDelegate:
  void AnimationProgressed(const gfx::Animation* animation) override {
    tab_view_->SchedulePaint();
  }
  void AnimationEnded(const gfx::Animation* animation) override {
    tab_view_->SchedulePaint();
  }
  void AnimationCanceled(const gfx::Animation* animation) override {
    tab_view_->SchedulePaint();
  }

 private:
  const raw_ptr<TabView> tab_view_;
  gfx::SlideAnimation hover_{this};
  gfx::SlideAnimation turn_{this};
  std::optional<bool> collapsed_;
};

// Vertical lines along the branches, painted under the rows of an
// UnpinnedTabContainerView. A row at depth d gets a line for each of its d
// ancestors, so consecutive rows join into one line per branch.
// The index in the strip of the first tab shown in `view`, a row or a group.
std::optional<int> GetFirstTabIndex(const views::View* view,
                                    const TabStripModel& model) {
  if (const tabs::TabInterface* const tab = GetRowTab(view)) {
    const int index = model.GetIndexOfTab(tab);
    return index == TabStripModel::kNoTab ? std::nullopt
                                          : std::optional<int>(index);
  }
  for (const views::View* child : view->children()) {
    if (std::optional<int> index = GetFirstTabIndex(child, model)) {
      return index;
    }
  }
  return std::nullopt;
}

// Whether `view` is a vertical tab strip row: rows aren't searched for rows.
bool IsRow(const views::View* view) {
  return views::IsViewClass<TabView>(view) ||
         views::IsViewClass<SplitTabView>(view);
}

// Paints the tree guide lines in the indent gutter of the rows' container.
//
// A row has the lines of the levels it is seen at, which is how far the
// layout has indented it so far and not its depth in the tree: the tree
// changes at once and the rows follow over some frames. A row on its way from
// one level to the next has the line between them in part, so a line fades
// while the row moves over it, and a row that closes keeps its lines beside
// it for as long as it has a height. By the tree's depth a line was gone, or
// shorter by a row, before anything had moved (seen 2026-12-10).
//
// While tabs are dragged, their rows follow the pointer by a transform and
// leave an empty slot where they will drop, already at the level the drop
// gives them. The lines run through that slot, with the whole line of the
// dragged branch's new parent stronger, so the gutter shows which branch the
// tabs land in. The floating rows only take the lines inside the dragged
// branch along.
//
// While the strip slides between workspaces, each workspace shown is a column
// of its own, moved sideways as a whole. A row's level is read from where it
// sits in its column, its lines are drawn in that column and go along with it:
// the layout puts the column coming in beside the one shown, and the slide
// moves the rows from there by their transforms, so the lines are drawn as far
// beyond the layout as the slide moved the column's rows.
class TabTreeGuides : public views::Background {
 public:
  void Paint(gfx::Canvas* canvas, views::View* view) const override {
    const ui::ColorProvider* const color_provider = view->GetColorProvider();
    if (!color_provider) {
      return;
    }
    const SkColor foreground =
        color_provider->GetColor(kColorTabForegroundInactiveFrameActive);
    const SkColor color = SkColorSetA(foreground, 0x40);
    const SkColor target_color = SkColorSetA(foreground, 0x99);
    const int padding =
        GetLayoutConstant(LayoutConstant::kVerticalTabStripHorizontalPadding);
    // How far the column being painted is moved sideways.
    int column_x = 0;
    auto paint_line = [&](int level, int top, int bottom, SkColor line_color,
                          float presence) {
      if (bottom <= top || presence <= 0.0f) {
        return;
      }
      line_color = SkColorSetA(
          line_color,
          base::ClampRound<SkAlpha>(SkColorGetA(line_color) *
                                    std::min(presence, 1.0f)));
      // Halfway between the edges of the parent's row and the child's: 7 DIP
      // of space on its left, and on its right 8 DIP of which the child's
      // rounded corner takes about one.
      const int x = column_x + padding + (level - 1) * kTabTreeIndent +
                    (kTabTreeIndent - 1) / 2;
      canvas->FillRect(
          view->GetMirroredRect(gfx::Rect(x, top, 1, bottom - top)),
          line_color);
    };

    // The shown rows and groups in strip order, which is the layout order;
    // children() isn't kept in it.
    struct Entry {
      raw_ptr<const views::View> view;
      raw_ptr<const tabs::TabInterface> tab;
      int index = 0;
      int depth = 0;
      // The level the row is seen at, see above. A dragged row's is given by
      // its slot.
      float level = 0.0f;
      bool dragged = false;
      // Top of the row's place in the layout: its slot when dragged.
      int y = 0;
    };
    constexpr int kNoIndex = std::numeric_limits<int>::max();
    // The shown children with how far the layout puts their column sideways,
    // unknown for a closing row, and how far the slide draws them beyond it.
    std::vector<std::tuple<const views::View*, std::optional<int>, float>>
        children;
    std::set<int> column_offsets;
    const TabTreeModel* tree = nullptr;
    for (const views::View* child : view->children()) {
      if (!child->GetVisible() || child->bounds().IsEmpty()) {
        continue;
      }
      if (const TabTreeModel* const child_tree =
              TabTreeModel::ForTab(GetRowTab(child))) {
        tree = child_tree;
      }
      const std::optional<int> offset = GetWorkspaceRowXOffset(child);
      if (offset) {
        column_offsets.insert(*offset);
      }
      children.emplace_back(child, offset, GetWorkspaceRowSlideX(child));
    }
    if (!tree) {
      return;
    }
    // A closing row has no tab, and so no workspace. It is in the column whose
    // indents it is within, as the columns are a strip's width apart. One in
    // none of them gets no lines, which would hang where no row is. A dragged
    // row the strip carries keeps the layout's place while its column slides
    // away, so its lines are drawn apart from the column's.
    std::map<std::pair<int, float>, std::vector<Entry>> columns;
    for (auto [child, offset, slide] : children) {
      if (!offset) {
        for (const int column_offset : column_offsets) {
          const int indent = child->x() - padding - column_offset;
          if (indent >= 0 &&
              indent <= kTabTreeMaxIndentedDepth * kTabTreeIndent) {
            offset = column_offset;
          }
        }
        if (!offset) {
          continue;
        }
      }
      Entry entry{.view = child, .tab = GetRowTab(child)};
      if (IsRow(child)) {
        entry.level = std::clamp(
            static_cast<float>(child->x() - padding - *offset) / kTabTreeIndent,
            0.0f, static_cast<float>(kTabTreeMaxIndentedDepth));
      }
      columns[{*offset, slide}].push_back(entry);
    }
    // Paints the lines of one column's entries, a workspace's shown rows and
    // groups.
    auto paint_column = [&](std::vector<Entry>& entries) {
      for (Entry& entry : entries) {
        entry.index =
            GetFirstTabIndex(entry.view, *tree->model()).value_or(kNoIndex);
        if (entry.tab) {
          entry.depth =
              std::min(tree->GetDepth(entry.tab), kTabTreeMaxIndentedDepth);
          entry.dragged = tree->IsDragged(entry.tab);
        }
      }
      std::ranges::stable_sort(entries, {}, &Entry::index);
      // A row that closes is no tab of the strip any more. It goes where it is
      // seen, among the rows it closes between, so the lines beside it are part
      // of theirs.
      // Only rows: whatever else has no tab stays last, as it was.
      std::vector<Entry> closing;
      for (auto it = std::ranges::find(entries, kNoIndex, &Entry::index);
           it != entries.end();) {
        if (IsRow(it->view)) {
          closing.push_back(*it);
          it = entries.erase(it);
        } else {
          ++it;
        }
      }
      for (const Entry& entry : closing) {
        entries.insert(std::ranges::find_if(entries,
                                            [&](const Entry& other) {
                                              return !other.dragged &&
                                                     other.view->y() >
                                                         entry.view->y();
                                            }),
                       entry);
      }

      // Lay the dragged rows into their slots after the rows above them, the
      // way the layout leaves room for them.
      int next_y = 0;
      const Entry* first_dragged = nullptr;
      int dragged_root_depth = kTabTreeMaxIndentedDepth;
      for (Entry& entry : entries) {
        if (entry.dragged) {
          entry.y = next_y;
          first_dragged = first_dragged ? first_dragged : &entry;
          dragged_root_depth = std::min(dragged_root_depth, entry.depth);
        } else {
          entry.y = entry.view->y();
        }
        next_y = entry.y + entry.view->height() + kRowGap;
      }

      // The line the slot is on, its new parent's, is drawn stronger.
      const int target_level = first_dragged ? dragged_root_depth : 0;

      // Each level has one line per run of rows at least that deep, which share
      // their ancestor at the level above. Drawn from the topmost to the
      // bottommost row of the run, the line stays whole and single while the
      // layout animates rows past each other.
      struct Span {
        int top = 0;
        int bottom = 0;
        float level = 0.0f;
        int index = 0;
        bool dragged = false;
      };
      auto paint_runs = [&](const std::vector<Span>& spans, int min_level,
                            bool with_target) {
        float max_level = 0.0f;
        for (const Span& span : spans) {
          max_level = std::max(max_level, span.level);
        }
        for (int level = min_level; level - 1 < max_level; ++level) {
          // How much of this level's line a row has: all of it at the level or
          // deeper, a part on its way there.
          const auto presence = [level](const Span& span) {
            return std::clamp(span.level - (level - 1), 0.0f, 1.0f);
          };
          for (size_t i = 0; i < spans.size();) {
            if (presence(spans[i]) <= 0.0f) {
              ++i;
              continue;
            }
            const size_t begin = i;
            int top = std::numeric_limits<int>::max();
            // The run holding the slot is the new parent's line, all of it.
            bool target = false;
            for (; i < spans.size() && presence(spans[i]) > 0.0f; ++i) {
              top = std::min(top, spans[i].top);
              target |=
                  with_target && level == target_level && spans[i].dragged;
            }
            // One piece a row, each down from where the one before ended: the
            // pieces never overlap, which would show where they aren't opaque,
            // and leave no gap between rows that are moving apart.
            int from = top - kRowGap;
            for (size_t j = begin; j < i; ++j) {
              const int to = std::max(from, spans[j].bottom);
              paint_line(level, from, to, target ? target_color : color,
                         presence(spans[j]));
              from = to;
            }
          }
        }
      };

      std::vector<Span> placed;
      std::vector<Span> floating;
      for (const Entry& entry : entries) {
        // The slot keeps only the lines the dragged branch hangs from; the ones
        // inside it go along with the floating rows.
        placed.push_back({.top = entry.y,
                          .bottom = entry.y + entry.view->height(),
                          .level = entry.dragged
                                       ? static_cast<float>(dragged_root_depth)
                                       : entry.level,
                          .index = entry.index,
                          .dragged = entry.dragged});
        if (entry.dragged) {
          const int y = entry.view->y() +
                        base::ClampRound(
                            entry.view->GetTransform().To2dTranslation().y());
          floating.push_back({.top = y,
                              .bottom = y + entry.view->height(),
                              .level = static_cast<float>(entry.depth),
                              .index = entry.index});
        }
      }
      paint_runs(placed, 1, /*with_target=*/true);
      // The floating rows take only the lines inside the dragged branch along.
      paint_runs(floating, dragged_root_depth + 1, /*with_target=*/false);
    };
    for (auto& [column, entries] : columns) {
      column_x = column.first;
      // The slide moves the rows by whole pixels, and the lines with them.
      gfx::ScopedCanvas scoped_canvas(canvas);
      canvas->sk_canvas()->translate(column.second, 0);
      paint_column(entries);
    }
  }
};

// Repaints the guide lines whenever a row of `container` moves: the layout
// animates the rows without repainting the container, which paints the lines.
// The slide between workspaces, which moves the rows by their transforms,
// repaints the container itself.
class TabTreeGuidesRepainter : public views::ViewObserver {
 public:
  explicit TabTreeGuidesRepainter(views::View* container)
      : container_(container) {
    container_observation_.Observe(container);
    for (views::View* child : container->children()) {
      rows_.AddObservation(child);
    }
  }
  TabTreeGuidesRepainter(const TabTreeGuidesRepainter&) = delete;
  TabTreeGuidesRepainter& operator=(const TabTreeGuidesRepainter&) = delete;
  ~TabTreeGuidesRepainter() override = default;

  // views::ViewObserver:
  void OnChildViewAdded(views::View* observed, views::View* child) override {
    if (observed == container_ && !rows_.IsObservingSource(child)) {
      rows_.AddObservation(child);
    }
  }
  void OnChildViewRemoved(views::View* observed, views::View* child) override {
    if (observed == container_ && rows_.IsObservingSource(child)) {
      rows_.RemoveObservation(child);
    }
  }
  void OnViewBoundsChanged(views::View* observed) override {
    if (observed != container_ && container_) {
      container_->SchedulePaint();
    }
  }
  void OnViewIsDeleting(views::View* observed) override {
    if (observed == container_) {
      rows_.RemoveAllObservations();
      container_observation_.Reset();
      container_ = nullptr;
    } else if (rows_.IsObservingSource(observed)) {
      rows_.RemoveObservation(observed);
    }
  }

 private:
  raw_ptr<views::View> container_;
  base::ScopedObservation<views::View, views::ViewObserver>
      container_observation_{this};
  base::ScopedMultiSourceObservation<views::View, views::ViewObserver> rows_{
      this};
};

// Set on the rows of a folding branch, which stay visible while they shrink
// and fade away.
DEFINE_UI_CLASS_PROPERTY_KEY(bool, kTabTreeRowFoldingKey, false)

// Relayouts and repaints a vertical tab strip when its tree changes, and
// animates branches folding and unfolding.
class TabTreeViewController : public TabTreeModel::Observer,
                              public views::AnimationDelegateViews {
 public:
  TabTreeViewController(views::View* tab_strip_view,
                        TabStripModel* model,
                        TabStripCollectionController* collection_controller)
      : AnimationDelegateViews(tab_strip_view),
        tab_strip_view_(tab_strip_view),
        collection_controller_(collection_controller),
        model_key_(reinterpret_cast<uintptr_t>(model)) {
    fold_.SetSlideDuration(
        gfx::Animation::RichAnimationDuration(base::Milliseconds(200)));
    fold_.SetTweenType(gfx::Tween::LINEAR);
    if (TabTreeModel* const tree = TabTreeModel::ForModel(model)) {
      Attach(tree);
    } else {
      created_subscription_ =
          TabTreeModel::RegisterCreatedCallback(base::BindRepeating(
              &TabTreeViewController::OnTreeCreated, base::Unretained(this)));
    }
  }
  TabTreeViewController(const TabTreeViewController&) = delete;
  TabTreeViewController& operator=(const TabTreeViewController&) = delete;
  ~TabTreeViewController() override {
    FinishFold(/*relayout=*/false);
    if (tree_) {
      tree_->RemoveObserver(this);
    }
  }

  // TabTreeModel::Observer:
  void OnTabTreeChanged() override {
    // Rows that a branch folding or unfolding hides or shows.
    std::vector<views::View*> folding;
    std::vector<views::View*> unfolding;
    std::set<tabs::TabHandle> rows;
    std::set<tabs::TabHandle> hidden_rows;
    ForEachRow(tab_strip_view_, [&](views::View* row,
                                    const tabs::TabInterface* tab) {
      const tabs::TabHandle handle = tab->GetHandle();
      const bool hidden = tree_ && tree_->IsHidden(tab);
      rows.insert(handle);
      if (hidden) {
        hidden_rows.insert(handle);
      }
      if (rows_.contains(handle) && hidden != hidden_rows_.contains(handle)) {
        (hidden ? folding : unfolding).push_back(row);
      }
    });
    rows_ = std::move(rows);
    hidden_rows_ = std::move(hidden_rows);

    std::optional<base::AutoReset<bool>> animate_layout;
    if ((!folding.empty() || !unfolding.empty()) &&
        gfx::Animation::ShouldRenderRichAnimation()) {
      StartFold(folding, unfolding);
      if (TabStripCollectionController* const controller =
              GetCollectionController()) {
        animate_layout.emplace(controller->ScopedAnimateLayout());
      }
    }
    Update(tab_strip_view_);
  }

  // gfx::AnimationDelegate:
  void AnimationProgressed(const gfx::Animation* animation) override {
    const double value = fold_.GetCurrentValue();
    // Rows fade out before they are flat, and in once they have some room.
    SetOpacity(folding_rows_, 1 - std::min(1.0, value / 0.6));
    SetOpacity(unfolding_rows_, std::max(0.0, (value - 0.3) / 0.7));
  }
  void AnimationEnded(const gfx::Animation* animation) override {
    FinishFold(/*relayout=*/true);
  }

 private:
  using Rows = std::vector<std::unique_ptr<views::ViewTracker>>;

  template <typename Callback>
  static void ForEachRow(views::View* view, const Callback& callback) {
    for (views::View* child : view->children()) {
      if (!IsRow(child)) {
        ForEachRow(child, callback);
      } else if (const tabs::TabInterface* const tab = GetRowTab(child)) {
        callback(child, tab);
      }
    }
  }

  static void SetOpacity(const Rows& rows, double opacity) {
    for (const auto& tracker : rows) {
      if (views::View* const row = tracker->view(); row && row->layer()) {
        row->layer()->SetOpacity(static_cast<float>(opacity));
      }
    }
  }

  void StartFold(const std::vector<views::View*>& folding,
                 const std::vector<views::View*>& unfolding) {
    FinishFold(/*relayout=*/false);
    for (views::View* row : folding) {
      row->SetProperty(kTabTreeRowFoldingKey, true);
      AcquireViewLayer(row);
      folding_rows_.push_back(std::make_unique<views::ViewTracker>(row));
    }
    for (views::View* row : unfolding) {
      AcquireViewLayer(row);
      unfolding_rows_.push_back(std::make_unique<views::ViewTracker>(row));
    }
    SetOpacity(unfolding_rows_, 0);
    fold_.Reset(0);
    fold_.Show();
  }

  // Leaves the folded rows hidden and every row opaque.
  void FinishFold(bool relayout) {
    for (Rows* rows : {&folding_rows_, &unfolding_rows_}) {
      for (const auto& tracker : *rows) {
        views::View* const row = tracker->view();
        if (!row) {
          continue;
        }
        if (row->GetProperty(kTabTreeRowFoldingKey)) {
          row->ClearProperty(kTabTreeRowFoldingKey);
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

  // The strip's collection controller, or null once the strip let go of it.
  TabStripCollectionController* GetCollectionController() {
    const auto* const strip = views::AsViewClass<TabStripView>(tab_strip_view_);
    return strip && strip->GetController() ? collection_controller_.get()
                                           : nullptr;
  }

  void OnTreeCreated(TabTreeModel* tree) {
    if (reinterpret_cast<uintptr_t>(tree->model()) == model_key_) {
      Attach(tree);
      created_subscription_ = {};
    }
  }

  void Attach(TabTreeModel* tree) {
    tree_ = tree->GetWeakPtr();
    tree->AddObserver(this);
  }

  void Update(views::View* view) {
    if (auto* const container =
            views::AsViewClass<UnpinnedTabContainerView>(view)) {
      if (!container->GetBackground()) {
        container->SetBackground(std::make_unique<TabTreeGuides>());
        guides_repainter_ = std::make_unique<TabTreeGuidesRepainter>(container);
      }
      container->InvalidateLayout();
      container->SchedulePaint();
    } else if (views::IsViewClass<TabGroupView>(view)) {
      view->InvalidateLayout();
    } else if (views::IsViewClass<TabView>(view)) {
      view->SchedulePaint();
      return;
    }
    for (views::View* child : view->children()) {
      Update(child);
    }
  }

  const raw_ptr<views::View> tab_strip_view_;
  // May outlive the controller with the strip; see GetCollectionController().
  const raw_ptr<TabStripCollectionController, DanglingUntriaged>
      collection_controller_;
  // Only compared, the strip may be gone.
  const uintptr_t model_key_;
  base::WeakPtr<TabTreeModel> tree_;
  base::CallbackListSubscription created_subscription_;

  // The tabs with rows, and those of them that were hidden, at the last change.
  std::set<tabs::TabHandle> rows_;
  std::set<tabs::TabHandle> hidden_rows_;
  gfx::SlideAnimation fold_{this};
  Rows folding_rows_;
  Rows unfolding_rows_;
  // For the strip's unpinned container, which has the guide lines.
  std::unique_ptr<TabTreeGuidesRepainter> guides_repainter_;
};

}  // namespace
}  // namespace zelium

DEFINE_UI_CLASS_PROPERTY_TYPE(zelium::TabTreeViewController*)
DEFINE_UI_CLASS_PROPERTY_TYPE(zelium::TabTreeChevronAnimation*)

namespace zelium {
namespace {

DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(TabTreeViewController,
                                   kTabTreeViewControllerKey)
DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(TabTreeChevronAnimation,
                                   kTabTreeChevronAnimationKey)

TabTreeChevronAnimation& GetChevronAnimation(TabView& tab_view) {
  TabTreeChevronAnimation* animation =
      tab_view.GetProperty(kTabTreeChevronAnimationKey);
  if (!animation) {
    animation = tab_view.SetProperty(
        kTabTreeChevronAnimationKey,
        std::make_unique<TabTreeChevronAnimation>(&tab_view));
  }
  return *animation;
}

uint8_t ToAlpha(double opacity) {
  return static_cast<uint8_t>(std::clamp(opacity, 0.0, 1.0) * 255 + 0.5);
}

}  // namespace

int GetTabTreeRowIndent(const views::View* row,
                        tabs::VerticalTabStripCollapseState collapse_state) {
  if (collapse_state != tabs::VerticalTabStripCollapseState::kExpanded) {
    return 0;
  }
  const tabs::TabInterface* const tab = GetRowTab(row);
  const TabTreeModel* const tree = TabTreeModel::ForTab(tab);
  if (!tree) {
    return 0;
  }
  return std::min(tree->GetDepth(tab), kTabTreeMaxIndentedDepth) *
         kTabTreeIndent;
}

bool IsTabTreeRowHidden(const views::View* row) {
  const tabs::TabInterface* const tab = GetRowTab(row);
  // The empty tab never shows, with or without a tree, see empty_tab.h.
  if (IsEmptyTab(tab)) {
    return true;
  }
  const TabTreeModel* const tree = TabTreeModel::ForTab(tab);
  return tree && tree->IsHidden(tab);
}

bool IsTabTreeRowFolding(const views::View* row) {
  return row->GetProperty(kTabTreeRowFoldingKey);
}

bool PlaceTabTreeRow(views::View* row,
                     tabs::VerticalTabStripCollapseState collapse_state,
                     bool width_bounded,
                     gfx::Rect& bounds,
                     views::ProposedLayout& layouts) {
  const int indent = GetTabTreeRowIndent(row, collapse_state);
  bounds.set_x(bounds.x() + indent);
  if (width_bounded) {
    bounds.set_width(bounds.width() - indent);
  }
  if (!IsTabTreeRowHidden(row)) {
    return false;
  }
  bounds.set_height(0);
  layouts.child_layouts.emplace_back(row, IsTabTreeRowFolding(row), bounds);
  return true;
}

void PaintTabTreeDecorations(TabView& tab_view,
                             const gfx::Rect& icon_bounds,
                             gfx::Canvas* canvas) {
  if (icon_bounds.IsEmpty() || !tab_view.GetColorProvider()) {
    return;
  }
  const tabs::TabInterface* const tab = GetRowTab(&tab_view);
  const TabTreeModel* const tree = TabTreeModel::ForTab(tab);
  if (!tree || !tree->HasChildren(tab)) {
    return;
  }

  const bool collapsed = tree->IsCollapsed(tab);
  const SkColor foreground = GetForegroundColor(tab_view);
  const SkColor background = GetBackgroundColor(tab_view);
  TabTreeChevronAnimation& animation = GetChevronAnimation(tab_view);
  animation.SetCollapsed(collapsed);
  // The chevron fades in over the favicon and the count badge as it grows
  // from 80% of its size.
  const double shown = animation.hover_value();
  if (collapsed && shown < 1) {
    canvas->SaveLayerAlpha(ToAlpha(1 - shown));
    PaintCountBadge(canvas, icon_bounds, tree->GetDescendantCount(tab),
                    background, foreground);
    canvas->Restore();
  }
  if (shown > 0) {
    canvas->SaveLayerAlpha(ToAlpha(shown));
    const gfx::PointF center = gfx::RectF(icon_bounds).CenterPoint();
    const float scale = 0.8f + 0.2f * static_cast<float>(shown);
    cc::PaintCanvas* const paint_canvas = canvas->sk_canvas();
    paint_canvas->translate(center.x(), center.y());
    paint_canvas->scale(scale, scale);
    paint_canvas->translate(-center.x(), -center.y());
    PaintChevron(canvas, icon_bounds, animation.turn_value(), background,
                 foreground);
    canvas->Restore();
  }
}

bool IsTabTreeToggleTarget(const TabView& tab_view,
                           const gfx::Rect& icon_bounds,
                           const gfx::Point& point) {
  if (icon_bounds.IsEmpty()) {
    return false;
  }
  gfx::Rect target = icon_bounds;
  target.Outset(kToggleTargetOutset);
  if (!target.Contains(point)) {
    return false;
  }
  const tabs::TabInterface* const tab = GetRowTab(&tab_view);
  const TabTreeModel* const tree = TabTreeModel::ForTab(tab);
  return tree && tree->HasChildren(tab);
}

void UpdateTabTreeToggleHover(TabView& tab_view,
                              const gfx::Rect& icon_bounds,
                              std::optional<gfx::Point> point) {
  const bool hovered =
      point && IsTabTreeToggleTarget(tab_view, icon_bounds, *point);
  TabTreeChevronAnimation* const animation =
      tab_view.GetProperty(kTabTreeChevronAnimationKey);
  if (hovered ? !animation || !animation->hovered()
              : animation && animation->hovered()) {
    GetChevronAnimation(tab_view).SetHovered(hovered);
  }
}

bool IsTabTreeToggleEvent(const TabView& tab_view,
                          const gfx::Rect& icon_bounds,
                          const ui::MouseEvent& event) {
  return event.IsOnlyLeftMouseButton() && !event.IsShiftDown() &&
         !event.IsControlDown() && !event.IsAltDown() &&
         !event.IsCommandDown() &&
         IsTabTreeToggleTarget(tab_view, icon_bounds, event.location());
}

void ToggleTabTreeBranch(const TabView& tab_view) {
  const tabs::TabInterface* const tab = GetRowTab(&tab_view);
  if (TabTreeModel* const tree = TabTreeModel::ForTab(tab)) {
    tree->SetCollapsed(tab, !tree->IsCollapsed(tab));
  }
}

bool PrepareTabTreeClose(const TabView& tab_view, const ui::Event& event) {
  if (!event.IsMouseEvent() || !event.AsMouseEvent()->IsRightMouseButton()) {
    return true;
  }
  // A click with the right button and another one closes nothing.
  if (!event.AsMouseEvent()->IsOnlyRightMouseButton()) {
    return false;
  }
  const tabs::TabInterface* const tab = GetRowTab(&tab_view);
  if (TabTreeModel* const tree = TabTreeModel::ForTab(tab)) {
    tree->SetClosesWithBranch(tab);
  }
  return true;
}

base::ScopedClosureRunner CloseTabTreeBranchesAfter(const TabView& tab_view) {
  TabTreeModel* const tree = TabTreeModel::ForTab(GetRowTab(&tab_view));
  if (!tree) {
    return base::ScopedClosureRunner();
  }
  return base::ScopedClosureRunner(
      base::BindOnce(&TabTreeModel::CloseBranches, tree->GetWeakPtr()));
}

void AddTabTreeBranchesToDrag(TabStripModel& model,
                              std::vector<tabs::TabInterface*>& tabs) {
  if (TabTreeModel* const tree = TabTreeModel::ForModel(&model)) {
    tabs = tree->AddBranchesToDrag(std::move(tabs));
  }
}

void SetTabTreeDragOrigin(const TabStripModel& model,
                          const gfx::Point& point_in_screen) {
  g_drag_origin_x = point_in_screen.x();
  g_drag_strip = reinterpret_cast<uintptr_t>(&model);
  g_reset_drag_origin = false;
  g_drag_arriving = false;
}

void StartTabTreeDrag(TabStripModel& model) {
  const uintptr_t strip = reinterpret_cast<uintptr_t>(&model);
  if (g_drag_strip != strip) {
    g_reset_drag_origin = true;
  }
  g_drag_strip = strip;
  if (TabTreeModel* const tree = TabTreeModel::ForModel(&model)) {
    tree->BeginDrag();
  }
}

void UpdateTabTreeDrag(TabStripModel& model,
                       const gfx::Point& point_in_screen) {
  TabTreeModel* const tree = TabTreeModel::ForModel(&model);
  if (!tree) {
    return;
  }
  if (g_reset_drag_origin) {
    g_reset_drag_origin = false;
    g_drag_arriving = true;
    g_drag_origin_x = point_in_screen.x();
    g_drag_last_x = point_in_screen.x();
    g_drag_arrival_direction = 0;
    g_drag_arrival_time = base::TimeTicks::Now();
  } else if (g_drag_arriving) {
    // The pointer still on its way in moves the origin along. Turning back,
    // or a moment in the strip, ends that.
    const int travel = point_in_screen.x() - g_drag_last_x;
    if (base::TimeTicks::Now() - g_drag_arrival_time > kDragArrivalTime) {
      g_drag_arriving = false;
    } else if (std::abs(travel) >= kDragArrivalSlop) {
      const int direction = travel < 0 ? -1 : 1;
      if (g_drag_arrival_direction == 0) {
        g_drag_arrival_direction = direction;
      }
      if (direction == g_drag_arrival_direction) {
        g_drag_origin_x = point_in_screen.x();
        g_drag_last_x = point_in_screen.x();
      } else {
        g_drag_arriving = false;
      }
    }
  }
  int offset = point_in_screen.x() - g_drag_origin_x;
  if (base::i18n::IsRTL()) {
    offset = -offset;
  }
  // A small sideways wobble keeps the level.
  const int levels = (std::abs(offset) + kDragLevelSlack) / kTabTreeIndent;
  tree->UpdateDrag(offset < 0 ? -levels : levels);
}

void EndTabTreeDrag(TabStripModel& model, bool dropped) {
  // Tabs coming back to this strip later in the drag count from where they
  // arrive.
  g_drag_strip = 0;
  if (TabTreeModel* const tree = TabTreeModel::ForModel(&model)) {
    tree->EndDrag(dropped);
  }
}

void InstallTabTreeViewController(views::View* tab_strip_view,
                                  TabStripCollectionController* controller) {
  tab_strip_view->SetProperty(
      kTabTreeViewControllerKey,
      std::make_unique<TabTreeViewController>(
          tab_strip_view,
          controller->GetBrowserView()->browser()->GetTabStripModel(),
          controller));
}

}  // namespace zelium
