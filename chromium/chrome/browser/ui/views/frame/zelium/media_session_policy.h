// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_MEDIA_SESSION_POLICY_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_MEDIA_SESSION_POLICY_H_

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <vector>

#include "base/time/time.h"
#include "base/unguessable_token.h"
#include "services/media_session/public/cpp/media_position.h"

namespace zelium {

// What the sidebar's media player (media_player.h) knows of one media
// session of a tab of its window at a moment: the session's own state, from
// its MediaSessionInfo and metadata, and that of its tab.
struct MediaSessionFacts {
  // The session's info says the user may control it (is_controllable).
  bool controllable = false;
  // It has a title to show: the page's metadata, or the tab's title.
  bool has_title = false;
  // Its tab is presenting to another screen (has_presentation): the cast
  // dialog has its own controls.
  bool has_presentation = false;
  // A WebRTC call: the session tracks a microphone or a camera
  // (microphone_state or camera_state other than kUnknown). A call has
  // nothing to play, pause or skip.
  bool is_call = false;
  // The session plays (playback_state kPlaying).
  bool playing = false;
  // Its video is in a picture-in-picture window, which has its own controls.
  bool picture_in_picture = false;

  // Its tab is in sight (IsTabInSight()): the active tab of the window, or
  // the other side of the active tab's split view. The page shows itself.
  bool tab_in_sight = false;
  // Its tab is fullscreen.
  bool tab_fullscreen = false;
  // Its tab is muted (WebContents::IsAudioMuted()). Chromium takes the audio
  // focus of the media of a muted tab away, and with it the session's
  // control (MediaSessionController::IsMediaSessionNeeded()), while the
  // media plays on without sound.
  bool tab_muted = false;
  // Its tab is audible or was in the last 2 s, muted or not: what its
  // speaker icon in the strip shows (RecentlyAudibleHelper).
  bool tab_audible = false;

  bool operator==(const MediaSessionFacts&) const = default;
};

// Whether a tab is in sight in its window: `active`, the window's active tab,
// or in the split view of the active tab (`split` and `active_split` are the
// two tabs' split views, if any; split_tabs::SplitTabId in the browser). The
// page of either side of the active split view shows itself.
template <typename SplitId>
bool IsTabInSight(bool active,
                  const std::optional<SplitId>& split,
                  const std::optional<SplitId>& active_split) {
  return active || (split.has_value() && split == active_split);
}

// Which media sessions of a window the player shows, and in which order: a
// pure function of the facts and of the time they were given at, so the
// tracker (media_sessions.h) keeps no timing of its own and the rules are
// tested without a browser (media_session_policy_unittest.cc). It knows
// nothing of mojo or views; time passes only through the `now` of each call,
// and GetNextDeadline() says when the answer changes without a call.
//
// A session shows while
// - it is eligible (IsEligible()): controllable, titled, not presented to
//   another screen and not a call;
// - its tab is not in sight (IsTabInSight()), nor fullscreen, and its video
//   is not in a picture-in-picture window: the page or that window shows it
//   already. A tab that comes into sight hides its card at once; one that
//   goes out of sight shows it kSwitchAwayDelay later, so a quick look at
//   another tab and back does not flash it;
// - it has played for kShortPingDelay without a stop once: a notification
//   sound or an autoplaying preview that stops sooner never shows;
// - the user did not dismiss it (Dismiss()) since it last started to play.
//
// A session that is paused stays, as long as all of that holds. One that
// loses audio focus, as a page does between two tracks or around an ad,
// keeps its card as it was for kFocusLossHold (LoseFocus()), and goes on
// where it was when it gains focus again in that time; else it ends
// (TakeExpired()). Playing while its focus is lost does not count toward
// kShortPingDelay.
//
// A muted tab loses the focus of its media, which plays on without sound,
// and gains it again once unmuted. A session that qualified before keeps
// its card held for as long as its tab stays muted and either is audible,
// its media still playing, or was paused when it lost focus
// (IsKeptWhileMuted()); its kFocusLossHold starts when that ends. A
// session that never played with sound for kShortPingDelay never shows.
//
// Sessions that play come first, then the others, each from the one that
// started or stopped playing last, and at most kMaxVisible show.
class MediaSessionPolicy {
 public:
  using Id = base::UnguessableToken;

  static constexpr base::TimeDelta kSwitchAwayDelay = base::Milliseconds(500);
  static constexpr base::TimeDelta kShortPingDelay = base::Milliseconds(1000);
  static constexpr base::TimeDelta kFocusLossHold = base::Milliseconds(2500);
  static constexpr size_t kMaxVisible = 3;

  MediaSessionPolicy();
  MediaSessionPolicy(const MediaSessionPolicy&) = delete;
  MediaSessionPolicy& operator=(const MediaSessionPolicy&) = delete;
  ~MediaSessionPolicy();

  // Whether a session with `facts` is one the player can show at all,
  // whatever its tab and its timing.
  static bool IsEligible(const MediaSessionFacts& facts);

  // The session `id` has `facts` at `now`. A session not known yet starts
  // here. While the session's focus is lost, its own facts are kept for the
  // card and only those of its tab count.
  void Update(const Id& id,
              const MediaSessionFacts& facts,
              base::TimeTicks now);

  // The session lost audio focus at `now`: its card stays as it is until
  // GainFocus(), or ends kFocusLossHold later, or once its tab is no longer
  // muted and audible (IsKeptWhileMuted()).
  void LoseFocus(const Id& id, base::TimeTicks now);
  // It has focus again at `now`: its card goes on with the facts given
  // since, and what it plays from now on counts toward kShortPingDelay.
  void GainFocus(const Id& id, base::TimeTicks now);

  // The session ended, or its tab left the window or closed: it is forgotten.
  void Remove(const Id& id);

  // The user dismissed the card: it stays hidden until the session plays
  // again after it was paused (the player pauses a session it dismisses).
  void Dismiss(const Id& id, base::TimeTicks now);

  bool Contains(const Id& id) const;
  bool IsDismissed(const Id& id) const;
  // Whether the session lost focus and its card is held.
  bool IsHeld(const Id& id) const;
  // Whether its card is held without a time limit, as its tab is muted.
  bool IsKeptWhileMuted(const Id& id) const;

  // The sessions to show at `now`, front first.
  std::vector<Id> GetVisible(base::TimeTicks now) const;

  // Forgets the sessions whose focus was lost kFocusLossHold or longer before
  // `now`, and returns them.
  std::vector<Id> TakeExpired(base::TimeTicks now);

  // The first time after `now` at which GetVisible() or TakeExpired() may
  // give another answer without any call in between; none while nothing
  // waits.
  std::optional<base::TimeTicks> GetNextDeadline(base::TimeTicks now) const;

 private:
  struct Entry {
    // The facts last given.
    MediaSessionFacts facts;
    // The session's facts when its focus was lost, while it is held.
    std::optional<MediaSessionFacts> held;
    base::TimeTicks held_until;

    // When the session started to play, while it plays.
    base::TimeTicks playing_since;
    // It played kShortPingDelay without a stop once.
    bool qualified = false;
    // When it last started or stopped playing, or appeared: the order.
    base::TimeTicks last_activity;
    // The order of arrival, for sessions with the same `last_activity`.
    uint64_t sequence = 0;

    // When its tab went out of sight; null while the tab is in sight and for
    // a tab that never was.
    base::TimeTicks left_tab_at;

    bool dismissed = false;
    // The session was paused after the dismissal.
    bool paused_since_dismissal = false;
  };

  // The facts that decide the card: those of the session when its focus was
  // lost, with its tab's as they are now.
  static MediaSessionFacts GetEffectiveFacts(const Entry& entry);
  // Played since `playing_since` for kShortPingDelay by `now`.
  static bool IsQualified(base::TimeTicks playing_since, base::TimeTicks now);
  // Qualified, or so by now with what it played since it last had focus.
  static bool IsQualified(const Entry& entry, base::TimeTicks now);
  static bool IsShown(const Entry& entry, base::TimeTicks now);
  static bool IsKeptWhileMuted(const Entry& entry);
  // The hold is over: not kept while muted, and past `held_until`.
  static bool IsExpired(const Entry& entry, base::TimeTicks now);

  std::map<Id, Entry> entries_;
  uint64_t next_sequence_ = 0;
};

// Where playback of one session is, as its card shows it
// (MediaItem::position): the page's last report, or the user's seek since,
// while the session plays, running on as MediaPosition::GetPosition()
// extrapolates it; still while it is paused. A page may report a playback rate
// of 1 with a paused track, whose time would run on to its end. Pure, as
// MediaSessionPolicy is: time passes only through the `now` of each call.
class MediaPositionKeeper {
 public:
  MediaPositionKeeper();
  MediaPositionKeeper(const MediaPositionKeeper&);
  MediaPositionKeeper& operator=(const MediaPositionKeeper&);
  ~MediaPositionKeeper();

  const std::optional<media_session::MediaPosition>& position() const {
    return position_;
  }

  // The session started or stopped playing at `now`. Paused, the position
  // stays where it is at `now`; playing again, it runs on from there at the
  // rate the page last reported, until the page reports anew.
  void SetPlaying(bool playing, base::TimeTicks now);

  // The page reported `position`. While the session is paused it is taken
  // without its rate.
  void OnReported(const std::optional<media_session::MediaPosition>& position);

  // The user moved playback to `time`, which is taken within the track's
  // duration. The position stays there while the session is paused, and
  // runs on from there at the rate the page last reported while it plays,
  // until the page says otherwise.
  void OnSeek(base::TimeDelta time);

 private:
  std::optional<media_session::MediaPosition> position_;
  bool playing_ = false;
  // The rate of the page's last report with one, for a session that plays
  // again.
  double reported_rate_ = 1.0;
};

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_MEDIA_SESSION_POLICY_H_
