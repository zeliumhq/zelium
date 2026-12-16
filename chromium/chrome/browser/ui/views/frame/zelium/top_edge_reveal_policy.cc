// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/frame/zelium/top_edge_reveal_policy.h"

#include <algorithm>

#include "base/numerics/safe_conversions.h"
#include "ui/gfx/geometry/vector2d.h"

namespace zelium {

TopEdgeRevealPolicy::TopEdgeRevealPolicy() = default;

TopEdgeRevealPolicy::~TopEdgeRevealPolicy() = default;

TopEdgeRevealPolicy::Verdict TopEdgeRevealPolicy::OnPointerMove(
    const gfx::Point& point,
    base::TimeTicks now,
    bool pressed,
    const Window& window) {
  // A pointer that comes back from out of the window has moved nowhere known
  // since its last move here, and is heading nowhere known yet.
  if (pointer_left_) {
    pointer_left_ = false;
    last_move_.reset();
    previous_move_.reset();
    arriving_ = true;
  }
  // Not a move that goes nowhere: Aura sends one when what is under the
  // pointer changes, and it took a pointer that came down into the band for
  // one going along it.
  const bool moved = !last_move_ || last_move_->point != point;
  if (moved) {
    previous_move_ = last_move_;
    last_move_ = Move{point, now};
  }
  Verdict verdict = Evaluate(point, pressed, window);
  // Nor does such a move open the bar or keep it from closing: the pointer
  // is where it was, and what moved is what is under it. A side panel closed
  // with its close button slides out from under the pointer, and the page's
  // column, with the bar's row in it, comes under it: the open bar stayed,
  // the window's close button right under the pointer that had just clicked
  // the side panel's. Nor may the bar wait for its timer then, the window's
  // close button there for a second click: it closes at once.
  if (!moved && verdict == Verdict::kReveal) {
    verdict = window.bar_open && last_verdict_ == Verdict::kHide
                  ? Verdict::kHideNow
                  : Verdict::kNone;
  }
  return Remember(verdict);
}

TopEdgeRevealPolicy::Verdict TopEdgeRevealPolicy::Update(
    const gfx::Point& cursor,
    bool pressed,
    const Window& window) {
  return Remember(Evaluate(cursor, pressed, window));
}

TopEdgeRevealPolicy::Verdict TopEdgeRevealPolicy::Remember(Verdict verdict) {
  if (verdict != Verdict::kNone) {
    last_verdict_ = verdict;
  }
  return verdict;
}

TopEdgeRevealPolicy::Verdict TopEdgeRevealPolicy::Evaluate(
    const gfx::Point& cursor,
    bool pressed,
    const Window& window) {
  // The pointer is out of the window, and the last place it is known to have
  // been at is where it left: the bar closes by its timer.
  if (pointer_left_) {
    return Verdict::kNone;
  }
  // Below the band a pointer that came in is no longer coming in.
  if (cursor.y() >= window.area.y() + kRevealZoneHeight) {
    arriving_ = false;
  }
  // Right above the buttons a pointer that came in over the top edge opens
  // the bar on its first move, or moving down a pixel: going up it would
  // have to leave the window again. It was taken for one on its way down to
  // the page, and the bar stayed closed under it.
  const bool opens =
      window.bar_open || IsHeadingUp(window) ||
      (arriving_ && IsNearControls(cursor.x(), kArrivalReach, window));
  if (!opens || !WantsBar(cursor, pressed, window)) {
    return Verdict::kHide;
  }
  return Verdict::kReveal;
}

bool TopEdgeRevealPolicy::OnPointerLeft(base::TimeTicks exited_at,
                                        bool pressed,
                                        const Window& window) {
  const bool reveal = !pressed && LeftOverTopEdge(exited_at, window);
  pointer_left_ = true;
  return reveal;
}

bool TopEdgeRevealPolicy::WantsBar(gfx::Point cursor,
                                   bool pressed,
                                   const Window& window) const {
  if (!window.can_open) {
    return false;
  }
  const gfx::Rect& bounds = window.bounds;
  gfx::Rect reach = bounds;
  reach.Outset(kBorderReach);
  if (bounds.IsEmpty() || !reach.Contains(cursor)) {
    return false;
  }
  // On the window's border is at the edge beside it.
  cursor.SetToMax(bounds.origin());
  cursor.SetToMin(bounds.bottom_right() - gfx::Vector2d(1, 1));
  const gfx::Rect& area = window.area;
  if (cursor.x() < area.x() || cursor.x() >= area.right()) {
    return false;
  }
  // The pointer above a floating strip is on its way to the strip's first
  // row, not to the bar; once the bar is open, the strip hangs under the
  // bar's row. The room between the strip and the window's edge is the
  // strip's too, as it is for what keeps the strip out.
  const gfx::Rect& strip = window.floating_strip;
  if (!window.bar_open && !strip.IsEmpty() &&
      cursor.x() >= strip.x() - kFloatingStripLeeway &&
      cursor.x() < strip.right() + kFloatingStripLeeway) {
    return false;
  }
  if (!window.bar_open) {
    return !pressed && cursor.y() < area.y() + kRevealZoneHeight;
  }
  // The row alone, not the card's rounded top that shows under it, and
  // nothing below: a pointer that rested on the page there, up to 74 DIP
  // from the window's top, kept the bar open until it moved ("иногда оно
  // ... остается на экране надолго, пока я не пошевелю мышкой", the user,
  // 2026-12-13). kHideDelay forgives a pointer that strays below.
  return cursor.y() < area.y() + window.bar_height;
}

// One that comes in over the top edge crosses the band that opens the bar on
// its way down to the page, and the bar opened and closed again for it
// ("когда я курсор внутрь окна завожу - оно открывается и быстро
// скрывается", the user, 2026-12-13): its first move has none before it, and
// it goes along the edge for nothing until it is below the band.
bool TopEdgeRevealPolicy::IsHeadingUp(const Window& window) const {
  if (!last_move_ || !previous_move_ ||
      last_move_->time - previous_move_->time > kMaxHeadingGap) {
    return false;
  }
  const int dy = last_move_->point.y() - previous_move_->point.y();
  return dy < 0 ||
         (dy == 0 && !arriving_ && last_move_->point.y() <= window.area.y());
}

bool TopEdgeRevealPolicy::LeftOverTopEdge(base::TimeTicks exited_at,
                                          const Window& window) const {
  if (!last_move_) {
    return false;
  }
  const gfx::Rect& bounds = window.bounds;
  gfx::Point exit = last_move_->point;
  if (bounds.Contains(exit) && previous_move_ &&
      exited_at - last_move_->time <= kMaxMoveGap &&
      last_move_->time - previous_move_->time <= kMaxMoveGap) {
    // The edge the pointer was heading for, when it was a step or two from
    // it; from further away it went into another window that lies over this
    // one.
    const gfx::Vector2d step = last_move_->point - previous_move_->point;
    double steps = kMaxStepsToEdge + 1;
    if (step.y() < 0) {
      steps = static_cast<double>(exit.y()) / -step.y();
    }
    if (step.x() > 0) {
      steps = std::min(
          steps, static_cast<double>(bounds.right() - 1 - exit.x()) / step.x());
    } else if (step.x() < 0) {
      steps = std::min(steps, static_cast<double>(exit.x()) / -step.x());
    }
    if (steps <= kMaxStepsToEdge) {
      exit += gfx::Vector2d(base::ClampRound(step.x() * steps),
                            base::ClampRound(step.y() * steps));
    }
  }
  // The side edge beside the bar's buttons is the top edge's end. Not when
  // the tab strip is on that side, nor a side panel, which the page's column
  // stops at: the edge is theirs then.
  const bool area_at_side_edge = window.buttons_on_right
                                     ? window.area.right() >= bounds.right()
                                     : window.area.x() <= bounds.x();
  if (!window.strip_on_buttons_side && area_at_side_edge &&
      exit.y() < window.area.y() + kCornerReach &&
      (window.buttons_on_right ? exit.x() >= bounds.right() - 1
                               : exit.x() <= bounds.x())) {
    exit.set_y(std::min(exit.y(), bounds.y()));
  }
  // Only near the buttons: a pointer that leaves over the rest of the top
  // edge is on its way to what is above the window, and the bar opened
  // behind it for nothing.
  if (!IsNearControls(exit.x(), kCornerReach, window)) {
    return false;
  }
  return WantsBar(exit, /*pressed=*/false, window);
}

// static
bool TopEdgeRevealPolicy::IsNearControls(int x,
                                         int reach,
                                         const Window& window) {
  const int width = window.buttons_width + reach;
  return window.buttons_on_right ? x >= window.area.right() - width
                                 : x < window.area.x() + width;
}

}  // namespace zelium
