// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/frame/zelium/top_edge_reveal_policy.h"

#include <initializer_list>
#include <memory>
#include <ostream>
#include <string>

#include "base/time/time.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/rect.h"

namespace zelium {

void PrintTo(TopEdgeRevealPolicy::Verdict verdict, std::ostream* os) {
  switch (verdict) {
    case TopEdgeRevealPolicy::Verdict::kNone:
      *os << "kNone";
      return;
    case TopEdgeRevealPolicy::Verdict::kReveal:
      *os << "kReveal";
      return;
    case TopEdgeRevealPolicy::Verdict::kHide:
      *os << "kHide";
      return;
    case TopEdgeRevealPolicy::Verdict::kHideNow:
      *os << "kHideNow";
      return;
  }
}

namespace {

using Verdict = TopEdgeRevealPolicy::Verdict;

// A 1200 x 800 window with the tab strip docked on the side away from the
// window buttons, 300 DIP wide, three 40 DIP buttons, and the bar's row as
// tall as with normal density.
constexpr int kWindowWidth = 1200;
constexpr int kWindowHeight = 800;
constexpr int kStripWidth = 300;
constexpr int kButtonsWidth = 3 * 40;
constexpr int kBarHeight = 40;
constexpr int kSpaciousBarHeight = 44;
// A side panel such as "Customize" or "Bookmarks", as wide as Chromium's
// default.
constexpr int kSidePanelWidth = 320;
// A mouse that reports 125 times a second.
constexpr base::TimeDelta kStep = base::Milliseconds(8);

// Every test runs with the buttons on the right and, mirrored, on the left.
// The points and rectangles in the tests are as with the buttons on the
// right; P() and R() mirror them with the buttons on the left.
class TopEdgeRevealPolicyTest : public testing::TestWithParam<bool> {
 protected:
  TopEdgeRevealPolicyTest() {
    window_.bounds = gfx::Rect(0, 0, kWindowWidth, kWindowHeight);
    window_.area = R(kStripWidth, 0, kWindowWidth - kStripWidth, kWindowHeight);
    window_.buttons_on_right = buttons_on_right();
    window_.buttons_width = kButtonsWidth;
    window_.strip_on_buttons_side = false;
    window_.bar_height = kBarHeight;
    window_.can_open = true;
    window_.bar_open = false;
  }

  bool buttons_on_right() const { return GetParam(); }

  gfx::Point P(int x, int y) const {
    return gfx::Point(buttons_on_right() ? x : kWindowWidth - 1 - x, y);
  }

  gfx::Rect R(int x, int y, int width, int height) const {
    return gfx::Rect(buttons_on_right() ? x : kWindowWidth - x - width, y,
                     width, height);
  }

  // A pointer that has not been in the window yet, and a closed bar.
  void Reset() {
    policy_ = std::make_unique<TopEdgeRevealPolicy>();
    window_.bar_open = false;
  }

  // Moves the pointer to P(x, y) `after` its last move. The bar opens on
  // kReveal, as WindowControls opens it, and closes on kHideNow; it stays
  // open on kHide, whose timer the tests leave running, and closes with
  // CloseBar().
  Verdict MoveTo(int x,
                 int y,
                 base::TimeDelta after = kStep,
                 bool pressed = false) {
    now_ += after;
    const Verdict verdict =
        policy_->OnPointerMove(P(x, y), now_, pressed, window_);
    if (verdict == Verdict::kReveal) {
      window_.bar_open = true;
    } else if (verdict == Verdict::kHideNow) {
      window_.bar_open = false;
    }
    return verdict;
  }

  Verdict MovePressedTo(int x, int y) {
    return MoveTo(x, y, kStep, /*pressed=*/true);
  }

  // Takes the pointer out of the window `after` its last move; returns
  // whether that opened the bar.
  bool Leave(base::TimeDelta after = kStep, bool pressed = false) {
    now_ += after;
    const bool reveal = policy_->OnPointerLeft(now_, pressed, window_);
    if (reveal) {
      window_.bar_open = true;
    }
    return reveal;
  }

  // Moves the pointer through `points`, kStep apart, none of them in the band
  // along the top edge, and out of the window kStep after the last; returns
  // whether the leave opened the bar. The points are as with the buttons on
  // the right, as MoveTo()'s are.
  bool FlickOut(std::initializer_list<gfx::Point> points) {
    for (const gfx::Point& point : points) {
      MoveTo(point.x(), point.y());
    }
    EXPECT_FALSE(window_.bar_open) << "a move opened the bar, not the leave";
    return Leave();
  }

  // The hide timer fired.
  void CloseBar() { window_.bar_open = false; }

  // A side panel kSidePanelWidth wide on the buttons' side of the window, or
  // on the strip's, `shown` of it in sight as it slides in or out: the page's
  // column stops where it begins, as the browser's layout gives it. Returns
  // the side panel's first x on the buttons' side, as P() takes it.
  int ShowSidePanel(double shown, bool on_buttons_side = true) {
    const int room = static_cast<int>(kSidePanelWidth * shown);
    window_.area = on_buttons_side
                       ? R(kStripWidth, 0, kWindowWidth - kStripWidth - room,
                           kWindowHeight)
                       : R(kStripWidth + room, 0,
                           kWindowWidth - kStripWidth - room, kWindowHeight);
    return kWindowWidth - room;
  }

  std::unique_ptr<TopEdgeRevealPolicy> policy_ =
      std::make_unique<TopEdgeRevealPolicy>();
  TopEdgeRevealPolicy::Window window_;
  base::TimeTicks now_ = base::TimeTicks() + base::Seconds(1);
};

INSTANTIATE_TEST_SUITE_P(All,
                         TopEdgeRevealPolicyTest,
                         testing::Bool(),
                         [](const testing::TestParamInfo<bool>& info) {
                           return std::string(info.param ? "ButtonsOnRight"
                                                         : "ButtonsOnLeft");
                         });

// The values docs/compact-layout.md describes.
TEST(TopEdgeRevealPolicyConstantsTest, Documented) {
  EXPECT_EQ(8, TopEdgeRevealPolicy::kRevealZoneHeight);
  EXPECT_EQ(16, TopEdgeRevealPolicy::kBorderReach);
  EXPECT_EQ(base::Milliseconds(600), TopEdgeRevealPolicy::kHideDelay);
  EXPECT_EQ(base::Milliseconds(100), TopEdgeRevealPolicy::kMaxMoveGap);
  EXPECT_EQ(base::Milliseconds(250), TopEdgeRevealPolicy::kMaxHeadingGap);
  EXPECT_EQ(2, TopEdgeRevealPolicy::kMaxStepsToEdge);
  EXPECT_EQ(96, TopEdgeRevealPolicy::kCornerReach);
  EXPECT_EQ(40, TopEdgeRevealPolicy::kArrivalReach);
  EXPECT_LT(TopEdgeRevealPolicy::kArrivalReach,
            TopEdgeRevealPolicy::kCornerReach);
}

// Until its first move the pointer is taken to be out of the window, and the
// bar is left to its timer.
TEST_P(TopEdgeRevealPolicyTest, NothingKnownBeforeTheFirstMove) {
  EXPECT_TRUE(policy_->pointer_left());
  EXPECT_EQ(Verdict::kNone, policy_->Update(P(1180, 2), false, window_));
  EXPECT_FALSE(policy_->IsHeadingUp(window_));
  EXPECT_FALSE(Leave());
}

TEST_P(TopEdgeRevealPolicyTest, MoveUpIntoBandOpens) {
  EXPECT_EQ(Verdict::kHide, MoveTo(600, 200));
  EXPECT_EQ(Verdict::kHide, MoveTo(600, 100));
  EXPECT_TRUE(policy_->IsHeadingUp(window_));
  EXPECT_EQ(Verdict::kReveal, MoveTo(600, 7));
  EXPECT_TRUE(window_.bar_open);
}

TEST_P(TopEdgeRevealPolicyTest, MoveUpBelowBandDoesNotOpen) {
  MoveTo(600, 200);
  EXPECT_EQ(Verdict::kHide, MoveTo(600, 8));
  EXPECT_FALSE(window_.bar_open);
}

// A pointer that comes into the window over the top edge right above the
// buttons is on its way to them: the bar opens on its first move, whichever
// way it goes, within kArrivalReach of them.
TEST_P(TopEdgeRevealPolicyTest, ArrivalAboveButtonsOpensAtOnce) {
  EXPECT_EQ(Verdict::kReveal, MoveTo(1180, 3));
  EXPECT_FALSE(policy_->pointer_left());

  // Moving down a pixel: going up it would have to leave the window again.
  Reset();
  EXPECT_EQ(Verdict::kReveal, MoveTo(1100, 0));
  CloseBar();
  EXPECT_FALSE(policy_->IsHeadingUp(window_));
  EXPECT_EQ(Verdict::kReveal, MoveTo(1100, 1));

  // The last x within kArrivalReach of the buttons, and the first beyond.
  const int reach_start =
      kWindowWidth - kButtonsWidth - TopEdgeRevealPolicy::kArrivalReach;
  Reset();
  EXPECT_EQ(Verdict::kReveal, MoveTo(reach_start, 2));
  Reset();
  EXPECT_EQ(Verdict::kHide, MoveTo(reach_start - 1, 2));
}

// One that comes in further along is on its way to the page, such as to a
// site's own buttons at its top: it crosses the band for nothing, and goes
// along the edge for nothing until it is below the band.
TEST_P(TopEdgeRevealPolicyTest, ArrivalElsewhereDoesNotOpen) {
  EXPECT_EQ(Verdict::kHide, MoveTo(600, 0));
  EXPECT_EQ(Verdict::kHide, MoveTo(620, 0));
  EXPECT_FALSE(policy_->IsHeadingUp(window_));
  EXPECT_EQ(Verdict::kHide, MoveTo(620, 4));
  EXPECT_EQ(Verdict::kHide, MoveTo(640, 4));
  EXPECT_EQ(Verdict::kHide, MoveTo(640, 30));
  EXPECT_FALSE(window_.bar_open);
  // Below the band it is no longer coming in, and going back up opens.
  EXPECT_EQ(Verdict::kReveal, MoveTo(640, 4));
}

// A pointer that flicks up out of the window at 40 DIP a step may have no
// event in the 8 DIP band: where it left is where its last steps lead, when
// it was kMaxStepsToEdge of them or fewer from the top edge.
TEST_P(TopEdgeRevealPolicyTest, FastFlickOverTopEdgeOpens) {
  EXPECT_TRUE(FlickOut({{1150, 140}, {1150, 100}, {1150, 60}, {1150, 20}}));
  EXPECT_TRUE(policy_->pointer_left());
}

TEST_P(TopEdgeRevealPolicyTest, FlickFromMaxStepsToEdgeOpens) {
  // 80 DIP from the edge at 40 DIP a step: two steps.
  EXPECT_TRUE(FlickOut({{1150, 160}, {1150, 120}, {1150, 80}}));
  // A pixel further: more than two steps, and the pointer went into another
  // window that lies over this one.
  Reset();
  EXPECT_FALSE(FlickOut({{1150, 161}, {1150, 121}, {1150, 81}}));
}

TEST_P(TopEdgeRevealPolicyTest, SlowMovesSayNothingOfTheExit) {
  // The leave long after the last move.
  MoveTo(1150, 100);
  MoveTo(1150, 60);
  MoveTo(1150, 20);
  EXPECT_FALSE(Leave(TopEdgeRevealPolicy::kMaxMoveGap + kStep));
  EXPECT_FALSE(window_.bar_open);

  // The last two moves far apart.
  Reset();
  MoveTo(1150, 100);
  MoveTo(1150, 60);
  MoveTo(1150, 20, TopEdgeRevealPolicy::kMaxMoveGap + kStep);
  EXPECT_FALSE(Leave());

  // Both at the limit.
  Reset();
  MoveTo(1150, 100);
  MoveTo(1150, 60);
  MoveTo(1150, 20, TopEdgeRevealPolicy::kMaxMoveGap);
  EXPECT_TRUE(Leave(TopEdgeRevealPolicy::kMaxMoveGap));
}

// A pointer that leaves over the rest of the top edge is on its way to what
// is above the window.
TEST_P(TopEdgeRevealPolicyTest, LeavingFarFromButtonsDoesNotOpen) {
  EXPECT_FALSE(FlickOut({{600, 100}, {600, 60}, {600, 20}}));
  EXPECT_FALSE(window_.bar_open);
}

TEST_P(TopEdgeRevealPolicyTest, LeavingWithinCornerReachOpens) {
  const int reach_start =
      kWindowWidth - kButtonsWidth - TopEdgeRevealPolicy::kCornerReach;
  EXPECT_TRUE(
      FlickOut({{reach_start, 100}, {reach_start, 60}, {reach_start, 20}}));
  Reset();
  EXPECT_FALSE(FlickOut(
      {{reach_start - 1, 100}, {reach_start - 1, 60}, {reach_start - 1, 20}}));
}

// From the middle of the window a pointer comes at the corner at an angle and
// leaves over the side edge below it: that edge counts as the top edge's end
// kCornerReach down from the corner. Not when the tab strip is on that side,
// whose edge it is.
TEST_P(TopEdgeRevealPolicyTest, DiagonalExitThroughCornerOpens) {
  // At 45°, out over the side edge 41 DIP below the corner.
  EXPECT_TRUE(FlickOut({{1100, 140}, {1140, 100}, {1180, 60}}));
}

TEST_P(TopEdgeRevealPolicyTest, DiagonalExitBesideStripDoesNotOpen) {
  // The strip on the buttons' side floats over the page, as a hidden sidebar
  // does, out of the window now: the bar is over the page.
  window_.strip_on_buttons_side = true;
  window_.area = R(0, 0, kWindowWidth, kWindowHeight);
  window_.floating_strip = R(kWindowWidth, 8, 280, kWindowHeight - 16);
  EXPECT_FALSE(FlickOut({{1100, 140}, {1140, 100}, {1180, 60}}));
  // Over the top edge it still opens.
  Reset();
  EXPECT_TRUE(FlickOut({{1150, 100}, {1150, 60}, {1150, 20}}));
}

TEST_P(TopEdgeRevealPolicyTest, ExitOverSideEdgeOpensWithinCornerReach) {
  // Out 51 DIP below the corner.
  EXPECT_TRUE(FlickOut({{1120, 130}, {1160, 90}}));
  // Out 121 DIP below it.
  Reset();
  EXPECT_FALSE(FlickOut({{1120, 200}, {1160, 160}}));
}

// A pointer that rested in the band and moves on a pixel seconds later is not
// going up: only two moves within kMaxHeadingGap say where it heads.
TEST_P(TopEdgeRevealPolicyTest, StaleRestingPointerIsNotHeadingUp) {
  MoveTo(600, 200);
  // A drag brings it into the band without opening the bar.
  EXPECT_EQ(Verdict::kHide, MovePressedTo(600, 6));
  EXPECT_EQ(Verdict::kHide,
            MoveTo(600, 5, TopEdgeRevealPolicy::kMaxHeadingGap + kStep));
  EXPECT_FALSE(policy_->IsHeadingUp(window_));
  EXPECT_FALSE(window_.bar_open);

  // Just past the limit.
  Reset();
  MoveTo(600, 200);
  MovePressedTo(600, 6);
  EXPECT_EQ(Verdict::kHide, MoveTo(600, 5,
                                   TopEdgeRevealPolicy::kMaxHeadingGap +
                                       base::Milliseconds(1)));

  // At the limit it is still heading up.
  Reset();
  MoveTo(600, 200);
  MovePressedTo(600, 6);
  EXPECT_EQ(Verdict::kReveal,
            MoveTo(600, 5, TopEdgeRevealPolicy::kMaxHeadingGap));
}

// A pointer pushed against the top of the screen moves along the window's
// very top edge only, and opens the bar there; along the band below the
// edge it goes nowhere.
TEST_P(TopEdgeRevealPolicyTest, MoveAlongVeryTopEdgeOpens) {
  MoveTo(600, 200);
  EXPECT_EQ(Verdict::kHide, MovePressedTo(600, 0));
  EXPECT_EQ(Verdict::kReveal, MoveTo(620, 0));

  Reset();
  MoveTo(600, 200);
  MovePressedTo(600, 3);
  EXPECT_EQ(Verdict::kHide, MoveTo(620, 3));
}

// Aura sends a move when what is under the pointer changes; one that goes
// nowhere is not a step.
TEST_P(TopEdgeRevealPolicyTest, MoveThatGoesNowhereKeepsLastStep) {
  MoveTo(600, 200);
  MoveTo(600, 100);
  EXPECT_TRUE(policy_->IsHeadingUp(window_));
  MoveTo(600, 100);
  EXPECT_TRUE(policy_->IsHeadingUp(window_));
}

// Nor does such a move open the bar: what moved is what is under the
// pointer. A side panel closed with its close button slides out from under
// the pointer, and the page's column, where the bar opens, comes under it.
TEST_P(TopEdgeRevealPolicyTest, MoveThatGoesNowhereDoesNotOpen) {
  // Up to the side panel's close button, in the band above the side panel.
  ShowSidePanel(1.0);
  MoveTo(1100, 200);
  EXPECT_EQ(Verdict::kHide, MoveTo(1100, 4));
  ASSERT_TRUE(policy_->IsHeadingUp(window_));
  // A click closes the side panel: the pointer is above the page's column.
  ShowSidePanel(0.0);
  EXPECT_EQ(Verdict::kNone, MoveTo(1100, 4));
  EXPECT_FALSE(window_.bar_open);
  // Its next move opens the bar as it would have anyway.
  EXPECT_EQ(Verdict::kReveal, MoveTo(1100, 3));
}

// The bar opened on the way, and the pointer went on to the side panel's
// close button, off the bar's row, and clicked it. The side panel slides out,
// and the bar's row comes under the pointer, the window's close button for a
// second click: the bar closes at once, not by its timer.
TEST_P(TopEdgeRevealPolicyTest, RowThatComesUnderPointerClosesBar) {
  ShowSidePanel(1.0);
  MoveTo(820, 200);
  ASSERT_EQ(Verdict::kReveal, MoveTo(820, 4));
  EXPECT_EQ(Verdict::kHide, MoveTo(1180, 16));
  // Half way out the side panel is still under the pointer.
  ShowSidePanel(0.5);
  EXPECT_EQ(Verdict::kHide, MoveTo(1180, 16));
  ShowSidePanel(0.0);
  EXPECT_EQ(Verdict::kHideNow, MoveTo(1180, 16));
  EXPECT_FALSE(window_.bar_open);
  // Nor does the pointer at rest open it again.
  EXPECT_NE(Verdict::kReveal, MoveTo(1180, 16));
  EXPECT_FALSE(window_.bar_open);
}

// The open bar stays under a pointer that rests on its row, whatever moves
// under the pointer, until a side panel comes under it.
TEST_P(TopEdgeRevealPolicyTest, PointerAtRestOnRowKeepsBar) {
  MoveTo(1000, 200);
  ASSERT_EQ(Verdict::kReveal, MoveTo(1000, 4));
  EXPECT_EQ(Verdict::kReveal, MoveTo(1000, 16));
  EXPECT_EQ(Verdict::kNone, MoveTo(1000, 16));
  EXPECT_TRUE(window_.bar_open);
  // A side panel slides in under it: the bar closes by its timer.
  ShowSidePanel(1.0);
  EXPECT_EQ(Verdict::kHide, MoveTo(1000, 16));
  // The side panel closes before then, and the bar's row is back under the
  // pointer: the bar closes at once.
  ShowSidePanel(0.0);
  EXPECT_EQ(Verdict::kHideNow, MoveTo(1000, 16));
}

// Update(), a look again at the resting pointer after the window or the bar
// moved, counts as a move does: the row it found off the pointer, which then
// comes back under it, closes the bar at once.
TEST_P(TopEdgeRevealPolicyTest, LookAgainCountsForRowThatComesUnderPointer) {
  MoveTo(1000, 200);
  ASSERT_EQ(Verdict::kReveal, MoveTo(1000, 4));
  EXPECT_EQ(Verdict::kReveal, MoveTo(1000, 16));
  ShowSidePanel(1.0);
  EXPECT_EQ(Verdict::kHide, policy_->Update(P(1000, 16), false, window_));
  ShowSidePanel(0.0);
  EXPECT_EQ(Verdict::kHideNow, MoveTo(1000, 16));
}

// A pressed button is a drag that only passes by: no bar for it.
TEST_P(TopEdgeRevealPolicyTest, PressedButtonDoesNotOpen) {
  MoveTo(600, 200);
  EXPECT_EQ(Verdict::kHide, MovePressedTo(600, 100));
  EXPECT_EQ(Verdict::kHide, MovePressedTo(600, 4));
  EXPECT_FALSE(policy_->WantsBar(P(600, 4), /*pressed=*/true, window_));
  EXPECT_TRUE(policy_->WantsBar(P(600, 4), /*pressed=*/false, window_));

  Reset();
  EXPECT_EQ(Verdict::kHide, MoveTo(1180, 3, kStep, /*pressed=*/true));

  Reset();
  MoveTo(1150, 100);
  MoveTo(1150, 60);
  MoveTo(1150, 20);
  EXPECT_FALSE(Leave(kStep, /*pressed=*/true));
  EXPECT_FALSE(window_.bar_open);
}

// But the open bar stays for it while it is on the bar's row.
TEST_P(TopEdgeRevealPolicyTest, PressedButtonKeepsOpenBar) {
  MoveTo(600, 200);
  ASSERT_EQ(Verdict::kReveal, MoveTo(600, 4));
  EXPECT_EQ(Verdict::kReveal, MovePressedTo(700, 20));
  EXPECT_EQ(Verdict::kHide, MovePressedTo(700, 60));
}

// The open bar stays while the pointer is on its row, GetBarHeight() tall, and
// not below: a pointer at rest on the card's rounded top under the row, up to
// 74 DIP from the window's top, kept the bar open until it moved.
TEST_P(TopEdgeRevealPolicyTest, OpenBarStaysOnItsRowOnly) {
  MoveTo(600, 200);
  ASSERT_EQ(Verdict::kReveal, MoveTo(600, 4));
  EXPECT_EQ(Verdict::kReveal, MoveTo(600, kBarHeight - 1));
  EXPECT_EQ(Verdict::kHide, MoveTo(600, kBarHeight));
  EXPECT_EQ(Verdict::kHide, MoveTo(600, 74));
  // At rest there, as the bar or the window moves under it.
  EXPECT_EQ(Verdict::kHide, policy_->Update(P(600, 60), false, window_));
  EXPECT_EQ(Verdict::kHide, policy_->Update(P(600, 74), false, window_));
  // Back on the row before the timer fired, it stays.
  EXPECT_EQ(Verdict::kReveal, MoveTo(600, 20));
  // Once closed, the row is no band.
  CloseBar();
  EXPECT_EQ(Verdict::kHide, MoveTo(600, 21));
}

TEST_P(TopEdgeRevealPolicyTest, OpenBarRowFollowsDensity) {
  window_.bar_height = kSpaciousBarHeight;
  MoveTo(600, 200);
  ASSERT_EQ(Verdict::kReveal, MoveTo(600, 4));
  EXPECT_EQ(Verdict::kReveal, MoveTo(600, kSpaciousBarHeight - 1));
  EXPECT_EQ(Verdict::kHide, MoveTo(600, kSpaciousBarHeight));
}

// The window's border around the browser view, where the window is resized,
// counts as the edge next to it, kBorderReach out.
TEST_P(TopEdgeRevealPolicyTest, BorderCountsAsEdge) {
  MoveTo(600, 200);
  EXPECT_EQ(Verdict::kReveal, MoveTo(600, -TopEdgeRevealPolicy::kBorderReach));

  Reset();
  MoveTo(600, 200);
  EXPECT_EQ(Verdict::kHide,
            MoveTo(600, -TopEdgeRevealPolicy::kBorderReach - 1));
  // So does the side border.
  EXPECT_TRUE(policy_->WantsBar(P(kWindowWidth + 10, 2), false, window_));
}

// Above the docked strip the pointer is on its way to the strip's first row.
TEST_P(TopEdgeRevealPolicyTest, AboveDockedStripDoesNotOpen) {
  MoveTo(100, 200);
  EXPECT_EQ(Verdict::kHide, MoveTo(100, 4));
  EXPECT_EQ(Verdict::kHide, MoveTo(kStripWidth - 1, 3));
  EXPECT_EQ(Verdict::kReveal, MoveTo(kStripWidth, 2));
}

// With the strip floating over the page, the bar takes the whole top edge but
// what is above the strip and kFloatingStripLeeway around it, while closed.
TEST_P(TopEdgeRevealPolicyTest, AboveFloatingStripDoesNotOpen) {
  window_.area = R(0, 0, kWindowWidth, kWindowHeight);
  window_.floating_strip = R(8, 8, 280, kWindowHeight - 16);
  const int strip_end = 8 + 280 + TopEdgeRevealPolicy::kFloatingStripLeeway;
  MoveTo(100, 200);
  EXPECT_EQ(Verdict::kHide, MoveTo(100, 4));
  EXPECT_EQ(Verdict::kHide, MoveTo(0, 3));
  EXPECT_EQ(Verdict::kHide, MoveTo(strip_end - 1, 2));
  EXPECT_EQ(Verdict::kReveal, MoveTo(strip_end, 1));
  // Once the bar is open, the strip hangs under its row.
  EXPECT_EQ(Verdict::kReveal, MoveTo(100, 20));
}

// The bar lies over the page's column alone. Above a side panel on the
// buttons' side the pointer is on its way to the side panel's header, its
// close button in the window's corner: the bar would cover it.
TEST_P(TopEdgeRevealPolicyTest, AboveSidePanelDoesNotOpen) {
  const int side_panel = ShowSidePanel(1.0);
  MoveTo(side_panel + 100, 200);
  EXPECT_EQ(Verdict::kHide, MoveTo(side_panel + 100, 4));
  // Up to its close button, and against the very top edge.
  EXPECT_EQ(Verdict::kHide, MoveTo(kWindowWidth - 20, 2));
  EXPECT_EQ(Verdict::kHide, MoveTo(kWindowWidth - 20, 0));
  EXPECT_EQ(Verdict::kHide, MoveTo(side_panel, 0));
  EXPECT_FALSE(window_.bar_open);
  EXPECT_FALSE(policy_->WantsBar(P(side_panel, 2), false, window_));
  // Nor on the window's border above it.
  EXPECT_FALSE(policy_->WantsBar(P(kWindowWidth + 10, 2), false, window_));
  // Along the top edge onto the page's column, right beside the side panel,
  // where the buttons are now.
  EXPECT_EQ(Verdict::kReveal, MoveTo(side_panel - 1, 0));
  EXPECT_TRUE(window_.bar_open);
}

// The buttons are at the end of the page's column, beside the side panel: a
// pointer that comes into the window over the top edge right above them opens
// the bar, one that comes in above the side panel doesn't.
TEST_P(TopEdgeRevealPolicyTest, ArrivalAboveSidePanelDoesNotOpen) {
  const int side_panel = ShowSidePanel(1.0);
  EXPECT_EQ(Verdict::kHide, MoveTo(side_panel + 10, 3));
  EXPECT_EQ(Verdict::kHide, MoveTo(kWindowWidth - 20, 1));
  EXPECT_FALSE(window_.bar_open);

  Reset();
  EXPECT_EQ(Verdict::kReveal, MoveTo(side_panel - 10, 3));

  // Within kArrivalReach of the buttons that moved with the column's end.
  const int reach_start =
      side_panel - kButtonsWidth - TopEdgeRevealPolicy::kArrivalReach;
  Reset();
  EXPECT_EQ(Verdict::kReveal, MoveTo(reach_start, 2));
  Reset();
  EXPECT_EQ(Verdict::kHide, MoveTo(reach_start - 1, 2));
}

// The edges of the window above and beside a side panel are the side panel's:
// a pointer that leaves over them is on its way out over the side panel, not
// to the buttons. Over the top edge above the page's column it still opens
// the bar.
TEST_P(TopEdgeRevealPolicyTest, LeavingOverSidePanelDoesNotOpen) {
  const int side_panel = ShowSidePanel(1.0);
  // Over the top edge above the side panel, within kCornerReach of the
  // buttons.
  EXPECT_FALSE(FlickOut(
      {{side_panel + 40, 100}, {side_panel + 40, 60}, {side_panel + 40, 20}}));
  // At 45° through the window's corner, over the side panel's side edge.
  Reset();
  EXPECT_FALSE(FlickOut({{1100, 140}, {1140, 100}, {1180, 60}}));
  // Out over the side edge 51 DIP below the corner.
  Reset();
  EXPECT_FALSE(FlickOut({{1120, 130}, {1160, 90}}));
  // Over the top edge right above the buttons.
  Reset();
  EXPECT_TRUE(FlickOut(
      {{side_panel - 60, 100}, {side_panel - 60, 60}, {side_panel - 60, 20}}));
  // At an angle from the page into the top edge above the side panel: its
  // last steps lead there, not to the buttons.
  Reset();
  EXPECT_FALSE(FlickOut(
      {{side_panel - 60, 100}, {side_panel - 20, 60}, {side_panel + 20, 20}}));
}

// The open bar closes for a pointer that goes onto the side panel, as for
// one that goes onto the page: the side panel's header is no part of its
// row.
TEST_P(TopEdgeRevealPolicyTest, OpenBarClosesOverSidePanel) {
  const int side_panel = ShowSidePanel(1.0);
  MoveTo(side_panel - 60, 200);
  ASSERT_EQ(Verdict::kReveal, MoveTo(side_panel - 60, 4));
  EXPECT_EQ(Verdict::kReveal, MoveTo(side_panel - 1, 20));
  EXPECT_EQ(Verdict::kHide, MoveTo(side_panel, 20));
  EXPECT_EQ(Verdict::kHide, MoveTo(kWindowWidth - 20, 20));
  // Back on the row before the timer fired, it stays.
  EXPECT_EQ(Verdict::kReveal, MoveTo(side_panel - 20, 20));
}

// As the side panel slides in or out the page's column follows it, and so
// does where the bar opens: a pointer at rest in the band is above the side
// panel once it came in under it. Closed, the corner is the bar's again.
TEST_P(TopEdgeRevealPolicyTest, SlidingSidePanelMovesColumnEnd) {
  // A quarter of it in sight: 80 DIP.
  ShowSidePanel(0.25);
  MoveTo(1100, 200);
  ASSERT_EQ(Verdict::kReveal, MoveTo(1100, 4));
  // Half of it: 160 DIP, and the pointer is above it.
  ShowSidePanel(0.5);
  EXPECT_EQ(Verdict::kHide, policy_->Update(P(1100, 4), false, window_));
  CloseBar();
  EXPECT_EQ(Verdict::kHide, MoveTo(1100, 3));

  // Gone: the window's corner and its side edge open the bar again.
  ShowSidePanel(0.0);
  Reset();
  EXPECT_EQ(Verdict::kReveal, MoveTo(1180, 3));
  Reset();
  EXPECT_TRUE(FlickOut({{1100, 140}, {1140, 100}, {1180, 60}}));
}

// A side panel on the strip's side, between the strip and the page, leaves
// the buttons in the window's corner: the top edge above it doesn't open the
// bar, and the corner does as before.
TEST_P(TopEdgeRevealPolicyTest, SidePanelBesideStripKeepsCorner) {
  ShowSidePanel(1.0, /*on_buttons_side=*/false);
  MoveTo(kStripWidth + 100, 200);
  EXPECT_EQ(Verdict::kHide, MoveTo(kStripWidth + 100, 4));
  EXPECT_EQ(Verdict::kHide, MoveTo(kStripWidth + kSidePanelWidth - 1, 3));
  EXPECT_EQ(Verdict::kReveal, MoveTo(kStripWidth + kSidePanelWidth, 2));

  Reset();
  EXPECT_EQ(Verdict::kReveal, MoveTo(1180, 3));
  Reset();
  EXPECT_TRUE(FlickOut({{1100, 140}, {1140, 100}, {1180, 60}}));
}

// No bar where the frame draws no title bar, nor with the buttons in the
// strip or on the top bar.
TEST_P(TopEdgeRevealPolicyTest, NothingOpensWhenBarCannotOpen) {
  window_.can_open = false;
  EXPECT_EQ(Verdict::kHide, MoveTo(1180, 3));
  MoveTo(600, 200);
  EXPECT_EQ(Verdict::kHide, MoveTo(600, 4));
  EXPECT_FALSE(FlickOut({{1150, 100}, {1150, 60}, {1150, 20}}));
  // An open bar that can't be any more closes.
  window_.bar_open = true;
  EXPECT_FALSE(policy_->WantsBar(P(600, 4), false, window_));
}

// A pointer that comes back from out of the window has moved nowhere known
// since its last move here, and is heading nowhere known yet.
TEST_P(TopEdgeRevealPolicyTest, ReentryForgetsMovesBeforeLeaving) {
  MoveTo(600, 100);
  MoveTo(600, 50);
  ASSERT_TRUE(policy_->IsHeadingUp(window_));
  EXPECT_FALSE(Leave());
  EXPECT_TRUE(policy_->pointer_left());
  // Out of the window the bar closes by its timer.
  EXPECT_EQ(Verdict::kNone, policy_->Update(P(600, 4), false, window_));
  // Back in the band away from the buttons: arriving, with no step before.
  EXPECT_EQ(Verdict::kHide, MoveTo(600, 4));
  EXPECT_FALSE(policy_->IsHeadingUp(window_));
  EXPECT_FALSE(policy_->pointer_left());
}

// The moves from before the pointer last left say nothing of its way out now.
TEST_P(TopEdgeRevealPolicyTest, LeaveRightAfterComingBackDoesNotOpen) {
  MoveTo(1150, 100);
  MoveTo(1150, 60);
  MoveTo(1150, 20);
  EXPECT_TRUE(Leave());
  CloseBar();
  // Back in below the band, far from the edge, and out again at once.
  EXPECT_EQ(Verdict::kHide, MoveTo(1150, 300));
  EXPECT_FALSE(Leave());
}

}  // namespace
}  // namespace zelium
