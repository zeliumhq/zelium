// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/frame/zelium/media_sessions.h"

#include <string>
#include <utility>

#include "base/callback_list.h"
#include "base/containers/flat_set.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/recently_audible_helper.h"
#include "chrome/browser/ui/tab_ui_helper.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_muted_utils.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/tab_strip_user_gesture_details.h"
#include "components/split_tabs/split_tab_id.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/media_session.h"
#include "content/public/browser/media_session_service.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "services/media_session/public/cpp/media_metadata.h"
#include "services/media_session/public/mojom/media_session.mojom.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "url/gurl.h"

namespace zelium {

namespace {

using media_session::mojom::MediaSessionAction;

// The artwork a page offers, from the smallest that is still sharp at 32 DIP
// on a 1.5x screen up to what fills it at 4x.
constexpr int kArtworkMinimumSize = 48;
constexpr int kArtworkDesiredSize = 128;

}  // namespace

MediaItem::MediaItem() = default;
MediaItem::MediaItem(const MediaItem&) = default;
MediaItem& MediaItem::operator=(const MediaItem&) = default;
MediaItem::~MediaItem() = default;

bool IsSameForPlayer(const MediaItem& a, const MediaItem& b) {
  return a.id == b.id && a.title == b.title && a.subtitle == b.subtitle &&
         a.artwork.BackedBySameObjectAs(b.artwork) && a.favicon == b.favicon &&
         a.playing == b.playing && a.muted == b.muted &&
         a.controllable == b.controllable && a.can_previous == b.can_previous &&
         a.can_next == b.can_next && a.can_seek == b.can_seek &&
         a.can_picture_in_picture == b.can_picture_in_picture &&
         a.in_picture_in_picture == b.in_picture_in_picture &&
         a.position == b.position;
}

bool HasSeekableDuration(
    const std::optional<media_session::MediaPosition>& position) {
  if (!position) {
    return false;
  }
  const base::TimeDelta duration = position->duration();
  return duration.is_positive() && !duration.is_max() &&
         duration < MediaSessionTracker::kLiveDuration;
}

// One session: its controller, what it said last, and its tab.
class MediaSessionTracker::Session
    : public media_session::mojom::MediaControllerObserver,
      public media_session::mojom::MediaControllerImageObserver,
      public content::WebContentsObserver {
 public:
  Session(MediaSessionTracker* owner,
          const base::UnguessableToken& id,
          content::WebContents* contents)
      : content::WebContentsObserver(contents), owner_(owner) {
    item_.id = id;
    item_.muted = contents && contents->IsAudioMuted();
    // While its tab is muted, the card stays as long as the tab is audible,
    // which its speaker icon shows (MediaSessionPolicy::IsKeptWhileMuted()).
    if (RecentlyAudibleHelper* const audible =
            contents ? RecentlyAudibleHelper::FromWebContents(contents)
                     : nullptr) {
      audible_subscription_ =
          audible->RegisterRecentlyAudibleChangedCallback(base::BindRepeating(
              &Session::OnRecentlyAudibleChanged, base::Unretained(this)));
    }
    UpdateText();
    UpdateFavicon();
  }
  Session(const Session&) = delete;
  Session& operator=(const Session&) = delete;
  ~Session() override = default;

  // Takes the controller of the session, which has focus and whose tab is
  // in the tracker's window: once the tab is there, and again when the
  // session gains focus after losing it, which closes the old controller's
  // pipe. A new observer is told the session's whole state at once.
  void Bind(mojo::Remote<media_session::mojom::MediaController> controller) {
    observer_receiver_.reset();
    image_receiver_.reset();
    controller_ = std::move(controller);
    controller_->AddObserver(observer_receiver_.BindNewPipeAndPassRemote());
    controller_->ObserveImages(
        media_session::mojom::MediaSessionImageType::kArtwork,
        kArtworkMinimumSize, kArtworkDesiredSize,
        image_receiver_.BindNewPipeAndPassRemote());
  }

  // Its tab is not in the tracker's window: it left, or the session gained
  // focus again while in another one, whose tracker observes it. Drops the
  // controller and forgets what it told; a new one tells it all again once
  // the tab is back.
  void Unbind() {
    if (!is_bound()) {
      return;
    }
    controller_.reset();
    observer_receiver_.reset();
    image_receiver_.reset();
    info_.reset();
    metadata_.reset();
    muted_snapshot_.reset();
    position_ = MediaPositionKeeper();
    const base::UnguessableToken id = item_.id;
    const bool muted = item_.muted;
    item_ = MediaItem();
    item_.id = id;
    item_.muted = muted;
    UpdateText();
    UpdateFavicon();
  }

  bool is_bound() const { return controller_.is_bound(); }
  media_session::mojom::MediaController* controller() {
    return controller_.is_bound() ? controller_.get() : nullptr;
  }
  // What the card shows: the session as it was when its tab was muted,
  // while Chromium has taken it away, else as it is.
  const MediaItem& item() const {
    return UsesMutedSnapshot() ? muted_snapshot_->item : item_;
  }
  content::WebContents* contents() const { return web_contents(); }

  const std::optional<base::TimeTicks>& focus_lost_at() const {
    return focus_lost_at_;
  }
  void set_focus_lost_at(base::TimeTicks time) { focus_lost_at_ = time; }
  void clear_focus_lost_at() { focus_lost_at_.reset(); }

  // Its tab went to another page while the session had no focus: the media
  // it had is gone, and its card with it.
  bool page_gone() const { return page_gone_; }

  // The session's own facts for the policy; the tracker adds its tab's.
  MediaSessionFacts GetFacts() const {
    if (UsesMutedSnapshot()) {
      return muted_snapshot_->facts;
    }
    return GetLiveFacts();
  }

  // The tab's title or favicon may have changed.
  void OnTabChanged() {
    UpdateText();
    UpdateFavicon();
  }

  // The player moved playback to `time`: a paused track's card stands
  // there, and one that plays runs on from there.
  void OnSeek(base::TimeDelta time) {
    position_.OnSeek(time);
    item_.position = position_.position();
    owner_->OnSessionChanged();
  }

  // media_session::mojom::MediaControllerObserver:
  void MediaSessionInfoChanged(
      media_session::mojom::MediaSessionInfoPtr info) override {
    info_ = std::move(info);
    item_.playing =
        info_ && info_->playback_state ==
                     media_session::mojom::MediaPlaybackState::kPlaying;
    item_.in_picture_in_picture =
        info_ && info_->picture_in_picture_state ==
                     media_session::mojom::MediaPictureInPictureState::
                         kInPictureInPicture;
    position_.SetPlaying(item_.playing, base::TimeTicks::Now());
    item_.position = position_.position();
    // A muted video can keep control until it leaves picture-in-picture.
    // Keep the snapshot ready until the tab has sound and control again.
    if (!item_.muted && !UsesMutedSnapshot()) {
      muted_snapshot_.reset();
    }
    owner_->OnSessionChanged();
  }
  void MediaSessionMetadataChanged(
      const std::optional<media_session::MediaMetadata>& metadata) override {
    metadata_ = metadata;
    UpdateText();
    owner_->OnSessionChanged();
  }
  void MediaSessionActionsChanged(
      const std::vector<MediaSessionAction>& actions) override {
    const base::flat_set<MediaSessionAction> set(actions.begin(),
                                                 actions.end());
    item_.can_previous = set.contains(MediaSessionAction::kPreviousTrack);
    item_.can_next = set.contains(MediaSessionAction::kNextTrack);
    item_.can_seek = set.contains(MediaSessionAction::kSeekTo);
    item_.can_picture_in_picture =
        set.contains(MediaSessionAction::kEnterPictureInPicture) ||
        set.contains(MediaSessionAction::kExitPictureInPicture);
    owner_->OnSessionChanged();
  }
  void MediaSessionChanged(
      const std::optional<base::UnguessableToken>& request_id) override {}
  void MediaSessionPositionChanged(
      const std::optional<media_session::MediaPosition>& position) override {
    position_.OnReported(position);
    item_.position = position_.position();
    owner_->OnSessionChanged();
  }

  // media_session::mojom::MediaControllerImageObserver:
  void MediaControllerImageChanged(
      media_session::mojom::MediaSessionImageType type,
      const SkBitmap& bitmap) override {
    if (type != media_session::mojom::MediaSessionImageType::kArtwork) {
      return;
    }
    item_.artwork = bitmap.drawsNothing()
                        ? gfx::ImageSkia()
                        : gfx::ImageSkia::CreateFrom1xBitmap(bitmap);
    owner_->OnSessionChanged();
  }
  void MediaControllerChapterImageChanged(int chapter_index,
                                          const SkBitmap& bitmap) override {}

  // content::WebContentsObserver:
  void DidUpdateAudioMutingState(bool muted) override {
    // Told at once, before Chromium takes the session's focus and control
    // away, which it says through the controller: the session as it is now
    // is what its card goes on showing.
    if (muted && !UsesMutedSnapshot() && info_ && info_->is_controllable &&
        !focus_lost_at_) {
      muted_snapshot_.emplace();
      muted_snapshot_->item = item_;
      muted_snapshot_->item.controllable = false;
      muted_snapshot_->facts = GetLiveFacts();
    } else if (!muted && !UsesMutedSnapshot()) {
      // When control never left, no further session update is guaranteed.
      muted_snapshot_.reset();
    }
    item_.muted = muted;
    if (muted_snapshot_) {
      muted_snapshot_->item.muted = muted;
    }
    owner_->OnSessionChanged();
  }
  void MediaPictureInPictureChanged(bool is_picture_in_picture) override {
    // The tab still reports the window closing after the controller is gone.
    if (muted_snapshot_) {
      muted_snapshot_->item.in_picture_in_picture = is_picture_in_picture;
      muted_snapshot_->facts.picture_in_picture = is_picture_in_picture;
      owner_->OnSessionChanged();
    }
  }
  void DidToggleFullscreenModeForTab(bool entered_fullscreen,
                                     bool will_cause_resize) override {
    owner_->OnSessionChanged();
  }
  void PrimaryPageChanged(content::Page& page) override {
    // A session with focus loses it as its players go with the old page,
    // and is held as usual. One without, held as its tab is muted or
    // between two tracks, had its media on the old page.
    if (focus_lost_at_) {
      page_gone_ = true;
      owner_->OnSessionChanged();
    }
  }
  void WebContentsDestroyed() override { owner_->OnSessionChanged(); }

 private:
  // The session as it was when its tab was muted.
  struct MutedSnapshot {
    MediaItem item;
    MediaSessionFacts facts;
  };

  // Chromium has taken the session away from its muted tab: it lost focus,
  // or says it can't be controlled, or has said nothing since it was bound
  // again. Its card is as it was when the tab was muted.
  bool UsesMutedSnapshot() const {
    return muted_snapshot_.has_value() &&
           (focus_lost_at_.has_value() || !info_ || !info_->is_controllable);
  }

  MediaSessionFacts GetLiveFacts() const {
    MediaSessionFacts facts;
    facts.has_title = !item_.title.empty();
    if (info_) {
      facts.controllable = info_->is_controllable;
      facts.has_presentation = info_->has_presentation;
      facts.is_call =
          info_->microphone_state !=
              media_session::mojom::MicrophoneState::kUnknown ||
          info_->camera_state != media_session::mojom::CameraState::kUnknown;
      facts.playing = item_.playing;
      facts.picture_in_picture = item_.in_picture_in_picture;
    }
    return facts;
  }

  void OnRecentlyAudibleChanged(bool was_recently_audible) {
    // Only a muted tab's card depends on it.
    if (item_.muted) {
      owner_->OnSessionChanged();
    }
  }

  // The title is the track's, or the tab's while the page names none. Below
  // it the artist, or else the site.
  void UpdateText() {
    content::WebContents* const contents = web_contents();
    item_.title = metadata_ && !metadata_->title.empty()
                      ? metadata_->title
                      : (contents ? contents->GetTitle() : std::u16string());
    if (metadata_ && !metadata_->artist.empty()) {
      item_.subtitle = metadata_->artist;
    } else if (metadata_ && !metadata_->source_title.empty()) {
      item_.subtitle = metadata_->source_title;
    } else {
      item_.subtitle =
          contents ? base::UTF8ToUTF16(contents->GetLastCommittedURL().host())
                   : std::u16string();
    }
  }

  void UpdateFavicon() {
    content::WebContents* const contents = web_contents();
    tabs::TabInterface* const tab =
        contents ? tabs::TabInterface::MaybeGetFromContents(contents) : nullptr;
    TabUIHelper* const helper = tab ? TabUIHelper::From(tab) : nullptr;
    item_.favicon = helper ? helper->GetFavicon() : ui::ImageModel();
  }

  const raw_ptr<MediaSessionTracker> owner_;
  MediaItem item_;
  media_session::mojom::MediaSessionInfoPtr info_;
  std::optional<media_session::MediaMetadata> metadata_;
  MediaPositionKeeper position_;
  // When it lost audio focus, while it has none.
  std::optional<base::TimeTicks> focus_lost_at_;
  std::optional<MutedSnapshot> muted_snapshot_;
  bool page_gone_ = false;
  base::CallbackListSubscription audible_subscription_;

  mojo::Remote<media_session::mojom::MediaController> controller_;
  mojo::Receiver<media_session::mojom::MediaControllerObserver>
      observer_receiver_{this};
  mojo::Receiver<media_session::mojom::MediaControllerImageObserver>
      image_receiver_{this};
};

MediaSessionTracker::MediaSessionTracker(Profile* profile,
                                         TabStripModel* model,
                                         base::RepeatingClosure on_changed)
    : model_(model), on_changed_(std::move(on_changed)) {
  model_->AddObserver(this);
  content::GetMediaSessionService().BindAudioFocusManager(
      audio_focus_.BindNewPipeAndPassReceiver());
  content::GetMediaSessionService().BindMediaControllerManager(
      controller_manager_.BindNewPipeAndPassReceiver());
  // The sessions of this profile alone: an incognito window's are its own.
  const base::UnguessableToken& source_id =
      content::MediaSession::GetSourceId(profile);
  audio_focus_->AddSourceObserver(source_id,
                                  focus_receiver_.BindNewPipeAndPassRemote());
  audio_focus_->GetSourceFocusRequests(
      source_id, base::BindOnce(&MediaSessionTracker::OnReceivedFocusRequests,
                                weak_factory_.GetWeakPtr()));
}

MediaSessionTracker::~MediaSessionTracker() = default;

std::vector<const MediaItem*> MediaSessionTracker::GetVisibleItems() const {
  std::vector<const MediaItem*> items;
  for (const base::UnguessableToken& id : visible_) {
    if (const Session* const session = FindSession(id)) {
      items.push_back(&session->item());
    }
  }
  return items;
}

void MediaSessionTracker::TogglePlayPause(const base::UnguessableToken& id) {
  Session* const session = FindSession(id);
  media_session::mojom::MediaController* const controller =
      session ? session->controller() : nullptr;
  if (!controller) {
    return;
  }
  if (session->item().playing) {
    controller->Suspend();
  } else {
    controller->Resume();
  }
}

void MediaSessionTracker::PreviousTrack(const base::UnguessableToken& id) {
  if (Session* const session = FindSession(id);
      session && session->controller()) {
    session->controller()->PreviousTrack();
  }
}

void MediaSessionTracker::NextTrack(const base::UnguessableToken& id) {
  if (Session* const session = FindSession(id);
      session && session->controller()) {
    session->controller()->NextTrack();
  }
}

void MediaSessionTracker::SeekTo(const base::UnguessableToken& id,
                                 base::TimeDelta time) {
  // SeekTo() alone: no Suspend() before nor Resume() after, as a scrubber
  // that pauses while it is dragged does, so a paused track stays paused
  // and one that plays goes on playing from there.
  if (Session* const session = FindSession(id);
      session && session->controller()) {
    session->controller()->SeekTo(time);
    session->OnSeek(time);
  }
}

void MediaSessionTracker::ToggleMute(const base::UnguessableToken& id) {
  Session* const session = FindSession(id);
  content::WebContents* const contents =
      session ? session->contents() : nullptr;
  if (!contents) {
    return;
  }
  // As the speaker icon of the tab in the strip mutes it: the strip shows
  // the tab as muted, and its menu offers to unmute it.
  SetTabAudioMuted(contents, !contents->IsAudioMuted(),
                   TabMutedReason::kAudioIndicator, std::string());
}

void MediaSessionTracker::TogglePictureInPicture(
    const base::UnguessableToken& id) {
  Session* const session = FindSession(id);
  media_session::mojom::MediaController* const controller =
      session ? session->controller() : nullptr;
  if (!controller) {
    return;
  }
  if (session->item().in_picture_in_picture) {
    controller->ExitPictureInPicture();
  } else {
    controller->EnterPictureInPicture();
  }
}

void MediaSessionTracker::Dismiss(const base::UnguessableToken& id) {
  Session* const session = FindSession(id);
  if (!session) {
    return;
  }
  if (session->item().playing && session->controller()) {
    session->controller()->Suspend();
  }
  policy_.Dismiss(id, base::TimeTicks::Now());
  OnSessionChanged();
}

void MediaSessionTracker::ShowTab(const base::UnguessableToken& id) {
  Session* const session = FindSession(id);
  content::WebContents* const contents =
      session ? session->contents() : nullptr;
  if (!contents || !model_) {
    return;
  }
  const int index = model_->GetIndexOfWebContents(contents);
  if (index == TabStripModel::kNoTab) {
    return;
  }
  // The workspaces switch to the tab's own (WorkspaceModel).
  model_->ActivateTabAt(index,
                        TabStripUserGestureDetails(
                            TabStripUserGestureDetails::GestureType::kOther));
}

void MediaSessionTracker::OnFocusGained(
    media_session::mojom::AudioFocusRequestStatePtr state) {
  if (state && state->request_id) {
    AddSession(*state->request_id);
  }
}

void MediaSessionTracker::OnFocusLost(
    media_session::mojom::AudioFocusRequestStatePtr state) {
  if (!state || !state->request_id) {
    return;
  }
  Session* const session = FindSession(*state->request_id);
  if (!session) {
    return;
  }
  const base::TimeTicks now = base::TimeTicks::Now();
  session->set_focus_lost_at(now);
  policy_.LoseFocus(*state->request_id, now);
  OnSessionChanged();
}

void MediaSessionTracker::OnRequestIdReleased(
    const base::UnguessableToken& request_id) {
  // The tab's contents are gone, closed or discarded: no hold.
  sessions_.erase(request_id);
  policy_.Remove(request_id);
  OnSessionChanged();
}

void MediaSessionTracker::OnTabStripModelChanged(
    TabStripModel* tab_strip_model,
    const TabStripModelChange& change,
    const TabStripSelectionChange& selection) {
  // A tab came, went, was replaced (discarded) or another became active.
  OnSessionChanged();
}

void MediaSessionTracker::OnTabChangedAt(tabs::TabInterface* tab,
                                         TabChangeType change_type) {
  if (change_type != TabChangeType::kAll || !tab) {
    return;
  }
  content::WebContents* const contents = tab->GetContents();
  bool changed = false;
  for (auto& [id, session] : sessions_) {
    if (contents && session->contents() == contents) {
      session->OnTabChanged();
      changed = true;
    }
  }
  if (changed) {
    OnSessionChanged();
  }
}

void MediaSessionTracker::OnSplitTabChanged(const SplitTabChange& change) {
  // A split view came or went, or its tabs changed: which tabs are in sight
  // may have, without another tab becoming active.
  OnSessionChanged();
}

void MediaSessionTracker::OnTabStripModelDestroyed(
    TabStripModel* tab_strip_model) {
  model_ = nullptr;
  OnSessionChanged();
}

void MediaSessionTracker::OnReceivedFocusRequests(
    std::vector<media_session::mojom::AudioFocusRequestStatePtr> requests) {
  for (const auto& request : requests) {
    if (request && request->request_id) {
      AddSession(*request->request_id);
    }
  }
}

void MediaSessionTracker::AddSession(const base::UnguessableToken& id) {
  Session* session = FindSession(id);
  // Told twice of a session that has focus, as when its type of focus
  // changes.
  if (session && !session->focus_lost_at()) {
    return;
  }
  // The media of the tab's new page, which has the request of the old one:
  // a session of its own, not the old card.
  if (session && session->page_gone()) {
    sessions_.erase(id);
    policy_.Remove(id);
    session = nullptr;
  }
  if (!session) {
    auto owned = std::make_unique<Session>(
        this, id, content::MediaSession::GetWebContentsFromRequestId(id));
    session = owned.get();
    sessions_[id] = std::move(owned);
  }
  session->clear_focus_lost_at();
  // A controller only for a tab of this window, a new one for a session
  // whose focus was lost, as that closed the old one. Another window's
  // session is only known, so that its tab gets one once it is dragged here
  // (Evaluate()).
  if (IsInWindow(session->contents())) {
    BindController(*session, id);
  } else {
    session->Unbind();
  }
  policy_.GainFocus(id, base::TimeTicks::Now());
  OnSessionChanged();
}

bool MediaSessionTracker::IsInWindow(content::WebContents* contents) const {
  return model_ && contents &&
         model_->GetIndexOfWebContents(contents) != TabStripModel::kNoTab;
}

void MediaSessionTracker::BindController(Session& session,
                                         const base::UnguessableToken& id) {
  mojo::Remote<media_session::mojom::MediaController> controller;
  controller_manager_->CreateMediaControllerForSession(
      controller.BindNewPipeAndPassReceiver(), id);
  session.Bind(std::move(controller));
}

MediaSessionTracker::Session* MediaSessionTracker::FindSession(
    const base::UnguessableToken& id) const {
  const auto it = sessions_.find(id);
  return it == sessions_.end() ? nullptr : it->second.get();
}

void MediaSessionTracker::OnSessionChanged() {
  // Once for a burst: a session that gains focus tells its info, metadata,
  // actions, position and artwork one after the other.
  if (evaluate_pending_) {
    return;
  }
  evaluate_pending_ = true;
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&MediaSessionTracker::Evaluate,
                                weak_factory_.GetWeakPtr()));
}

void MediaSessionTracker::Evaluate() {
  evaluate_pending_ = false;
  deadline_timer_.Stop();
  const base::TimeTicks now = base::TimeTicks::Now();

  content::WebContents* const active =
      model_ ? model_->GetActiveWebContents() : nullptr;
  // Both sides of the active split view are in sight.
  tabs::TabInterface* const active_tab =
      model_ ? model_->GetActiveTab() : nullptr;
  const std::optional<split_tabs::SplitTabId> active_split =
      active_tab ? active_tab->GetSplit() : std::nullopt;
  for (auto it = sessions_.begin(); it != sessions_.end();) {
    Session& session = *it->second;
    const base::UnguessableToken& id = it->first;
    // A session that lost focus in a tab of another window is not held for
    // this one; it is let go when its hold is over. One whose tab went to
    // another page while it had no focus has nothing left to show.
    if (session.page_gone() ||
        (session.focus_lost_at() &&
         now - *session.focus_lost_at() >= MediaSessionPolicy::kFocusLossHold &&
         !policy_.Contains(id))) {
      policy_.Remove(id);
      it = sessions_.erase(it);
      continue;
    }
    content::WebContents* const contents = session.contents();
    if (!IsInWindow(contents)) {
      // Another window's tab, or one that left this window: that window
      // observes it, and this one neither decodes its artwork nor hears of
      // its changes.
      session.Unbind();
      policy_.Remove(id);
      ++it;
      continue;
    }
    // A tab dragged here from another window, whose session has focus.
    if (!session.focus_lost_at() && !session.is_bound()) {
      BindController(session, id);
    }
    MediaSessionFacts facts = session.GetFacts();
    const tabs::TabInterface* const tab =
        tabs::TabInterface::MaybeGetFromContents(contents);
    facts.tab_in_sight = IsTabInSight(
        contents == active, tab ? tab->GetSplit() : std::nullopt, active_split);
    facts.tab_fullscreen = contents->IsFullscreen();
    facts.tab_muted = contents->IsAudioMuted();
    const RecentlyAudibleHelper* const audible =
        RecentlyAudibleHelper::FromWebContents(contents);
    facts.tab_audible = audible ? audible->WasRecentlyAudible()
                                : contents->IsCurrentlyAudible();
    const bool known = policy_.Contains(id);
    policy_.Update(id, facts, now);
    // Came into the window without focus: held for what is left of it.
    if (!known && session.focus_lost_at()) {
      policy_.LoseFocus(id, *session.focus_lost_at());
    }
    ++it;
  }
  for (const base::UnguessableToken& id : policy_.TakeExpired(now)) {
    sessions_.erase(id);
  }

  visible_ = policy_.GetVisible(now);
  if (const std::optional<base::TimeTicks> deadline =
          policy_.GetNextDeadline(now)) {
    deadline_timer_.Start(
        FROM_HERE, *deadline - now,
        base::BindOnce(&MediaSessionTracker::Evaluate, base::Unretained(this)));
  }
  // Most changes are to sessions the player doesn't show, or to nothing it
  // shows of them; telling it of those would lay out the strips of every
  // window for nothing.
  if (TakeVisibleChange()) {
    on_changed_.Run();
  }
}

bool MediaSessionTracker::TakeVisibleChange() {
  const std::vector<const MediaItem*> items = GetVisibleItems();
  bool changed = items.size() != shown_items_.size();
  for (size_t i = 0; !changed && i < items.size(); ++i) {
    changed = !IsSameForPlayer(*items[i], shown_items_[i]);
  }
  if (!changed) {
    return false;
  }
  shown_items_.clear();
  for (const MediaItem* const item : items) {
    shown_items_.push_back(*item);
  }
  return true;
}

}  // namespace zelium
