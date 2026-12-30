// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/frame/zelium/media_session_policy.h"

#include <optional>
#include <vector>

#include "base/time/time.h"
#include "base/unguessable_token.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace zelium {

namespace {

using Id = MediaSessionPolicy::Id;
using Ids = std::vector<Id>;

constexpr base::TimeDelta kSwitchAway = MediaSessionPolicy::kSwitchAwayDelay;
constexpr base::TimeDelta kShortPing = MediaSessionPolicy::kShortPingDelay;
constexpr base::TimeDelta kHold = MediaSessionPolicy::kFocusLossHold;
constexpr base::TimeDelta kOneMs = base::Milliseconds(1);

// A session as a music site in a tab of its own has it: controllable,
// titled, in a background tab.
MediaSessionFacts Music(bool playing) {
  MediaSessionFacts facts;
  facts.controllable = true;
  facts.has_title = true;
  facts.playing = playing;
  return facts;
}

MediaSessionFacts Playing() {
  return Music(/*playing=*/true);
}

MediaSessionFacts Paused() {
  return Music(/*playing=*/false);
}

MediaSessionFacts InActiveTab(MediaSessionFacts facts) {
  facts.tab_in_sight = true;
  return facts;
}

// The tab is muted, and its media plays on without sound: the speaker icon
// of its tab shows it.
MediaSessionFacts Muted(MediaSessionFacts facts, bool audible = true) {
  facts.tab_muted = true;
  facts.tab_audible = audible;
  return facts;
}

class MediaSessionPolicyTest : public testing::Test {
 protected:
  // Some time in, so that no time is the null one.
  base::TimeTicks Start() const {
    return base::TimeTicks() + base::Seconds(100);
  }

  // A session that played in the background long enough to show, at
  // `start`, and is shown at `start + kShortPing`.
  Id AddShown(base::TimeTicks start) {
    const Id id = base::UnguessableToken::Create();
    policy_.Update(id, Playing(), start);
    policy_.Update(id, Playing(), start + kShortPing);
    return id;
  }

  MediaSessionPolicy policy_;
};

TEST_F(MediaSessionPolicyTest, EligibleNeedsControlAndTitle) {
  EXPECT_TRUE(MediaSessionPolicy::IsEligible(Playing()));
  EXPECT_TRUE(MediaSessionPolicy::IsEligible(Paused()));

  MediaSessionFacts facts = Playing();
  facts.controllable = false;
  EXPECT_FALSE(MediaSessionPolicy::IsEligible(facts));

  facts = Playing();
  facts.has_title = false;
  EXPECT_FALSE(MediaSessionPolicy::IsEligible(facts));
}

TEST_F(MediaSessionPolicyTest, PresentationsAndCallsAreNotEligible) {
  MediaSessionFacts facts = Playing();
  facts.has_presentation = true;
  EXPECT_FALSE(MediaSessionPolicy::IsEligible(facts));

  facts = Playing();
  facts.is_call = true;
  EXPECT_FALSE(MediaSessionPolicy::IsEligible(facts));
}

TEST_F(MediaSessionPolicyTest, BackgroundSessionShowsAfterShortPingDelay) {
  const base::TimeTicks t0 = Start();
  const Id id = base::UnguessableToken::Create();
  policy_.Update(id, Playing(), t0);

  EXPECT_TRUE(policy_.GetVisible(t0).empty());
  EXPECT_TRUE(policy_.GetVisible(t0 + kShortPing - kOneMs).empty());
  EXPECT_EQ(policy_.GetNextDeadline(t0), t0 + kShortPing);
  EXPECT_EQ(policy_.GetVisible(t0 + kShortPing), Ids{id});
}

TEST_F(MediaSessionPolicyTest, ShortPingThatStopsNeverShows) {
  const base::TimeTicks t0 = Start();
  const Id id = base::UnguessableToken::Create();
  policy_.Update(id, Playing(), t0);
  policy_.Update(id, Paused(), t0 + base::Milliseconds(400));

  EXPECT_TRUE(policy_.GetVisible(t0 + base::Seconds(10)).empty());
  EXPECT_FALSE(
      policy_.GetNextDeadline(t0 + base::Milliseconds(400)).has_value());
}

TEST_F(MediaSessionPolicyTest, ShortPingDelayRestartsWithEachPlay) {
  const base::TimeTicks t0 = Start();
  const Id id = base::UnguessableToken::Create();
  policy_.Update(id, Playing(), t0);
  policy_.Update(id, Paused(), t0 + base::Milliseconds(600));
  const base::TimeTicks t1 = t0 + base::Milliseconds(800);
  policy_.Update(id, Playing(), t1);

  // 600 ms before and 999 after are not one second without a stop.
  EXPECT_TRUE(policy_.GetVisible(t1 + kShortPing - kOneMs).empty());
  EXPECT_EQ(policy_.GetVisible(t1 + kShortPing), Ids{id});
}

TEST_F(MediaSessionPolicyTest, PausedSessionStays) {
  const base::TimeTicks t0 = Start();
  const Id id = AddShown(t0);
  const base::TimeTicks paused = t0 + base::Seconds(30);
  policy_.Update(id, Paused(), paused);

  EXPECT_EQ(policy_.GetVisible(paused), Ids{id});
  EXPECT_EQ(policy_.GetVisible(paused + base::Hours(2)), Ids{id});
}

TEST_F(MediaSessionPolicyTest, SessionPausedAfterQualifyingStays) {
  // Paused right after the delay, before anything asked for the list.
  const base::TimeTicks t0 = Start();
  const Id id = base::UnguessableToken::Create();
  policy_.Update(id, Playing(), t0);
  policy_.Update(id, Paused(), t0 + kShortPing + kOneMs);

  EXPECT_EQ(policy_.GetVisible(t0 + base::Seconds(5)), Ids{id});
}

TEST_F(MediaSessionPolicyTest, ActiveTabHidesAtOnce) {
  const base::TimeTicks t0 = Start();
  const Id id = AddShown(t0);
  const base::TimeTicks switched = t0 + base::Seconds(5);
  policy_.Update(id, InActiveTab(Playing()), switched);

  EXPECT_TRUE(policy_.GetVisible(switched).empty());
}

TEST_F(MediaSessionPolicyTest, SwitchingAwayWaitsBeforeShowing) {
  const base::TimeTicks t0 = Start();
  const Id id = base::UnguessableToken::Create();
  policy_.Update(id, InActiveTab(Playing()), t0);
  EXPECT_TRUE(policy_.GetVisible(t0 + base::Seconds(3)).empty());

  const base::TimeTicks left = t0 + base::Seconds(3);
  policy_.Update(id, Playing(), left);
  EXPECT_TRUE(policy_.GetVisible(left).empty());
  EXPECT_TRUE(policy_.GetVisible(left + kSwitchAway - kOneMs).empty());
  EXPECT_EQ(policy_.GetNextDeadline(left), left + kSwitchAway);
  EXPECT_EQ(policy_.GetVisible(left + kSwitchAway), Ids{id});
}

TEST_F(MediaSessionPolicyTest, QuickLookAtAnotherTabShowsNothing) {
  const base::TimeTicks t0 = Start();
  const Id id = base::UnguessableToken::Create();
  policy_.Update(id, InActiveTab(Playing()), t0);
  const base::TimeTicks left = t0 + base::Seconds(10);
  policy_.Update(id, Playing(), left);
  const base::TimeTicks back = left + base::Milliseconds(300);
  policy_.Update(id, InActiveTab(Playing()), back);

  EXPECT_TRUE(policy_.GetVisible(back).empty());
  EXPECT_TRUE(policy_.GetVisible(left + kSwitchAway).empty());
  EXPECT_FALSE(policy_.GetNextDeadline(back).has_value());
}

TEST_F(MediaSessionPolicyTest, SwitchingAwaySoonAfterPlayWaitsForBoth) {
  const base::TimeTicks t0 = Start();
  const Id id = base::UnguessableToken::Create();
  policy_.Update(id, InActiveTab(Playing()), t0);
  const base::TimeTicks left = t0 + base::Milliseconds(100);
  policy_.Update(id, Playing(), left);

  // The switch's delay ends at 600 ms, the short ping's at 1000.
  EXPECT_EQ(policy_.GetNextDeadline(left), left + kSwitchAway);
  EXPECT_TRUE(policy_.GetVisible(left + kSwitchAway).empty());
  EXPECT_EQ(policy_.GetNextDeadline(left + kSwitchAway), t0 + kShortPing);
  EXPECT_EQ(policy_.GetVisible(t0 + kShortPing), Ids{id});
}

TEST_F(MediaSessionPolicyTest, PictureInPictureHides) {
  const base::TimeTicks t0 = Start();
  const Id id = AddShown(t0);
  MediaSessionFacts facts = Playing();
  facts.picture_in_picture = true;
  const base::TimeTicks t1 = t0 + base::Seconds(5);
  policy_.Update(id, facts, t1);
  EXPECT_TRUE(policy_.GetVisible(t1).empty());

  policy_.Update(id, Playing(), t1 + base::Seconds(1));
  EXPECT_EQ(policy_.GetVisible(t1 + base::Seconds(1)), Ids{id});
}

TEST_F(MediaSessionPolicyTest, FullscreenTabHides) {
  const base::TimeTicks t0 = Start();
  const Id id = AddShown(t0);
  MediaSessionFacts facts = Playing();
  facts.tab_fullscreen = true;
  const base::TimeTicks t1 = t0 + base::Seconds(5);
  policy_.Update(id, facts, t1);
  EXPECT_TRUE(policy_.GetVisible(t1).empty());
}

TEST_F(MediaSessionPolicyTest, CallNeverShows) {
  const base::TimeTicks t0 = Start();
  const Id id = base::UnguessableToken::Create();
  MediaSessionFacts facts = Playing();
  facts.is_call = true;
  policy_.Update(id, facts, t0);
  policy_.Update(id, facts, t0 + base::Seconds(30));
  EXPECT_TRUE(policy_.GetVisible(t0 + base::Seconds(30)).empty());
}

TEST_F(MediaSessionPolicyTest, UntitledSessionNeverShows) {
  const base::TimeTicks t0 = Start();
  const Id id = base::UnguessableToken::Create();
  MediaSessionFacts facts = Playing();
  facts.has_title = false;
  policy_.Update(id, facts, t0);
  EXPECT_TRUE(policy_.GetVisible(t0 + base::Seconds(30)).empty());
}

TEST_F(MediaSessionPolicyTest, FocusLossHoldsTheCard) {
  const base::TimeTicks t0 = Start();
  const Id id = AddShown(t0);
  const base::TimeTicks lost = t0 + base::Seconds(60);
  policy_.LoseFocus(id, lost);
  // What the session says while it has no focus doesn't change its card.
  MediaSessionFacts gone = Paused();
  gone.controllable = false;
  policy_.Update(id, gone, lost + base::Milliseconds(10));

  EXPECT_TRUE(policy_.IsHeld(id));
  EXPECT_EQ(policy_.GetVisible(lost + kHold - kOneMs), Ids{id});
  EXPECT_EQ(policy_.GetNextDeadline(lost), lost + kHold);
  EXPECT_TRUE(policy_.TakeExpired(lost + kHold - kOneMs).empty());

  EXPECT_EQ(policy_.TakeExpired(lost + kHold), Ids{id});
  EXPECT_FALSE(policy_.Contains(id));
  EXPECT_TRUE(policy_.GetVisible(lost + kHold).empty());
}

TEST_F(MediaSessionPolicyTest, FocusRegainedInTimeGoesOn) {
  const base::TimeTicks t0 = Start();
  const Id id = AddShown(t0);
  const base::TimeTicks lost = t0 + base::Seconds(60);
  policy_.LoseFocus(id, lost);
  policy_.Update(id, Paused(), lost);
  const base::TimeTicks gained = lost + base::Milliseconds(1200);
  policy_.GainFocus(id, gained);
  policy_.Update(id, Playing(), gained);

  EXPECT_FALSE(policy_.IsHeld(id));
  EXPECT_TRUE(policy_.TakeExpired(lost + kHold * 2).empty());
  // Qualified before, it needs no second delay.
  EXPECT_EQ(policy_.GetVisible(gained), Ids{id});
}

TEST_F(MediaSessionPolicyTest, HeldCardFollowsItsTab) {
  const base::TimeTicks t0 = Start();
  const Id id = AddShown(t0);
  const base::TimeTicks lost = t0 + base::Seconds(60);
  policy_.LoseFocus(id, lost);
  policy_.Update(id, InActiveTab(Paused()), lost + base::Milliseconds(100));

  EXPECT_TRUE(policy_.GetVisible(lost + base::Milliseconds(100)).empty());
}

TEST_F(MediaSessionPolicyTest, DismissedWhilePlayingUntilItPlaysAgain) {
  const base::TimeTicks t0 = Start();
  const Id id = AddShown(t0);
  const base::TimeTicks dismissed = t0 + base::Seconds(5);
  policy_.Dismiss(id, dismissed);
  EXPECT_TRUE(policy_.IsDismissed(id));
  EXPECT_TRUE(policy_.GetVisible(dismissed).empty());

  // Still playing until the pause arrives.
  policy_.Update(id, Playing(), dismissed + base::Milliseconds(5));
  EXPECT_TRUE(policy_.GetVisible(dismissed + base::Milliseconds(5)).empty());
  policy_.Update(id, Paused(), dismissed + base::Milliseconds(20));
  EXPECT_TRUE(policy_.GetVisible(dismissed + base::Seconds(10)).empty());

  const base::TimeTicks resumed = dismissed + base::Seconds(10);
  policy_.Update(id, Playing(), resumed);
  EXPECT_FALSE(policy_.IsDismissed(id));
  EXPECT_EQ(policy_.GetVisible(resumed), Ids{id});
}

TEST_F(MediaSessionPolicyTest, DismissedWhilePausedUntilItPlays) {
  const base::TimeTicks t0 = Start();
  const Id id = AddShown(t0);
  policy_.Update(id, Paused(), t0 + base::Seconds(3));
  policy_.Dismiss(id, t0 + base::Seconds(4));
  EXPECT_TRUE(policy_.GetVisible(t0 + base::Seconds(4)).empty());

  policy_.Update(id, Playing(), t0 + base::Seconds(8));
  EXPECT_EQ(policy_.GetVisible(t0 + base::Seconds(8)), Ids{id});
}

TEST_F(MediaSessionPolicyTest, DismissedSessionThatKeepsPlayingStaysHidden) {
  const base::TimeTicks t0 = Start();
  const Id id = AddShown(t0);
  policy_.Dismiss(id, t0 + base::Seconds(2));
  for (int i = 3; i < 20; ++i) {
    policy_.Update(id, Playing(), t0 + base::Seconds(i));
  }
  EXPECT_TRUE(policy_.GetVisible(t0 + base::Seconds(20)).empty());
}

TEST_F(MediaSessionPolicyTest, PlayingComesBeforePaused) {
  const base::TimeTicks t0 = Start();
  const Id older_playing = AddShown(t0);
  const Id paused = AddShown(t0 + base::Seconds(5));
  // Paused last: the most recent activity, yet after the one that plays.
  policy_.Update(paused, Paused(), t0 + base::Seconds(20));

  EXPECT_EQ(policy_.GetVisible(t0 + base::Seconds(20)),
            (Ids{older_playing, paused}));
}

TEST_F(MediaSessionPolicyTest, MostRecentlyStartedComesFirst) {
  const base::TimeTicks t0 = Start();
  const Id first = AddShown(t0);
  const Id second = AddShown(t0 + base::Seconds(5));
  EXPECT_EQ(policy_.GetVisible(t0 + base::Seconds(10)), (Ids{second, first}));

  // The first pauses and plays again: it started last now.
  policy_.Update(first, Paused(), t0 + base::Seconds(11));
  policy_.Update(first, Playing(), t0 + base::Seconds(12));
  EXPECT_EQ(policy_.GetVisible(t0 + base::Seconds(12)), (Ids{first, second}));
}

TEST_F(MediaSessionPolicyTest, PausedOnesInOrderOfTheirPause) {
  const base::TimeTicks t0 = Start();
  const Id a = AddShown(t0);
  const Id b = AddShown(t0 + base::Seconds(1));
  policy_.Update(b, Paused(), t0 + base::Seconds(5));
  policy_.Update(a, Paused(), t0 + base::Seconds(6));

  EXPECT_EQ(policy_.GetVisible(t0 + base::Seconds(6)), (Ids{a, b}));
}

TEST_F(MediaSessionPolicyTest, AtMostThreeShow) {
  const base::TimeTicks t0 = Start();
  Ids ids;
  for (int i = 0; i < 5; ++i) {
    ids.push_back(AddShown(t0 + base::Seconds(i)));
  }
  EXPECT_EQ(policy_.GetVisible(t0 + base::Seconds(10)),
            (Ids{ids[4], ids[3], ids[2]}));

  policy_.Remove(ids[4]);
  EXPECT_EQ(policy_.GetVisible(t0 + base::Seconds(10)),
            (Ids{ids[3], ids[2], ids[1]}));
}

TEST_F(MediaSessionPolicyTest, RemovedSessionIsForgotten) {
  const base::TimeTicks t0 = Start();
  const Id id = AddShown(t0);
  policy_.Remove(id);
  EXPECT_FALSE(policy_.Contains(id));
  EXPECT_TRUE(policy_.GetVisible(t0 + base::Seconds(5)).empty());

  // Back, as a tab moved into the window: a new session to the policy.
  policy_.Update(id, Playing(), t0 + base::Seconds(6));
  EXPECT_TRUE(policy_.GetVisible(t0 + base::Seconds(6)).empty());
  EXPECT_EQ(policy_.GetVisible(t0 + base::Seconds(6) + kShortPing), Ids{id});
}

TEST_F(MediaSessionPolicyTest, TabInSightIsActiveOrInTheActiveSplit) {
  using Split = std::optional<int>;
  EXPECT_TRUE(IsTabInSight(/*active=*/true, Split(), Split()));
  EXPECT_TRUE(IsTabInSight(/*active=*/true, Split(1), Split(1)));
  // The other side of the active tab's split view.
  EXPECT_TRUE(IsTabInSight(/*active=*/false, Split(1), Split(1)));
  // Another split view, or none.
  EXPECT_FALSE(IsTabInSight(/*active=*/false, Split(2), Split(1)));
  EXPECT_FALSE(IsTabInSight(/*active=*/false, Split(), Split(1)));
  EXPECT_FALSE(IsTabInSight(/*active=*/false, Split(1), Split()));
  EXPECT_FALSE(IsTabInSight(/*active=*/false, Split(), Split()));
}

TEST_F(MediaSessionPolicyTest, SplitIntoSightHidesAndOutOfSightWaits) {
  // A split view with the active tab puts the session's tab in sight
  // (IsTabInSight()) without making it the active one.
  const base::TimeTicks t0 = Start();
  const Id id = AddShown(t0);
  const base::TimeTicks split = t0 + base::Seconds(5);
  policy_.Update(id, InActiveTab(Playing()), split);
  EXPECT_TRUE(policy_.GetVisible(split).empty());

  const base::TimeTicks unsplit = split + base::Seconds(5);
  policy_.Update(id, Playing(), unsplit);
  EXPECT_TRUE(policy_.GetVisible(unsplit + kSwitchAway - kOneMs).empty());
  EXPECT_EQ(policy_.GetVisible(unsplit + kSwitchAway), Ids{id});
}

TEST_F(MediaSessionPolicyTest, MutedPlayingSessionIsKept) {
  const base::TimeTicks t0 = Start();
  const Id id = AddShown(t0);
  // Muted: Chromium takes the session's focus; its media plays on.
  const base::TimeTicks muted = t0 + base::Seconds(30);
  policy_.Update(id, Muted(Playing()), muted);
  policy_.LoseFocus(id, muted + base::Milliseconds(5));

  EXPECT_TRUE(policy_.IsHeld(id));
  EXPECT_TRUE(policy_.IsKeptWhileMuted(id));
  EXPECT_FALSE(policy_.GetNextDeadline(muted).has_value());
  const base::TimeTicks later = muted + base::Minutes(10);
  policy_.Update(id, Muted(Playing()), later);
  EXPECT_TRUE(policy_.TakeExpired(later).empty());
  EXPECT_EQ(policy_.GetVisible(later), Ids{id});
}

TEST_F(MediaSessionPolicyTest, MutedSessionKeptWhicheverComesFirst) {
  // The focus may be lost before the tab is known to be muted.
  const base::TimeTicks t0 = Start();
  const Id id = AddShown(t0);
  const base::TimeTicks lost = t0 + base::Seconds(30);
  policy_.LoseFocus(id, lost);
  EXPECT_FALSE(policy_.IsKeptWhileMuted(id));
  policy_.Update(id, Muted(Playing()), lost + base::Milliseconds(5));

  EXPECT_TRUE(policy_.IsKeptWhileMuted(id));
  EXPECT_TRUE(policy_.TakeExpired(lost + kHold * 10).empty());
  EXPECT_EQ(policy_.GetVisible(lost + kHold * 10), Ids{id});
}

TEST_F(MediaSessionPolicyTest, MutedCardKeepsItsFactsWhenControlIsTaken) {
  // Chromium also tells the session it is no longer controllable; the card
  // is held as it was.
  const base::TimeTicks t0 = Start();
  const Id id = AddShown(t0);
  const base::TimeTicks muted = t0 + base::Seconds(30);
  policy_.Update(id, Muted(Playing()), muted);
  policy_.LoseFocus(id, muted);
  MediaSessionFacts taken = Muted(Paused());
  taken.controllable = false;
  policy_.Update(id, taken, muted + base::Milliseconds(10));

  EXPECT_TRUE(policy_.IsKeptWhileMuted(id));
  EXPECT_EQ(policy_.GetVisible(muted + base::Minutes(1)), Ids{id});
}

TEST_F(MediaSessionPolicyTest, MutedSessionReturnsWhenPictureInPictureCloses) {
  const base::TimeTicks start = Start();
  const Id id = AddShown(start);
  const base::TimeTicks muted = start + base::Seconds(10);
  MediaSessionFacts video = Muted(Playing());
  video.picture_in_picture = true;
  policy_.Update(id, video, muted);
  EXPECT_TRUE(policy_.GetVisible(muted).empty());

  // Focus can be lost before the tab reports that its video window closed.
  policy_.LoseFocus(id, muted);
  video.picture_in_picture = false;
  video.controllable = false;
  policy_.Update(id, video, muted + kOneMs);
  EXPECT_TRUE(policy_.IsKeptWhileMuted(id));
  EXPECT_EQ(policy_.GetVisible(muted + kHold), Ids{id});
}

TEST_F(MediaSessionPolicyTest, MutedSessionThatFallsSilentGoes) {
  const base::TimeTicks t0 = Start();
  const Id id = AddShown(t0);
  const base::TimeTicks muted = t0 + base::Seconds(30);
  policy_.Update(id, Muted(Playing()), muted);
  policy_.LoseFocus(id, muted);

  // Its media stopped: the tab's muted speaker went.
  const base::TimeTicks silent = muted + base::Minutes(3);
  policy_.Update(id, Muted(Playing(), /*audible=*/false), silent);
  EXPECT_FALSE(policy_.IsKeptWhileMuted(id));
  EXPECT_EQ(policy_.GetNextDeadline(silent), silent + kHold);
  EXPECT_EQ(policy_.GetVisible(silent + kHold - kOneMs), Ids{id});
  EXPECT_TRUE(policy_.TakeExpired(silent + kHold - kOneMs).empty());
  EXPECT_EQ(policy_.TakeExpired(silent + kHold), Ids{id});
  EXPECT_FALSE(policy_.Contains(id));
}

TEST_F(MediaSessionPolicyTest, ShortSilenceOfMutedSessionKeepsIt) {
  const base::TimeTicks t0 = Start();
  const Id id = AddShown(t0);
  const base::TimeTicks muted = t0 + base::Seconds(30);
  policy_.Update(id, Muted(Playing()), muted);
  policy_.LoseFocus(id, muted);
  const base::TimeTicks silent = muted + base::Seconds(40);
  policy_.Update(id, Muted(Playing(), /*audible=*/false), silent);
  policy_.Update(id, Muted(Playing()), silent + kHold - kOneMs);

  EXPECT_TRUE(policy_.IsKeptWhileMuted(id));
  EXPECT_TRUE(policy_.TakeExpired(silent + kHold * 10).empty());
  EXPECT_EQ(policy_.GetVisible(silent + kHold * 10), Ids{id});
}

TEST_F(MediaSessionPolicyTest, UnmutedSessionGoesOnWithFocus) {
  const base::TimeTicks t0 = Start();
  const Id id = AddShown(t0);
  const base::TimeTicks muted = t0 + base::Seconds(30);
  policy_.Update(id, Muted(Playing()), muted);
  policy_.LoseFocus(id, muted);

  // Unmuted, Chromium gives the session its focus again soon after.
  const base::TimeTicks unmuted = muted + base::Minutes(2);
  policy_.Update(id, Playing(), unmuted);
  EXPECT_FALSE(policy_.IsKeptWhileMuted(id));
  EXPECT_EQ(policy_.GetNextDeadline(unmuted), unmuted + kHold);
  const base::TimeTicks gained = unmuted + base::Milliseconds(50);
  policy_.GainFocus(id, gained);
  policy_.Update(id, Playing(), gained);

  EXPECT_FALSE(policy_.IsHeld(id));
  EXPECT_TRUE(policy_.TakeExpired(unmuted + kHold * 2).empty());
  EXPECT_EQ(policy_.GetVisible(unmuted + kHold * 2), Ids{id});
}

TEST_F(MediaSessionPolicyTest, UnmutedSessionWithoutFocusGoes) {
  // Unmuted after its media was stopped some other way: no focus comes back.
  const base::TimeTicks t0 = Start();
  const Id id = AddShown(t0);
  const base::TimeTicks muted = t0 + base::Seconds(30);
  policy_.Update(id, Muted(Playing()), muted);
  policy_.LoseFocus(id, muted);
  const base::TimeTicks unmuted = muted + base::Minutes(2);
  policy_.Update(id, Playing(), unmuted);

  EXPECT_EQ(policy_.TakeExpired(unmuted + kHold), Ids{id});
}

TEST_F(MediaSessionPolicyTest, MutedPausedSessionIsKept) {
  // A paused track makes no sound to keep the muted speaker: it stays as
  // long as its tab is muted.
  const base::TimeTicks t0 = Start();
  const Id id = AddShown(t0);
  const base::TimeTicks paused = t0 + base::Seconds(20);
  policy_.Update(id, Paused(), paused);
  const base::TimeTicks muted = paused + base::Seconds(10);
  policy_.Update(id, Muted(Paused(), /*audible=*/false), muted);
  policy_.LoseFocus(id, muted);

  EXPECT_TRUE(policy_.IsKeptWhileMuted(id));
  EXPECT_FALSE(policy_.GetNextDeadline(muted).has_value());
  EXPECT_EQ(policy_.GetVisible(muted + base::Hours(1)), Ids{id});

  const base::TimeTicks unmuted = muted + base::Hours(1);
  policy_.Update(id, Paused(), unmuted);
  policy_.GainFocus(id, unmuted + base::Milliseconds(20));
  EXPECT_TRUE(policy_.TakeExpired(unmuted + kHold * 2).empty());
  EXPECT_EQ(policy_.GetVisible(unmuted + kHold * 2), Ids{id});
}

TEST_F(MediaSessionPolicyTest, SessionMutedBeforeItQualifiedNeverShows) {
  // Muted 300 ms in: it never played with sound for kShortPingDelay, so
  // its media playing on without sound does not show it.
  const base::TimeTicks t0 = Start();
  const Id id = base::UnguessableToken::Create();
  policy_.Update(id, Playing(), t0);
  const base::TimeTicks muted = t0 + base::Milliseconds(300);
  policy_.Update(id, Muted(Playing()), muted);
  policy_.LoseFocus(id, muted);
  policy_.Update(id, Muted(Playing()), muted + base::Seconds(5));

  EXPECT_FALSE(policy_.IsKeptWhileMuted(id));
  EXPECT_TRUE(policy_.GetVisible(muted + base::Seconds(2)).empty());
  EXPECT_EQ(policy_.TakeExpired(muted + kHold), Ids{id});
}

TEST_F(MediaSessionPolicyTest, PlayingWithoutFocusDoesNotQualify) {
  const base::TimeTicks t0 = Start();
  const Id id = base::UnguessableToken::Create();
  policy_.Update(id, Playing(), t0);
  const base::TimeTicks lost = t0 + base::Milliseconds(400);
  policy_.LoseFocus(id, lost);
  policy_.Update(id, Playing(), lost + base::Seconds(2));
  EXPECT_TRUE(policy_.GetVisible(lost + base::Seconds(2)).empty());

  // With focus again, the delay counts from then.
  const base::TimeTicks gained = lost + base::Seconds(2);
  policy_.GainFocus(id, gained);
  policy_.Update(id, Playing(), gained);
  EXPECT_TRUE(policy_.GetVisible(gained + kShortPing - kOneMs).empty());
  EXPECT_EQ(policy_.GetNextDeadline(gained), gained + kShortPing);
  EXPECT_EQ(policy_.GetVisible(gained + kShortPing), Ids{id});
}

TEST_F(MediaSessionPolicyTest, DismissedMutedSessionStaysHidden) {
  const base::TimeTicks t0 = Start();
  const Id id = AddShown(t0);
  const base::TimeTicks muted = t0 + base::Seconds(30);
  policy_.Update(id, Muted(Playing()), muted);
  policy_.LoseFocus(id, muted);
  policy_.Dismiss(id, muted + base::Seconds(1));

  EXPECT_TRUE(policy_.GetVisible(muted + base::Seconds(1)).empty());
  policy_.Update(id, Muted(Playing()), muted + base::Minutes(1));
  EXPECT_TRUE(policy_.GetVisible(muted + base::Minutes(1)).empty());
}

TEST_F(MediaSessionPolicyTest, MutedSessionInSightHides) {
  const base::TimeTicks t0 = Start();
  const Id id = AddShown(t0);
  const base::TimeTicks muted = t0 + base::Seconds(30);
  policy_.Update(id, Muted(Playing()), muted);
  policy_.LoseFocus(id, muted);
  const base::TimeTicks switched = muted + base::Seconds(10);
  policy_.Update(id, InActiveTab(Muted(Playing())), switched);
  EXPECT_TRUE(policy_.GetVisible(switched).empty());

  // Out of sight again, still muted and playing: it comes back.
  const base::TimeTicks left = switched + base::Seconds(10);
  policy_.Update(id, Muted(Playing()), left);
  EXPECT_EQ(policy_.GetVisible(left + kSwitchAway), Ids{id});
}

TEST_F(MediaSessionPolicyTest, NothingWaitsWithoutTimers) {
  const base::TimeTicks t0 = Start();
  EXPECT_FALSE(policy_.GetNextDeadline(t0).has_value());
  AddShown(t0);
  EXPECT_FALSE(policy_.GetNextDeadline(t0 + kShortPing).has_value());
}

// MediaPositionKeeper. A MediaPosition counts from the real time it was
// made, so these ask where it is at times after that.

using media_session::MediaPosition;

constexpr base::TimeDelta kDuration = base::Seconds(185);

TEST(MediaPositionKeeperTest, PlayingPositionRunsOn) {
  MediaPositionKeeper keeper;
  const base::TimeTicks t0 = base::TimeTicks::Now();
  keeper.SetPlaying(true, t0);
  keeper.OnReported(MediaPosition(1.0, kDuration, base::Seconds(100),
                                  /*end_of_media=*/false));
  ASSERT_TRUE(keeper.position());
  const base::TimeTicks reported = keeper.position()->last_updated_time();
  EXPECT_EQ(keeper.position()->GetPositionAtTime(reported + base::Seconds(12)),
            base::Seconds(112));
}

TEST(MediaPositionKeeperTest, PausedPositionStandsStill) {
  // Paused at 1:52 with the page's last report still at rate 1: the time
  // stays 1:52 and does not run on to 3:05.
  MediaPositionKeeper keeper;
  keeper.SetPlaying(true, base::TimeTicks::Now());
  keeper.OnReported(MediaPosition(1.0, kDuration, base::Seconds(100),
                                  /*end_of_media=*/false));
  const base::TimeTicks paused =
      keeper.position()->last_updated_time() + base::Seconds(12);
  keeper.SetPlaying(false, paused);

  ASSERT_TRUE(keeper.position());
  EXPECT_EQ(keeper.position()->playback_rate(), 0.0);
  EXPECT_EQ(keeper.position()->duration(), kDuration);
  EXPECT_EQ(keeper.position()->GetPositionAtTime(paused + base::Minutes(2)),
            base::Seconds(112));
}

TEST(MediaPositionKeeperTest, ReportWhilePausedHasNoRate) {
  MediaPositionKeeper keeper;
  keeper.OnReported(MediaPosition(1.0, kDuration, base::Seconds(112),
                                  /*end_of_media=*/false));
  ASSERT_TRUE(keeper.position());
  EXPECT_EQ(keeper.position()->playback_rate(), 0.0);
  EXPECT_EQ(keeper.position()->duration(), kDuration);
  EXPECT_EQ(keeper.position()->GetPositionAtTime(
                keeper.position()->last_updated_time() + base::Minutes(2)),
            base::Seconds(112));
}

TEST(MediaPositionKeeperTest, SeekWhilePausedStaysThere) {
  MediaPositionKeeper keeper;
  keeper.OnReported(MediaPosition(1.0, kDuration, base::Seconds(112),
                                  /*end_of_media=*/false));
  keeper.OnSeek(base::Seconds(30));
  ASSERT_TRUE(keeper.position());
  EXPECT_EQ(keeper.position()->playback_rate(), 0.0);
  EXPECT_EQ(keeper.position()->GetPositionAtTime(
                keeper.position()->last_updated_time() + base::Minutes(1)),
            base::Seconds(30));
}

TEST(MediaPositionKeeperTest, SeekWhilePlayingRunsOnFromThere) {
  // A page that reports no position after a seek: the time runs on from
  // where the seek went at the page's rate, and never goes back to its last
  // report.
  MediaPositionKeeper keeper;
  keeper.SetPlaying(true, base::TimeTicks::Now());
  keeper.OnReported(MediaPosition(2.0, kDuration, base::Seconds(100),
                                  /*end_of_media=*/false));
  keeper.OnSeek(base::Seconds(30));

  ASSERT_TRUE(keeper.position());
  EXPECT_EQ(keeper.position()->playback_rate(), 2.0);
  EXPECT_EQ(keeper.position()->duration(), kDuration);
  EXPECT_FALSE(keeper.position()->end_of_media());
  const base::TimeTicks seeked = keeper.position()->last_updated_time();
  EXPECT_EQ(keeper.position()->GetPositionAtTime(seeked), base::Seconds(30));
  EXPECT_EQ(keeper.position()->GetPositionAtTime(seeked + base::Seconds(5)),
            base::Seconds(40));
}

TEST(MediaPositionKeeperTest, ReportAfterSeekWhilePlayingWins) {
  MediaPositionKeeper keeper;
  keeper.SetPlaying(true, base::TimeTicks::Now());
  keeper.OnReported(MediaPosition(1.0, kDuration, base::Seconds(100),
                                  /*end_of_media=*/false));
  keeper.OnSeek(base::Seconds(30));
  keeper.OnReported(MediaPosition(1.0, kDuration, base::Seconds(31),
                                  /*end_of_media=*/false));

  ASSERT_TRUE(keeper.position());
  EXPECT_EQ(keeper.position()->GetPositionAtTime(
                keeper.position()->last_updated_time()),
            base::Seconds(31));
}

TEST(MediaPositionKeeperTest, SeekPastTheEndStopsAtTheEnd) {
  // A seek made on the bar of a longer track as a shorter one came in.
  MediaPositionKeeper keeper;
  keeper.OnReported(MediaPosition(1.0, kDuration, base::Seconds(10),
                                  /*end_of_media=*/false));
  keeper.OnSeek(base::Minutes(5));

  ASSERT_TRUE(keeper.position());
  EXPECT_EQ(keeper.position()->duration(), kDuration);
  EXPECT_EQ(keeper.position()->GetPositionAtTime(
                keeper.position()->last_updated_time()),
            kDuration);

  keeper.SetPlaying(true, base::TimeTicks::Now());
  keeper.OnSeek(base::Hours(1));
  ASSERT_TRUE(keeper.position());
  EXPECT_EQ(keeper.position()->GetPositionAtTime(
                keeper.position()->last_updated_time()),
            kDuration);
}

TEST(MediaPositionKeeperTest, SeekBeforeTheStartStartsAtTheStart) {
  MediaPositionKeeper keeper;
  keeper.SetPlaying(true, base::TimeTicks::Now());
  keeper.OnReported(MediaPosition(1.0, kDuration, base::Seconds(10),
                                  /*end_of_media=*/false));
  keeper.OnSeek(base::Seconds(-3));

  ASSERT_TRUE(keeper.position());
  const base::TimeTicks seeked = keeper.position()->last_updated_time();
  EXPECT_EQ(keeper.position()->GetPositionAtTime(seeked), base::TimeDelta());
  // Running on from the start, not from 3 s before it.
  EXPECT_EQ(keeper.position()->GetPositionAtTime(seeked + base::Seconds(5)),
            base::Seconds(5));
}

TEST(MediaPositionKeeperTest, PlayingAgainRunsOnAtTheReportedRate) {
  MediaPositionKeeper keeper;
  keeper.SetPlaying(true, base::TimeTicks::Now());
  keeper.OnReported(MediaPosition(2.0, kDuration, base::Seconds(100),
                                  /*end_of_media=*/false));
  const base::TimeTicks paused =
      keeper.position()->last_updated_time() + base::Seconds(10);
  keeper.SetPlaying(false, paused);
  keeper.SetPlaying(true, paused + base::Minutes(1));

  ASSERT_TRUE(keeper.position());
  EXPECT_EQ(keeper.position()->playback_rate(), 2.0);
  const base::TimeTicks resumed = keeper.position()->last_updated_time();
  EXPECT_EQ(keeper.position()->GetPositionAtTime(resumed), base::Seconds(120));
  EXPECT_EQ(keeper.position()->GetPositionAtTime(resumed + base::Seconds(5)),
            base::Seconds(130));
}

TEST(MediaPositionKeeperTest, NothingWithoutAReport) {
  MediaPositionKeeper keeper;
  keeper.SetPlaying(true, base::TimeTicks::Now());
  keeper.OnSeek(base::Seconds(30));
  keeper.SetPlaying(false, base::TimeTicks::Now());
  EXPECT_FALSE(keeper.position());

  keeper.OnReported(MediaPosition(1.0, kDuration, base::Seconds(10),
                                  /*end_of_media=*/false));
  keeper.OnReported(std::nullopt);
  EXPECT_FALSE(keeper.position());
}

}  // namespace

}  // namespace zelium
