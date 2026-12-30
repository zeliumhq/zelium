// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/frame/zelium/media_session_policy.h"

#include <algorithm>
#include <utility>

namespace zelium {

MediaSessionPolicy::MediaSessionPolicy() = default;
MediaSessionPolicy::~MediaSessionPolicy() = default;

// static
bool MediaSessionPolicy::IsEligible(const MediaSessionFacts& facts) {
  return facts.controllable && facts.has_title && !facts.has_presentation &&
         !facts.is_call;
}

void MediaSessionPolicy::Update(const Id& id,
                                const MediaSessionFacts& facts,
                                base::TimeTicks now) {
  auto [it, added] = entries_.try_emplace(id);
  Entry& entry = it->second;
  if (added) {
    entry.sequence = next_sequence_++;
    entry.last_activity = now;
    entry.facts = facts;
    if (facts.playing) {
      entry.playing_since = now;
    }
    return;
  }

  const MediaSessionFacts before = entry.facts;
  const bool was_kept = IsKeptWhileMuted(entry);
  entry.facts = facts;

  // Playing, from the session's own facts as they come, held or not. Only
  // what it played with focus qualifies it: LoseFocus() counts it up to
  // then, and a session that played long enough before stays qualified.
  if (before.playing != facts.playing) {
    entry.last_activity = now;
    if (facts.playing) {
      entry.playing_since = now;
      if (entry.dismissed && entry.paused_since_dismissal) {
        entry.dismissed = false;
        entry.paused_since_dismissal = false;
      }
    } else {
      if (!entry.held && IsQualified(entry.playing_since, now)) {
        entry.qualified = true;
      }
      entry.playing_since = base::TimeTicks();
      if (entry.dismissed) {
        entry.paused_since_dismissal = true;
      }
    }
  } else if (facts.playing && !entry.held && !entry.qualified &&
             IsQualified(entry.playing_since, now)) {
    entry.qualified = true;
  }

  // The tab: gone out of sight, the card waits; come into sight, it hides.
  if (before.tab_in_sight && !facts.tab_in_sight) {
    entry.left_tab_at = now;
  } else if (facts.tab_in_sight) {
    entry.left_tab_at = base::TimeTicks();
  }

  // Unmuted, or silent: the hold runs out from now.
  if (was_kept && !IsKeptWhileMuted(entry)) {
    entry.held_until = now + kFocusLossHold;
  }
}

void MediaSessionPolicy::LoseFocus(const Id& id, base::TimeTicks now) {
  const auto it = entries_.find(id);
  if (it == entries_.end() || it->second.held) {
    return;
  }
  Entry& entry = it->second;
  // What it played up to now counts; from now until it gains focus again,
  // nothing does.
  if (IsQualified(entry, now)) {
    entry.qualified = true;
  }
  entry.held = entry.facts;
  entry.held_until = now + kFocusLossHold;
}

void MediaSessionPolicy::GainFocus(const Id& id, base::TimeTicks now) {
  const auto it = entries_.find(id);
  if (it == entries_.end() || !it->second.held) {
    return;
  }
  Entry& entry = it->second;
  entry.held.reset();
  entry.held_until = base::TimeTicks();
  // What it played without focus did not count.
  if (!entry.qualified && entry.facts.playing) {
    entry.playing_since = now;
  }
}

void MediaSessionPolicy::Remove(const Id& id) {
  entries_.erase(id);
}

void MediaSessionPolicy::Dismiss(const Id& id, base::TimeTicks now) {
  const auto it = entries_.find(id);
  if (it == entries_.end()) {
    return;
  }
  Entry& entry = it->second;
  entry.dismissed = true;
  // A session dismissed while paused shows again once it plays; one that
  // plays, as the player pauses it, once it was paused first.
  entry.paused_since_dismissal = !GetEffectiveFacts(entry).playing;
}

bool MediaSessionPolicy::Contains(const Id& id) const {
  return entries_.contains(id);
}

bool MediaSessionPolicy::IsDismissed(const Id& id) const {
  const auto it = entries_.find(id);
  return it != entries_.end() && it->second.dismissed;
}

bool MediaSessionPolicy::IsHeld(const Id& id) const {
  const auto it = entries_.find(id);
  return it != entries_.end() && it->second.held.has_value();
}

bool MediaSessionPolicy::IsKeptWhileMuted(const Id& id) const {
  const auto it = entries_.find(id);
  return it != entries_.end() && IsKeptWhileMuted(it->second);
}

std::vector<MediaSessionPolicy::Id> MediaSessionPolicy::GetVisible(
    base::TimeTicks now) const {
  std::vector<const std::pair<const Id, Entry>*> shown;
  for (const auto& pair : entries_) {
    if (IsShown(pair.second, now)) {
      shown.push_back(&pair);
    }
  }
  std::ranges::sort(shown, [](const auto* a, const auto* b) {
    const bool a_playing = GetEffectiveFacts(a->second).playing;
    const bool b_playing = GetEffectiveFacts(b->second).playing;
    if (a_playing != b_playing) {
      return a_playing;
    }
    if (a->second.last_activity != b->second.last_activity) {
      return a->second.last_activity > b->second.last_activity;
    }
    return a->second.sequence > b->second.sequence;
  });
  std::vector<Id> ids;
  for (const auto* pair : shown) {
    if (ids.size() == kMaxVisible) {
      break;
    }
    ids.push_back(pair->first);
  }
  return ids;
}

std::vector<MediaSessionPolicy::Id> MediaSessionPolicy::TakeExpired(
    base::TimeTicks now) {
  std::vector<Id> expired;
  for (auto it = entries_.begin(); it != entries_.end();) {
    if (IsExpired(it->second, now)) {
      expired.push_back(it->first);
      it = entries_.erase(it);
    } else {
      ++it;
    }
  }
  return expired;
}

std::optional<base::TimeTicks> MediaSessionPolicy::GetNextDeadline(
    base::TimeTicks now) const {
  std::optional<base::TimeTicks> next;
  const auto consider = [&](base::TimeTicks time) {
    if (time > now && (!next || time < *next)) {
      next = time;
    }
  };
  for (const auto& [id, entry] : entries_) {
    if (entry.held && !IsKeptWhileMuted(entry)) {
      consider(entry.held_until);
    }
    if (entry.dismissed) {
      continue;
    }
    const MediaSessionFacts facts = GetEffectiveFacts(entry);
    if (!entry.qualified && !entry.held && entry.facts.playing &&
        !entry.playing_since.is_null()) {
      consider(entry.playing_since + kShortPingDelay);
    }
    if (!entry.left_tab_at.is_null() && !facts.tab_in_sight) {
      consider(entry.left_tab_at + kSwitchAwayDelay);
    }
  }
  return next;
}

// static
MediaSessionFacts MediaSessionPolicy::GetEffectiveFacts(const Entry& entry) {
  if (!entry.held) {
    return entry.facts;
  }
  MediaSessionFacts facts = *entry.held;
  facts.picture_in_picture = entry.facts.picture_in_picture;
  facts.tab_in_sight = entry.facts.tab_in_sight;
  facts.tab_fullscreen = entry.facts.tab_fullscreen;
  facts.tab_muted = entry.facts.tab_muted;
  facts.tab_audible = entry.facts.tab_audible;
  return facts;
}

// static
bool MediaSessionPolicy::IsQualified(base::TimeTicks playing_since,
                                     base::TimeTicks now) {
  return !playing_since.is_null() && now - playing_since >= kShortPingDelay;
}

// static
bool MediaSessionPolicy::IsQualified(const Entry& entry, base::TimeTicks now) {
  return entry.qualified || (!entry.held && entry.facts.playing &&
                             IsQualified(entry.playing_since, now));
}

// static
bool MediaSessionPolicy::IsShown(const Entry& entry, base::TimeTicks now) {
  if (entry.dismissed) {
    return false;
  }
  const MediaSessionFacts facts = GetEffectiveFacts(entry);
  if (!IsEligible(facts) || facts.picture_in_picture || facts.tab_fullscreen ||
      facts.tab_in_sight) {
    return false;
  }
  if (!entry.left_tab_at.is_null() &&
      now < entry.left_tab_at + kSwitchAwayDelay) {
    return false;
  }
  return IsQualified(entry, now);
}

// static
bool MediaSessionPolicy::IsKeptWhileMuted(const Entry& entry) {
  // The tab's facts are as they are now; whether it played, as it was when
  // its focus was lost: a muted track that was paused makes no sound.
  return entry.held && entry.qualified && entry.facts.tab_muted &&
         (entry.facts.tab_audible || !entry.held->playing);
}

// static
bool MediaSessionPolicy::IsExpired(const Entry& entry, base::TimeTicks now) {
  return entry.held && !IsKeptWhileMuted(entry) && entry.held_until <= now;
}

MediaPositionKeeper::MediaPositionKeeper() = default;
MediaPositionKeeper::MediaPositionKeeper(const MediaPositionKeeper&) = default;
MediaPositionKeeper& MediaPositionKeeper::operator=(
    const MediaPositionKeeper&) = default;
MediaPositionKeeper::~MediaPositionKeeper() = default;

void MediaPositionKeeper::SetPlaying(bool playing, base::TimeTicks now) {
  if (playing == playing_) {
    return;
  }
  playing_ = playing;
  if (!position_) {
    return;
  }
  // From where it is now: frozen, or running on from there.
  position_ = media_session::MediaPosition(
      playing_ ? reported_rate_ : 0.0, position_->duration(),
      position_->GetPositionAtTime(now), position_->end_of_media());
}

void MediaPositionKeeper::OnReported(
    const std::optional<media_session::MediaPosition>& position) {
  if (position && position->playback_rate() > 0) {
    reported_rate_ = position->playback_rate();
  }
  if (!position || playing_) {
    position_ = position;
    return;
  }
  // Where the page says it is, as of its report, without a rate.
  position_ = media_session::MediaPosition(
      0.0, position->duration(),
      position->GetPositionAtTime(position->last_updated_time()),
      position->end_of_media());
}

void MediaPositionKeeper::OnSeek(base::TimeDelta time) {
  if (!position_) {
    return;
  }
  // From where the seek went, within the track: a seek made as the track
  // changed may be past the new one's end, which no MediaPosition can be.
  // Paused, it stands there; playing, it runs on from there, so a page that
  // does not report its position after a seek is never shown back where it
  // was.
  const base::TimeDelta duration = position_->duration();
  position_ = media_session::MediaPosition(
      playing_ ? reported_rate_ : 0.0, duration,
      std::clamp(time, base::TimeDelta(),
                 std::max(duration, base::TimeDelta())),
      /*end_of_media=*/false);
}

}  // namespace zelium
