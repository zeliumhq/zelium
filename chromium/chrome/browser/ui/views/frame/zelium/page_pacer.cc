// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/frame/zelium/page_pacer.h"

#include <algorithm>
#include <cstdlib>
#include <memory>

#include "base/i18n/rtl.h"
#include "base/numerics/safe_conversions.h"
#include "base/scoped_observation.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/contents_container_view.h"
#include "chrome/browser/ui/views/frame/contents_web_view.h"
#include "chrome/browser/ui/views/frame/multi_contents_view.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_hide.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_surface.h"
#include "content/public/browser/render_widget_host.h"
#include "content/public/browser/render_widget_host_observer.h"
#include "content/public/browser/render_widget_host_view.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/class_property.h"
#include "ui/compositor/compositor.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/layout/proposed_layout.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"

namespace zelium {

struct PageSlide;
class PagePacer;

}  // namespace zelium

DEFINE_UI_CLASS_PROPERTY_TYPE(zelium::PageSlide*)
DEFINE_UI_CLASS_PROPERTY_TYPE(zelium::PagePacer*)

namespace zelium {

namespace {

constexpr base::TimeDelta kMinResizeBudget = base::Milliseconds(25);
constexpr double kResizeBudgetFrames = 2.5;

// The display's refresh rate, or 60 Hz where it isn't known.
float GetRefreshRate(float refresh_rate) {
  return refresh_rate > 0.0f ? refresh_rate : 60.0f;
}

}  // namespace

// What UpdatePageSlide() was last told, on MultiContentsView.
struct PageSlide {
  bool operator==(const PageSlide&) const = default;

  // Whether side chrome slides beside the page.
  bool sliding = false;
  // How much wider the page ends than its room is now, while all that
  // slides leaves; nullopt while some of it comes.
  std::optional<int> widening;
};

// The widths one page gets during a slide, on its ContentsContainerView, in
// the container's width.
class PagePacer : public content::RenderWidgetHostObserver {
 public:
  // `width` is the container's at the start, the page's own.
  explicit PagePacer(int width) : width_(width), room_(width) {}
  PagePacer(const PagePacer&) = delete;
  PagePacer& operator=(const PagePacer&) = delete;
  ~PagePacer() override = default;

  // The width the page of `container` is laid out at in a layout that gives
  // the container `room`, `widening` as PageSlide has it.
  int Pace(ContentsContainerView& container,
           int room,
           std::optional<int> widening) {
    Watch(container);
    const views::Widget* const widget = container.GetWidget();
    const ui::Compositor* const compositor =
        widget ? widget->GetCompositor() : nullptr;
    const float refresh_rate = compositor ? compositor->refresh_rate() : 0.0f;
    budget_ = GetResizeBudget(refresh_rate);
    const base::TimeDelta frame =
        base::Seconds(1.0 / GetRefreshRate(refresh_rate));
    const base::TimeTicks now = base::TimeTicks::Now();
    MeasureRoom(room, now, frame);
    // Still not laid out at the last width: the renderer can't keep up.
    if (!given_.is_null() && now - given_ > budget_) {
      held_ = true;
    }
    if (widening) {
      // A pixel of rounding on the way is no reason to lay it out again.
      const int end = room + *widening;
      if (!end_ || std::abs(*end_ - end) > 1) {
        end_ = end;
      }
      const int end_width = std::max(*end_, room);
      if (held_) {
        // Too slow to follow the room: the width it ends with, at once, and
        // no other. Kept at its width, it would be narrower than the room
        // within a frame or two, never is, and would get each width the room
        // has, which is what it can't keep up with.
        Give(end_width, now);
      } else {
        // As wide as the room will be while the renderer's frame for this
        // width is on screen, so a page centred in its room moves with it.
        // Answered: that far. Never narrower than its room, which would
        // leave a gap at its edge, whether answered or not.
        const int ahead = room + std::min(GetLead(frame), end_width - room);
        if (width_ < room || (given_.is_null() && width_ < ahead)) {
          Give(ahead, now);
        }
      }
    } else {
      end_.reset();
      // Never narrower than its room, which would leave a gap at its edge.
      if (width_ < room || (!held_ && given_.is_null())) {
        Give(room, now);
      }
    }
    return std::max(width_, room);
  }

 private:
  // Watches the renderer of the page that is in `container` now.
  void Watch(ContentsContainerView& container) {
    content::RenderWidgetHost* widget = nullptr;
    if (ContentsWebView* const view = container.contents_view()) {
      if (content::WebContents* const contents = view->web_contents()) {
        if (content::RenderWidgetHostView* const host_view =
                contents->GetRenderWidgetHostView()) {
          widget = host_view->GetRenderWidgetHost();
        }
      }
    }
    const content::RenderWidgetHost* const watched =
        widget_.IsObserving() ? widget_.GetSource() : nullptr;
    if (widget == watched) {
      return;
    }
    // Another page, as the tab changed: nothing known of its renderer yet.
    widget_.Reset();
    given_ = base::TimeTicks();
    latency_.reset();
    held_ = false;
    if (widget) {
      widget_.Observe(widget);
    }
  }

  // How fast the room grows, in DIPs a second, and how fast that changes,
  // from its last widths: a frame of the display, `frame`, at least between
  // two of them, so two layouts close together don't make it look faster
  // than it is.
  void MeasureRoom(int room, base::TimeTicks now, base::TimeDelta frame) {
    if (!room_at_.is_null() && room == room_) {
      return;
    }
    if (!room_at_.is_null()) {
      const double elapsed = std::max(now - room_at_, frame).InSecondsF();
      const double growth = (room - room_) / elapsed;
      // While it keeps growing. A slide turned round starts from rest, and
      // the change from shrinking would look like a leap.
      speedup_ =
          growth > 0.0 && growth_ > 0.0 ? (growth - growth_) / elapsed : 0.0;
      growth_ = growth;
    }
    room_ = room;
    room_at_ = now;
  }

  // How much wider than now the room will be while the frame for a width
  // given now is on screen: from when the renderer answers, as long as it
  // took the last time (or a frame before it answered once), to when its
  // frame for the width after it comes, two frames later at most for a
  // renderer that keeps up. At the speed the room grows and as that changes,
  // so a slide that speeds up doesn't leave the page behind. None while the
  // room shrinks.
  int GetLead(base::TimeDelta frame) const {
    const double horizon =
        (std::min(latency_.value_or(frame), budget_) + 2 * frame).InSecondsF();
    const double lead = growth_ * horizon + speedup_ * horizon * horizon / 2;
    return lead > 0.0 ? base::ClampCeil(lead) : 0;
  }

  void Give(int width, base::TimeTicks now) {
    if (width == width_) {
      return;
    }
    width_ = width;
    // A page without a renderer to wait for, as one that crashed, takes each
    // width as it comes. A width given before the renderer answered the one
    // before doesn't start the wait again: it has waited since that one.
    if (!widget_.IsObserving()) {
      given_ = base::TimeTicks();
    } else if (given_.is_null()) {
      given_ = now;
    }
  }

  // content::RenderWidgetHostObserver:
  void RenderWidgetHostDidUpdateVisualProperties(
      content::RenderWidgetHost* widget_host) override {
    if (given_.is_null()) {
      return;
    }
    latency_ = base::TimeTicks::Now() - given_;
    if (*latency_ > budget_) {
      held_ = true;
    }
    given_ = base::TimeTicks();
  }
  void RenderWidgetHostDestroyed(
      content::RenderWidgetHost* widget_host) override {
    widget_.Reset();
    given_ = base::TimeTicks();
  }

  // The width the page was given last.
  int width_;
  // When, while its renderer hasn't laid it out at that width, or at one
  // before it that it was given while it hadn't.
  base::TimeTicks given_;
  // How long its renderer took to answer the last time.
  std::optional<base::TimeDelta> latency_;
  // Whether it keeps its width to the end of the slide.
  bool held_ = false;
  // The width a widening page ends with.
  std::optional<int> end_;
  // The container's room at the last change of it and when that was, and how
  // fast it grew then, see MeasureRoom().
  int room_;
  base::TimeTicks room_at_;
  double growth_ = 0.0;
  double speedup_ = 0.0;
  base::TimeDelta budget_ = kMinResizeBudget;
  base::ScopedObservation<content::RenderWidgetHost,
                          content::RenderWidgetHostObserver>
      widget_{this};
};

namespace {

DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(PageSlide, kPageSlideKey)
DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(PagePacer, kPagePacerKey)

BrowserView* GetBrowserViewOf(const views::View& view) {
  const views::Widget* const widget = view.GetWidget();
  return widget ? BrowserView::GetBrowserViewForNativeWindow(
                      widget->GetNativeWindow())
                : nullptr;
}

}  // namespace

base::TimeDelta GetResizeBudget(float refresh_rate) {
  return std::max(
      kMinResizeBudget,
      base::Seconds(kResizeBudgetFrames / GetRefreshRate(refresh_rate)));
}

void UpdatePageSlide(MultiContentsView& contents,
                     std::optional<int> sidebar_room,
                     std::optional<int> side_panel_room,
                     bool side_panel_closing) {
  PageSlide slide;
  slide.sliding = sidebar_room.has_value() || side_panel_room.has_value();
  const bool sidebar_leaves =
      sidebar_room && IsSidebarSlidingOut(GetBrowserViewOf(contents));
  const bool side_panel_leaves = side_panel_room && side_panel_closing;
  // The page widens to the end only while nothing that slides comes: it gets
  // the room of what leaves, and loses no room to anything.
  if (slide.sliding && (!sidebar_room || sidebar_leaves) &&
      (!side_panel_room || side_panel_leaves)) {
    slide.widening =
        (sidebar_leaves ? *sidebar_room : 0) +
        (side_panel_leaves ? *side_panel_room : 0) +
        GetPageWidthGainedWithout(contents, sidebar_leaves, side_panel_leaves);
  }
  PageSlide* current = contents.GetProperty(kPageSlideKey);
  if (current ? *current == slide : !slide.sliding) {
    return;
  }
  if (!current) {
    current =
        contents.SetProperty(kPageSlideKey, std::make_unique<PageSlide>());
  }
  *current = slide;
  // Called from the browser view's layout: no way up from here.
  contents.InvalidateLayout(/*avoid_propagate_during_layout=*/true);
}

std::optional<gfx::Outsets> PaceSlidingPage(
    MultiContentsView& contents,
    ContentsContainerView& container,
    const views::ProposedLayout& layout) {
  const PageSlide* const slide = contents.GetProperty(kPageSlideKey);
  const views::ChildLayout* const child = layout.GetLayoutFor(&container);
  if (!slide || !slide->sliding || !child || !child->visible ||
      child->bounds.IsEmpty()) {
    // At rest: laid out in its room.
    container.ClearProperty(kPagePacerKey);
    return std::nullopt;
  }
  const int room = child->bounds.width();
  std::optional<int> widening = slide->widening;
  // Panes side by side share what the page gains as they share its width
  // (MultiContentsView::GetViewSizes()), more or less: a pane that ends a
  // pixel off is laid out once more at the end.
  if (widening && contents.IsInSplitView()) {
    int panes = 0;
    for (const auto& pane : contents.contents_container_views()) {
      const views::ChildLayout* const pane_layout =
          layout.GetLayoutFor(pane.get());
      if (pane_layout && pane_layout->visible &&
          pane_layout->bounds.y() == child->bounds.y()) {
        panes += pane_layout->bounds.width();
      }
    }
    if (panes > room) {
      widening = base::ClampRound(*widening * static_cast<double>(room) /
                                  static_cast<double>(panes));
    }
  }
  PagePacer* pacer = container.GetProperty(kPagePacerKey);
  if (!pacer) {
    pacer = container.SetProperty(
        kPagePacerKey, std::make_unique<PagePacer>(container.width()));
  }
  const int width = pacer->Pace(container, room, widening);
  if (width <= room) {
    return std::nullopt;
  }
  // Beyond the room's right edge in the window, which is its trailing one in
  // the mirrored layout of a right-to-left language.
  const int beyond = width - room;
  return base::i18n::IsRTL() ? gfx::Outsets::TLBR(0, beyond, 0, 0)
                             : gfx::Outsets::TLBR(0, 0, 0, beyond);
}

}  // namespace zelium
