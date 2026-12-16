// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_TOP_EDGE_REVEAL_POLICY_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_TOP_EDGE_REVEAL_POLICY_H_

#include <optional>

#include "base/time/time.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/rect.h"

namespace zelium {

// When the bar with the window buttons over the page (window_controls.h)
// opens for the pointer and when it may close, from the pointer's moves over
// the browser window and its leaving the window. Knows nothing of views: the
// window it decides for is a Window, given with every call, and the pointer
// is a point and a time. Its only state is where the pointer was last.
//
// The bar opens for a pointer that
// - goes up into the band along the window's top edge (kRevealZoneHeight),
//   or along the edge itself;
// - comes into the window over its top edge right above the buttons
//   (kArrivalReach), whichever way it goes on: on its way to them;
// - leaves the window over its top edge or the side edge beside the buttons
//   close to them (kCornerReach): flicked at one, it overshot.
// Not for one that comes in over the top edge elsewhere, on its way down to
// the page. The open bar stays while the pointer is on its row, and closes
// kHideDelay after it left the row, for the page or out of the window.
//
// All of that only above the page's column (Window::area), between the tab
// strip and a side panel: the top edge above either is theirs, as is the
// side edge beside them, and the bar would cover the side panel's header.
//
// See docs/compact-layout.md, "In a bar that slides over the page".
class TopEdgeRevealPolicy {
 public:
  // The band along the window's top edge that opens the bar, at once, as the
  // window's side edge opens the tab strip in compact mode: a pointer flicked
  // at the window buttons is in it for one event or two.
  static constexpr int kRevealZoneHeight = 8;
  // The window's border around the browser view, where the window is
  // resized, counts as the edge next to it, up to this far out.
  static constexpr int kBorderReach = 16;
  // How long the bar stays once the pointer is off it, on the page or out of
  // the window alike. It was 450 ms on the page and 1000 ms out of the
  // window, for a pointer aimed at a window button of a small window that
  // overshoots, and the user saw no sense in it ("по какой логике оно
  // скрывается", 2026-12-13). A pointer that overshoots still has the time
  // to come back.
  static constexpr base::TimeDelta kHideDelay = base::Milliseconds(600);
  // Two moves of the pointer further apart than this say nothing about the
  // steps it takes towards the edge it leaves the window over.
  static constexpr base::TimeDelta kMaxMoveGap = base::Milliseconds(100);
  // Nor, further apart than this, about where it is heading: a pointer that
  // rested in the band and moves on a pixel seconds later is not going up.
  static constexpr base::TimeDelta kMaxHeadingGap = base::Milliseconds(250);
  // A pointer that left the window is taken to have crossed the top edge
  // when it was within this many of its last steps from it. Mice that report
  // 125 times a second move 40 DIP a step in a flick, more than the band is
  // tall.
  static constexpr int kMaxStepsToEdge = 2;
  // How far beside the window buttons a pointer aimed at them may leave the
  // window, below the window's corner over the side edge or past the buttons
  // over the top edge: from the middle of the window it comes at the corner
  // at an angle, and misses it by more than the bar is tall.
  static constexpr int kCornerReach = 96;
  // How far beside the window buttons a pointer that comes into the window
  // over its top edge opens the bar right away, whichever way it goes: the
  // width of one window button. Where it comes in is known, not guessed from
  // its last steps as where one leaves is, so less than kCornerReach: one
  // that comes in further along is on its way to the page, such as to a
  // site's own buttons at its top, which the open bar would cover.
  static constexpr int kArrivalReach = 40;
  // Compact mode keeps a strip that floats over the page while the pointer is
  // this close to it (kZenModeChromeHoverLeeway in browser_view.cc), which is
  // also the strip's distance from the window's edge.
  static constexpr int kFloatingStripLeeway = 8;

  // The browser window as the policy sees it at the time of a call, in the
  // browser view's layout coordinates, which are mirrored in a right-to-left
  // window.
  struct Window {
    // The browser view's bounds, in its own coordinates.
    gfx::Rect bounds;
    // The page's column, as last laid out: the part of the browser view
    // beside the tab strip and beside a side panel, as much of it as shows
    // while it slides in or out. The bar opens at its top, and lies over it
    // alone.
    gfx::Rect area;
    // The strip's place as last laid out while it floats over the page (a
    // hidden sidebar, compact mode's unpinned one); empty otherwise.
    gfx::Rect floating_strip;
    // Whether the window buttons are at the right of `area`, in the layout's
    // coordinates.
    bool buttons_on_right = true;
    // How wide the window buttons are together, the room at the window's
    // edge included.
    int buttons_width = 0;
    // Whether the tab strip is on the buttons' side of the window: the side
    // edge beside the buttons is the strip's then, not the top edge's end.
    bool strip_on_buttons_side = false;
    // How tall the open bar's row is, GetBarHeight(): 40 DIP, 44 with
    // spacious density.
    int bar_height = 0;
    // Whether the bar may open at all: it is over the page, not in the strip
    // nor on the top bar, and the frame draws a title bar (not in
    // fullscreen, nor with the system title bar).
    bool can_open = false;
    // Whether the bar is open, or opening.
    bool bar_open = false;
  };

  // What to do with the bar after a look at the pointer.
  enum class Verdict {
    // The pointer is out of the window, and the last place it is known to
    // have been at is where it left: the bar closes by its timer.
    kNone,
    // Open the bar, or keep it open: no closing.
    kReveal,
    // Let the bar close kHideDelay from now, unless it is closing already.
    kHide,
    // Close the bar at once, without its slide: its row came under a pointer
    // that had left it and hasn't moved since, see OnPointerMove().
    kHideNow,
  };

  TopEdgeRevealPolicy();
  TopEdgeRevealPolicy(const TopEdgeRevealPolicy&) = delete;
  TopEdgeRevealPolicy& operator=(const TopEdgeRevealPolicy&) = delete;
  ~TopEdgeRevealPolicy();

  // The pointer moved to `point`, or came into the window there, at `now`,
  // with a mouse button `pressed` or not. A pressed button is a drag (a text
  // selection, a scrollbar) that only passes by: it doesn't open the bar but
  // may keep it. A move to where the pointer was, which Aura sends when what
  // is under the pointer changes, may let the bar close but neither opens it
  // nor keeps it: kNone then, or kHideNow when the open bar's row came under
  // a pointer that had left it, with the window's close button maybe.
  Verdict OnPointerMove(const gfx::Point& point,
                        base::TimeTicks now,
                        bool pressed,
                        const Window& window);

  // Looks at the pointer, at `cursor` still, again: the window or the bar
  // moved away from under it, and it may not move soon.
  Verdict Update(const gfx::Point& cursor, bool pressed, const Window& window);

  // The pointer left the window at `exited_at`, for good and not for a child
  // window of it or a bubble of its own: the caller tells those apart.
  // Returns whether the bar opens for it, when it left over the top edge near
  // the buttons, on its way to one most likely: the bar is there when the
  // pointer comes back, as the tab strip of compact mode is for a pointer
  // that left over the side edge. From now on the pointer is out of the
  // window, see pointer_left().
  bool OnPointerLeft(base::TimeTicks exited_at,
                     bool pressed,
                     const Window& window);

  // Whether the pointer has left the window since its last move here; until
  // the first move, where it is is not known either. Its last position is
  // stale then: a Wayland leave carries none, so the bar would stay open for
  // good.
  bool pointer_left() const { return pointer_left_; }

  // Whether the pointer at `cursor` wants the bar: on the closed bar's band,
  // with no button pressed, or on the open bar's row. Not above a floating
  // strip, on its way to the strip's first row, while the bar is closed.
  bool WantsBar(gfx::Point cursor, bool pressed, const Window& window) const;

  // Whether the pointer's last move went up, or along the window's very top
  // edge, which a pointer pushed against the top of the screen moves along
  // only; not from a move long before, which the pointer rested after.
  bool IsHeadingUp(const Window& window) const;

  // Whether the pointer, which left the window at `exited_at`, went out over
  // the part of the top edge that opens the bar, or over the window's side
  // edge next to the window buttons: a pointer flicked at the close button
  // leaves over either. A leave says nothing of where, on Wayland: the last
  // moves do.
  bool LeftOverTopEdge(base::TimeTicks exited_at, const Window& window) const;

 private:
  struct Move {
    gfx::Point point;
    base::TimeTicks time;
  };

  // Whether `x` is above the window buttons or within `reach` beside them,
  // towards the middle of the window.
  static bool IsNearControls(int x, int reach, const Window& window);

  // What Update() says, without remembering it.
  Verdict Evaluate(const gfx::Point& cursor,
                   bool pressed,
                   const Window& window);
  // Keeps `verdict` as the last one said, unless it is kNone, and returns it.
  Verdict Remember(Verdict verdict);

  // The pointer's last two moves over the window.
  std::optional<Move> last_move_;
  std::optional<Move> previous_move_;
  // See pointer_left().
  bool pointer_left_ = true;
  // Whether the pointer came into the window from out of it and has stayed
  // in the band along the top edge since.
  bool arriving_ = false;
  // What OnPointerMove() or Update() last said other than kNone.
  Verdict last_verdict_ = Verdict::kNone;
};

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_TOP_EDGE_REVEAL_POLICY_H_
