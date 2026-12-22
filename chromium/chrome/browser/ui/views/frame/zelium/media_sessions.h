// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_MEDIA_SESSIONS_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_MEDIA_SESSIONS_H_

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "base/unguessable_token.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "chrome/browser/ui/views/frame/zelium/media_session_policy.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "services/media_session/public/cpp/media_position.h"
#include "services/media_session/public/mojom/audio_focus.mojom.h"
#include "services/media_session/public/mojom/media_controller.mojom.h"
#include "ui/base/models/image_model.h"
#include "ui/gfx/image/image_skia.h"

class Profile;
class TabStripModel;

namespace content {
class WebContents;
}  // namespace content

namespace zelium {

// One media session as the sidebar's player shows it (media_player.h).
struct MediaItem {
  MediaItem();
  MediaItem(const MediaItem&);
  MediaItem& operator=(const MediaItem&);
  ~MediaItem();

  base::UnguessableToken id;
  // The track's title, or the tab's.
  std::u16string title;
  // Its artist, or the site it plays on.
  std::u16string subtitle;
  // The page's artwork; null without one.
  gfx::ImageSkia artwork;
  // The tab's favicon, for a track without artwork.
  ui::ImageModel favicon;

  bool playing = false;
  // The tab is muted (WebContents::IsAudioMuted()).
  bool muted = false;
  // The player's commands reach the session. Not while its tab is muted:
  // Chromium then takes the session's focus and control away, and its card
  // shows it as it was when it was muted, whose only control is to unmute.
  bool controllable = true;
  // The session handles these.
  bool can_previous = false;
  bool can_next = false;
  bool can_seek = false;
  bool can_picture_in_picture = false;
  bool in_picture_in_picture = false;
  // Where playback is, when the page says; it runs on by itself as
  // MediaPosition::GetPosition() extrapolates it while the session plays,
  // and stands still while it is paused (MediaPositionKeeper).
  std::optional<media_session::MediaPosition> position;
};

// Whether the player shows `a` and `b` alike: every field of the card, the
// artwork and the favicon by their image, the position by where it is now.
bool IsSameForPlayer(const MediaItem& a, const MediaItem& b);

// Whether `position` has a length to show a bar for: known, not zero, and
// not that of a live stream, which is base::TimeDelta::Max() or a duration
// no track has (kLiveDuration and longer).
bool HasSeekableDuration(
    const std::optional<media_session::MediaPosition>& position);

// The media sessions of the tabs of one window, for its sidebar player: one
// per window, owned by the player and gone with it, as the workspaces'
// switcher of a window is. It follows the audio focus of the window's
// profile (an incognito window's own), keeps a MediaController for each
// session with focus whose tab is in the window, and gives the player those
// that the policy (media_session_policy.h) shows of this window's tabs, in
// its order. It runs nothing between changes but a timer for the policy's
// next deadline, and tells the player only of changes to what it shows.
class MediaSessionTracker : public media_session::mojom::AudioFocusObserver,
                            public TabStripModelObserver {
 public:
  // The duration from which a session counts as a live stream.
  static constexpr base::TimeDelta kLiveDuration = base::Seconds(900000);

  MediaSessionTracker(Profile* profile,
                      TabStripModel* model,
                      base::RepeatingClosure on_changed);
  MediaSessionTracker(const MediaSessionTracker&) = delete;
  MediaSessionTracker& operator=(const MediaSessionTracker&) = delete;
  ~MediaSessionTracker() override;

  // The items to show, front first; at most MediaSessionPolicy::kMaxVisible.
  // Valid until the next call of `on_changed`, which runs when they or
  // anything of them the player shows changed (IsSameForPlayer()).
  std::vector<const MediaItem*> GetVisibleItems() const;

  // What the player's buttons do with the session `id`. Each does nothing
  // for a session that is gone.
  void TogglePlayPause(const base::UnguessableToken& id);
  void PreviousTrack(const base::UnguessableToken& id);
  void NextTrack(const base::UnguessableToken& id);
  // Moves playback to `time`, and nothing else: a paused track stays paused,
  // and its card stands at `time`; one that plays runs on from there.
  void SeekTo(const base::UnguessableToken& id, base::TimeDelta time);
  // Mutes or unmutes the tab, as its speaker icon in the strip does, which
  // then shows it.
  void ToggleMute(const base::UnguessableToken& id);
  void TogglePictureInPicture(const base::UnguessableToken& id);
  // Pauses the session if it plays and hides its card until it plays again.
  void Dismiss(const base::UnguessableToken& id);
  // Activates the session's tab, which switches to its workspace.
  void ShowTab(const base::UnguessableToken& id);

  // media_session::mojom::AudioFocusObserver:
  void OnFocusGained(
      media_session::mojom::AudioFocusRequestStatePtr state) override;
  void OnFocusLost(
      media_session::mojom::AudioFocusRequestStatePtr state) override;
  void OnRequestIdReleased(const base::UnguessableToken& request_id) override;

  // TabStripModelObserver:
  void OnTabStripModelChanged(
      TabStripModel* tab_strip_model,
      const TabStripModelChange& change,
      const TabStripSelectionChange& selection) override;
  void OnTabChangedAt(tabs::TabInterface* tab,
                      TabChangeType change_type) override;
  void OnSplitTabChanged(const SplitTabChange& change) override;
  void OnTabStripModelDestroyed(TabStripModel* tab_strip_model) override;

 private:
  class Session;

  void OnReceivedFocusRequests(
      std::vector<media_session::mojom::AudioFocusRequestStatePtr> requests);
  // A session with focus, new or one whose focus was lost.
  void AddSession(const base::UnguessableToken& id);
  // Whether `contents` is a tab of this window.
  bool IsInWindow(content::WebContents* contents) const;
  // Gives the session `id`, which has focus and whose tab is in this window,
  // a controller.
  void BindController(Session& session, const base::UnguessableToken& id);
  Session* FindSession(const base::UnguessableToken& id) const;
  // Something of a session or of the window's tabs changed: Evaluate() runs
  // once for all that comes in one go.
  void OnSessionChanged();
  // Gives the policy what every session is now, forgets the sessions it let
  // go, and tells the player when what shows changed.
  void Evaluate();
  // Whether the items to show differ from those the player was last told
  // of; remembers them.
  bool TakeVisibleChange();

  // Null once the window's strip is gone.
  raw_ptr<TabStripModel> model_;
  const base::RepeatingClosure on_changed_;

  mojo::Remote<media_session::mojom::AudioFocusManager> audio_focus_;
  mojo::Remote<media_session::mojom::MediaControllerManager>
      controller_manager_;
  mojo::Receiver<media_session::mojom::AudioFocusObserver> focus_receiver_{
      this};

  std::map<base::UnguessableToken, std::unique_ptr<Session>> sessions_;
  MediaSessionPolicy policy_;
  std::vector<base::UnguessableToken> visible_;
  // The items of `visible_` as the player was last told of them.
  std::vector<MediaItem> shown_items_;
  // Fires at the policy's next deadline.
  base::OneShotTimer deadline_timer_;
  // Evaluate() is posted.
  bool evaluate_pending_ = false;

  base::WeakPtrFactory<MediaSessionTracker> weak_factory_{this};
};

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_MEDIA_SESSIONS_H_
