// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/frame/zelium/top_bar_over_page.h"

#include <memory>
#include <optional>

#include "base/memory/raw_ref.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/top_container_view.h"
#include "chrome/browser/ui/views/frame/zelium/browser_overlays.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_hide.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_surface.h"
#include "chrome/browser/ui/views/toolbar/toolbar_view.h"
#include "third_party/skia/include/core/SkClipOp.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/compositor/layer.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"

namespace zelium {

namespace {

// Paints the top of the page card, or of the two panes of a split, below the
// top bar that slides over the page, where the bar cut the card's own top
// off. Its top is the bar's lower edge.
class TopBarCardTops : public views::View {
  METADATA_HEADER(TopBarCardTops, views::View)

 public:
  explicit TopBarCardTops(BrowserView& browser_view)
      : browser_view_(browser_view) {
    // Right above the top container, see browser_overlays.h.
    SetBrowserOverlayRole(*this, BrowserOverlayRole::kTopBarCardTops);
    // Over the page, whose web contents have layers of their own.
    SetPaintToLayer();
    layer()->SetFillsBoundsOpaquely(false);
    SetClipLayerToVisibleBounds(true);
    SetCanProcessEventsWithinSubtree(false);
  }
  TopBarCardTops(const TopBarCardTops&) = delete;
  TopBarCardTops& operator=(const TopBarCardTops&) = delete;
  ~TopBarCardTops() override = default;

  // The floating sidebar's place, in the browser view; empty without one.
  // The sidebar is under the bar too, and the card's top under it isn't seen.
  void SetStripBounds(const gfx::Rect& strip_bounds) {
    strip_bounds_ = strip_bounds;
  }

  // views::View:
  void VisibilityChanged(views::View* starting_from, bool is_visible) override {
    if (is_visible && IsDrawn()) {
      SetClipLayerToVisibleBounds(false);
      SetClipLayerToVisibleBounds(true);
    }
  }
  void OnBoundsChanged(const gfx::Rect& previous_bounds) override {
    // Which cards the bar's edge is below the top of changes as it slides.
    SchedulePaint();
  }

  void OnPaint(gfx::Canvas* canvas) override {
    // The layout places the view only while the bar is over the page; until
    // it is taken away it may keep a place from before.
    if (!IsTopBarOverPage(&browser_view_.get())) {
      return;
    }
    std::optional<PageCards> cards = FindPageCards(*browser_view_);
    if (!cards || !GetColorProvider()) {
      return;
    }
    const views::View* const browser_view = &browser_view_.get();
    for (PageCardTop& card : cards->cards) {
      const gfx::RectF bounds = views::View::ConvertRectToTarget(
          browser_view, this,
          gfx::RectF(card.left, card.top, card.right - card.left, 0));
      card.left = bounds.x();
      card.right = bounds.right();
      card.top = bounds.y();
    }
    // A card whose own top is still below the bar's edge, early in the
    // slide, shows as it is.
    std::erase_if(cards->cards,
                  [](const PageCardTop& card) { return card.top >= 0; });
    if (cards->cards.empty()) {
      return;
    }
    for (PageCardTop& card : cards->cards) {
      card.top = 0;
    }
    gfx::ScopedCanvas scoped_canvas(canvas);
    if (!strip_bounds_.IsEmpty()) {
      canvas->sk_canvas()->clipRect(
          gfx::RectToSkRect(views::View::ConvertRectToTarget(
              browser_view, this, strip_bounds_)),
          SkClipOp::kDifference);
    }
    PaintPageCardTops(*canvas, cards->cards,
                      views::View::ConvertRectToTarget(
                          browser_view, this, gfx::RectF(cards->area)),
                      *GetColorProvider());
  }

 private:
  const raw_ref<BrowserView> browser_view_;
  gfx::Rect strip_bounds_;
};

BEGIN_METADATA(TopBarCardTops)
END_METADATA

TopBarCardTops* FindCardTops(const views::View& browser_view) {
  for (views::View* const child : browser_view.children()) {
    if (GetBrowserOverlayRole(*child) == BrowserOverlayRole::kTopBarCardTops) {
      return static_cast<TopBarCardTops*>(child);
    }
  }
  return nullptr;
}

}  // namespace

bool IsTopBarOverPage(const BrowserView* browser_view) {
  if (!IsTopBarHidden(browser_view)) {
    return false;
  }
  const views::View* const toolbar = browser_view->toolbar();
  return toolbar && views::IsViewClass<TopContainerView>(toolbar->parent());
}

void UpdateTopBarCardTops(BrowserView& browser_view, bool over_page) {
  TopBarCardTops* card_tops = FindCardTops(browser_view);
  if (!over_page) {
    if (card_tops) {
      browser_view.RemoveChildViewT(card_tops);
    }
    return;
  }
  if (!card_tops) {
    browser_view.AddChildView(std::make_unique<TopBarCardTops>(browser_view));
  }
  // Right above the top container, under what is above that.
  RestackBrowserOverlays(browser_view);
}

views::View* GetTopBarCardTops(BrowserView* browser_view,
                               const gfx::Rect& top_bar,
                               const gfx::Rect& strip_bounds,
                               gfx::Rect& bounds) {
  TopBarCardTops* const card_tops =
      browser_view ? FindCardTops(*browser_view) : nullptr;
  if (!card_tops) {
    return nullptr;
  }
  // As far down as a card's top below the bar is painted, see
  // PaintPageCardTops().
  const std::optional<PageCards> cards = FindPageCards(*browser_view);
  const int height = cards ? cards->GetRadius() + kPageShadowReach : 0;
  bounds = gfx::Rect(top_bar.x(), top_bar.bottom(), top_bar.width(),
                     top_bar.bottom() > 0 ? height : 0);
  card_tops->SetStripBounds(strip_bounds);
  // The cards may have changed without the bar: a split, a theme.
  card_tops->SchedulePaint();
  return card_tops;
}

}  // namespace zelium
