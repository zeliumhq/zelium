# Media player

Patch `media-player`, code in `chrome/browser/ui/views/frame/zelium/`: `media_player.{h,cc}` (the
cards), `media_sessions.{h,cc}` (the tracker), `media_session_policy.{h,cc}` (which sessions show,
tested in `media_session_policy_unittest.cc`) and `media_player_icons.{h,cc}` (the transport
glyphs). The pref is in `chrome/browser/ui/tabs/zelium/media_player_prefs.h`. The mock is
`design/media-player.html`.

Zen's media controls at the bottom of the sidebar, since 2026-12-21. While a tab of the window that
is not in sight plays audio or video, a card above the sidebar's foot shows what plays, with a
play/pause button, and a click on the card goes to the tab. Under the pointer the card grows over
the tabs into a small player. Chromium's own answer, the global media controls, is a toolbar
button with a bubble; the compact layout has no toolbar across the top, and a bubble is two
clicks away where Zen's card is none.

## What shows

`MediaSessionPolicy` decides which sessions have a card, and in which order. It is a pure class:
it gets the facts of each session and the time, and says what shows; it keeps no timer of its own
and says when its answer changes next (`GetNextDeadline()`), so the rules are tested without a
browser.

A session shows while all of this holds:

- It can be shown at all (`IsEligible()`): the page lets the user control it (`is_controllable`),
  it has a title (the page's metadata or the tab's title), its tab is not presented to another
  screen (the cast dialog has its own controls), and it is not a call: a session that tracks a
  microphone or a camera has nothing to play, pause or skip.
- Its tab is not in sight, nor fullscreen, and its video is not in a picture-in-picture window:
  the page or that window shows it already. A tab is in sight when it is the active one, or the
  other side of the active tab's split view (`IsTabInSight()`); a split view that is made, changed
  or undone counts at once (`OnSplitTabChanged()`). A tab that comes into sight hides the card at
  once; one that goes out of sight shows it 500 ms later (`kSwitchAwayDelay`), so a quick look at
  another tab and back does not flash it.
- It has played for 1 s without a stop once (`kShortPingDelay`), with audio focus: a notification
  sound or an autoplaying preview that stops sooner never shows.
- It was not dismissed since it last started to play.

A paused session keeps its card. A session that loses audio focus, as a page does between two
tracks or around an ad, keeps its card as it was for 2.5 s (`kFocusLossHold`) and goes on where it
was if it gains focus again in that time; else it ends. What it plays without focus does not count
toward the 1 s. A tab that goes to another page while its session has no focus ends the card at
once (`PrimaryPageChanged()`): its media went with the old page.

### A muted tab

Chromium takes the audio focus of a muted tab's media away, and with it the session's control, so
that a silent tab does not pause or duck the others
(`MediaSessionController::IsMediaSessionNeeded()`); the session also says it can no longer be
controlled. The media plays on without sound, which the tab's muted speaker shows, and Chromium
gives the focus back once the tab is unmuted. Left to that, the mute button would take away the
card that has the unmute button.

A session that qualified before keeps its card held for as long as its tab stays muted and either
is audible, its media still playing (`RecentlyAudibleHelper`, what the tab's speaker icon shows),
or was paused when it lost focus (`IsKeptWhileMuted()`). Once the tab is unmuted, or falls silent
for longer than the speaker icon waits, the 2.5 s hold starts; unmuted, the session gains focus
again within it and goes on. A session that never played with sound for 1 s never shows, muted
or not.

The card shows the session as it was when the tab was muted, which the tracker takes as the tab is
muted, before Chromium's messages about it arrive: the mute button shows it muted and unmutes, the
close button and a click on the card work, and play/pause, previous, next, the bar and
picture-in-picture are dimmed (`MediaItem::controllable`), as Chromium passes the session no
commands while its tab is muted. A muted tab whose video is in picture-in-picture keeps its focus,
and its card is the live one.

Sessions that play come first, then the others, each group from the one that started or stopped
playing last. At most three show (`kMaxVisible`).

## The tracker

`MediaSessionTracker` is one per normal window, owned by the player, and exists only while the
setting is on. It follows the audio focus of the window's profile (an incognito window's own):
`content::MediaSession::GetSourceId()` gives the profile's source, and the `AudioFocusManager` of
`content::GetMediaSessionService()` lists the requests of that source
(`GetSourceFocusRequests()`) and tells of changes (`AddSourceObserver()`). A request belongs to the
window when `content::MediaSession::GetWebContentsFromRequestId()` gives a tab of the window's
strip. For each session with focus whose tab is in the window it keeps a `MediaController` from
the `MediaControllerManager`, which gives the session's info, metadata, actions, position and
artwork (`ObserveImages(kArtwork, 48, 128)`). The sessions of other windows' tabs are only known:
a tab dragged into the window gets its controller then, and one that leaves loses it, with what
it told, so a window neither hears of nor decodes artwork for another window's media.

- The title is the metadata's, else the tab's. The line under it is the artist, else the
  metadata's source title, else the tab's host.
- Without artwork the card shows the tab's favicon on a tile.
- Play/pause calls `Suspend()` or `Resume()`; previous and next call `PreviousTrack()` and
  `NextTrack()` and show only when the page handles them.
- A seek calls `SeekTo()` alone. Chromium's scrubber pauses, seeks and resumes; here a paused track
  stays paused, and its card stands where the seek went. A track that plays runs on from there at
  the page's last rate until the page reports anew, so a page that reports nothing after a seek is
  not shown back where it was. A seek is taken within the track's length: one made on the bar of
  a track as a shorter one comes in stops at the new one's end.
- While a session is paused its time stands still (`MediaPositionKeeper`): the position as it is
  when it pauses, or as the page reports it while paused, without its rate. A page may report a
  paused track at a rate of 1, whose time `MediaPosition::GetPosition()` would run on to its end.
  Played again, the time runs on from there at the page's last rate until the page reports anew.
- Mute mutes the tab, as the speaker in the tab's row does, which then shows it.
- Picture-in-picture shows only when the page handles `kEnterPictureInPicture` or
  `kExitPictureInPicture`.
- The close button pauses the session and hides its card until it plays again.
- A click on the card activates the tab, which shows its workspace (`docs/workspaces.md`).
- Changes that come in one go are evaluated once (a posted `Evaluate()`). Between changes only a
  timer for the policy's next deadline runs.
- The player is told only when what it shows changed: which sessions show, in which order, or a
  field of their cards (`IsSameForPlayer()`). Changes to sessions it doesn't show lay out no
  window's strip.

## The cards

At rest the front card is 56 DIP (`kMediaCardHeight` in `sidebar_metrics.h`), lies 8 DIP below
the tabs (`kMediaPlayerGap`) and 4 DIP above the foot (`kMediaPlayerFootGap`), which has
`kBarVerticalPadding` of its own above its buttons. Its content keeps 12 DIP from its sides and
10 DIP from its top and bottom:

- 36 DIP artwork, cropped to a square from its middle, its corners concentric with the card's
  (the smallest squircle, 6 DIP, at least), with a hairline inside its edge in the text's colour
  at 9%, so that a dark cover keeps its edge on a dark card and a light one on a light card;
- 10 DIP after it the title, 13 px semibold on a 17 DIP line, and 1 DIP under it the artist,
  12 px regular on a 15 DIP line at 62% of the title's colour. Both sizes are the label font's
  (`views::TypographyProvider`), as the tab rows' titles are. The two lines are one 33 DIP lockup,
  centered on the artwork; a title without an artist is centered alone. Each line is placed by
  its box, whatever height the font gives the label (`PlaceLine()`);
- a 32 DIP play/pause button alone at its end, level with the artwork's middle, on a round plate
  of the text's colour at 7%, 13% under the pointer and 19% pressed, which ends on the padding: the
  card's main control. Previous and next show only in the grown card, so the title keeps the room
  up to 8 DIP before play/pause (34 DIP in the narrowest strip's card of 144 DIP, 134 DIP in the
  default strip's of 244 DIP).

The card is the active tab's fill (`PaintSidebarCard()` with `SidebarRowState::kActive`), with a
radius 2 DIP larger than a tab row's. A strip narrower than 120 DIP shows no card.

A second and a third session show behind it as slivers 6 and 12 DIP above it, 96% and 92% as
wide, at 72% and 45% opacity. The room the player takes below the tabs is 56 + 6 for each sliver,
plus both gaps, and it changes on the strip's spring (`PrepareStripSpring()`, `SpringProgress()`)
as sessions come and go: the tabs move up and down with it, the front card drops in from below the
foot and the slivers rise out from behind it. A sliver whose session goes sinks back behind the
front card with the room, and goes once the spring settles. A spring sent elsewhere goes on from
where it is, so a card that goes while it comes in sinks from where it got to.

### Under the pointer

After 120 ms on a card the cards grow upward over the tabs, without moving them, on the same spring;
160 ms after the pointer leaves them they shrink back. A control with the keyboard focus keeps them
grown, and so does a drag on the bar.

The pointer on play/pause of the card at rest does not grow it (`WantsExpanded()`): growing would
take the button from under the pointer, so a click there always plays or pauses. The pointer that
moves from it onto the artwork, the text, the rest of the card or a sliver starts the 120 ms as
anywhere else on the cards; once grown, play/pause keeps the card grown like the rest of it.

The grown front card is 134 DIP, in three rows from its top:

- The header, 10 to 46 DIP: the artwork and the text as at rest, the text now up to 6 DIP before a
  24 DIP close button at its end, level with the artwork's middle, its glyph ending on the padding
  in a column with the rows' close glyphs above it, at 58% until the pointer is on it. A click on
  the header, 51 DIP from the card's top, goes to the tab and has the "Back to tab" tooltip; a click
  between the buttons below it does nothing. Each button has the tooltip of its name.
- The bar, 58 to 86 DIP: across the card's inner width, flush with the artwork and close, 4 DIP
  high in a 12 DIP band that takes the presses that seek, the text's colour at 14% with what has
  played in the text's colour. With the pointer on the band, while dragged or with the focus a
  10 DIP knob shows where playback is. 3 DIP under the band the time played sits under the bar's
  start and the length under its end, 11 px medium on a 13 DIP line at 58%, in tabular figures
  (m:ss, h:mm:ss from an hour). Presses on the times seek nothing.
- The transport row, 92 to 124 DIP, 10 DIP above the card's bottom (`LayOutTransportRow()`): mute
  at its start and picture-in-picture at its end, 28 DIP, their glyphs on the padding, at 68% until
  the pointer is on them or they are on (a muted tab, a video in picture-in-picture); between them
  28 DIP previous, play/pause and next, 6 DIP apart, in the middle of the card. Previous and next
  show where the page has them, picture-in-picture where the page allows it.

A session with no length, or the length of a live stream (`base::TimeDelta::Max()` or 900000 s and
more), has no bar and no times, and its card is 96 DIP: the transport row 8 DIP under the header,
54 to 86 DIP.

Previous, play/pause and next are always in that one row, together, at every width the strip gives
a card. Picture-in-picture shows only where they sit in the middle clear of mute and of it by 4 DIP;
where they don't, it goes first, and the three move from the middle only as far as clears mute by
4 DIP, the last of them on the padding at most, 6 DIP apart or closer, down to 2 DIP, where they
must. The card is the strip's width less 14 to 16 DIP. Mute, previous, play/pause, next and
picture-in-picture all show from a card of 176 DIP; previous or next alone with picture-in-picture
from 142 DIP:

- 144 DIP, at the narrowest strip of 160 DIP: mute at 6, previous at 38, play/pause at 72 and next
  at 110, 6 DIP apart across the card's inner width, no picture-in-picture; close at 113, the text
  58 to 107.
- 176 DIP: mute at 6, previous at 38, play/pause at 72, next at 110 and picture-in-picture at 142.
- 244 DIP, at the default strip of 260 DIP: mute at 6, previous at 72, play/pause at 106, next at
  144, picture-in-picture at 210; close at 213, the text 58 to 207.

A card narrower than 144 DIP, which the strip gives none, brings the three closer before it drops
previous, then next.

How the front card grows:

- Upward from its bottom edge. The header stays at its top and rises with it; the transport row
  and the bar are placed from its bottom, where they are in the grown card.
- Play/pause slides from the end of the card at rest to its place in the middle of the transport
  row, and the title gives up the room close takes, by 85% of the growth (`kFrontDetailsFrom`).
  Only then, once the header clears the bar (or the transport row of a card without one), do
  close, the bar, mute, previous, next and picture-in-picture show, so nothing ever shows over
  another thing. Shrinking, they go at 85% and play/pause slides back.
- The transport row comes where the card at rest was, under a pointer that may stay where it was
  when the card began to grow. While it stands there the card is held (`IsPointerHeld()`): it
  takes the pointer's events, shows no control as under the pointer, has the "Back to tab"
  tooltip and goes to the tab on a click, as it did at rest, so a click meant for the card never
  pauses, skips or mutes. The first move of the pointer lets go, and the controls take their
  clicks. The keyboard focus, a pointer on a sliver, or one that comes back onto controls still
  shown while the card shrinks holds nothing.

And around it:

- While the cards are grown, have the focus, or a seek is dragged, they keep the order they show
  in: a card paused under the pointer stays where it is, a session that goes leaves its place and
  one new to them comes in at the back. Back at rest, they take the tracker's order again.
- A drag on the bar belongs to the session it started on: if the front card's session changes
  under it, the drag ends without a seek.
- The slivers fan out above the front card as 40 DIP rows 5 DIP apart, each with 24 DIP artwork
  on the front card's 12 DIP padding (with the same hairline), the title 10 DIP after it, 13 px
  medium on a 17 DIP line, and 26 DIP play/pause and close buttons at 72% and 55% until the
  pointer is on them. The rows' artwork and close glyphs line up with the front card's. A row's
  controls show once it is clear of the front card, which it comes out from behind.
- The time moves on every 250 ms while a track plays, from `MediaPosition::GetPosition()`. A seek
  shows where it went at once, and the tracker's position goes on from there.
- In a right-to-left window the card is mirrored: the artwork at the header's right, close at its
  left, the text aligned right, play/pause at the left of the card at rest, mute at the transport
  row's right and picture-in-picture at its left. The bar and its times, and previous, play/pause
  and next, run left to right, as media controls do; where the three leave the middle, they move
  away from mute, to the left.

## Layout

The player is a child of the strip's region, as the workspaces' foot is, added after the content
area so its cards lie over the tabs, and before the foot, so the focus goes from the tabs to the
player to the foot. `LayOutStripAroundToolbar()` puts it in both of its branches, with the toolbar
at the top of the sidebar and without, with `PlaceSidebarMediaPlayer()`: at the bottom of the room
left above the foot, as wide as the tabs, and as high as the tallest grown card with its rows and
the gap to the foot (228 DIP, less when the strip is shorter). The tabs get the room above the
player's reserved height only, so they never move as the cards grow.
`GetSidebarFootReservedHeight()` counts the player, and so does
`WorkspaceStrip::GetViewportHeight()`, which ends the tabs' scrolling above it.

- The view's bounds are much larger than its cards, so a `ViewTargeterDelegate` gives it events
  only over the cards, and only where they show within its bounds: the tabs under the empty part
  take their clicks and drags, the window's caption test sees through it, and the foot keeps the
  events below the player, where a card that comes in is clipped.
- It has its own layer, not opaque, clipped to its bounds (`SetClipLayerToVisibleBounds()`,
  set again when it is shown).
- `Layout()` only places the cards. Visibility, focus, accessibility and the blur under the cards
  change on the updates that cause them, never in a layout pass.

## Glass

On a solid sidebar the cards are opaque. Over glass a card at rest is the translucent wash of the
tab rows. While the cards lie over the tabs the player's layer blurs what is under them
(`ApplyFrostedGlassToLayer()` with the cards' shapes) with the glass made dense
(`MakeGlassDense()`), and the cards paint the frosted surface under the wash, faded in with the
growth, so the tabs do not show through. The shapes are set by `UpdateBackdrop()` as the glass,
the growth, the room below the tabs, the cards that show or the player's bounds change, from the
bounds `Layout()` gives the cards for the same values, so the blur is where the cards are in each
frame.

## Accessibility and the keyboard

The player is a group named "Media Controls" (Chromium's string). The front card is a button that
goes to its tab, with the title as its name and the artist as its description. In it the focus goes
from the card, which grows with the focus in it, through its controls top to bottom: close, the
bar, then mute, previous, play/pause, next and picture-in-picture.
The bar is a slider that takes the focus only while the track can seek: the arrow keys move
playback 5 s, and the slider's increment and decrement actions do the same. The buttons' names and
tooltips are Chromium's media notification strings, so they come translated.

## Setting

"Media player" in the Sidebar group of the layout settings, on by default: the boolean pref
`zelium.media_player` (`kMediaPlayerPref`). Turned off, the player drops its tracker and takes no
room.

## Verified

- The policy's rules and the position: 51 unit tests in `unit_tests`, 41 of
  `MediaSessionPolicyTest.*` (muted tabs, split views, focus and qualification among them) and 10
  of `MediaPositionKeeperTest.*` (seeks while playing and seeks past either end among them),
  passing on 2026-12-21.
- The patch series applies without fuzz, and every new file compiles against Chromium 159 with the
  browser's flags and plugins; `gn check` reports nothing for the new files. `media_player.cc`
  compiles so, without warnings, with the three-row card of 2026-12-21 (56 DIP at rest, 134 and
  96 DIP grown), and so do the files that include `media_player.h`.
- Against Helium 0.23.4.1 (Chromium 159.0.8154.112) on 2026-12-21: the whole series applies
  without fuzz; `media_player.cc`, `media_player_icons.cc`, `media_sessions.cc`,
  `media_session_policy.cc`, `sidebar_toolbar_layout.cc`, `vertical_tab_strip_region_view.cc` and
  `workspace_strip.cc` compile without warnings with the browser's flags and plugins; the unit
  tests pass, also built with DCHECKs on, which a `MediaPosition` out of the track's range fails.
- The transport row's arithmetic (`LayOutTransportRow()`), checked for every card width from 104
  to 399 DIP, in both directions, with each combination of previous, next and picture-in-picture:
  no two buttons are closer than 2 DIP, mute and picture-in-picture are 4 DIP or more from the
  others, every glyph and play/pause's plate keep the card's 12 DIP padding, previous, play/pause
  and next are in that order, the three sit in the middle with picture-in-picture, the
  right-to-left row is the mirror image of the left-to-right one from 144 DIP, and every track
  button the page has shows from 144 DIP, the narrowest strip's card.
- The mock's hover rules, driven with mouse events in a headless browser on 2026-12-21: the
  pointer on play/pause at rest leaves the card at rest; resting on the title grows it and holds
  it, with play/pause under the pointer at 244 DIP, and a click there then leaves playback alone;
  a 1 DIP move lets go, and mute then takes its click.
- Verified under sway at 1440×900, scale 1, on 2026-12-21, with the three-row card (56 DIP at
  rest, 134 DIP grown, single bottom transport row, 40 DIP back rows):
  - resting card and hover expansion upward over tabs without reflow, in dark and light themes at
    260 DIP and 160 DIP strip widths (with mute, previous, play/pause and next together on one
    bottom row at both widths), and under `--force-ui-direction=rtl` (mirrored header/artwork
    with left-to-right progress bar and transport cluster);
  - hovering directly on play/pause at rest keeps the card collapsed, sliding off play/pause onto
    the title expands the card, and moving off the held pointer position immediately hands hover
    and tooltips to the scrubber and transport buttons;
  - 3-session stack slivers at rest and fanned-out 40 DIP rows on hover with aligned artwork and
    close-button edges.
- Verified under sway at 1440×900, scale 1, on 2026-12-21 (earlier geometry):
  - `toolbar_on_top` off and on, right-aligned sidebar, and the "Media player" switch in the
    Sidebar group of Appearance settings;
  - paused order stays pinned while hovered and re-sorts to playing-first after collapse;
  - scrubbing while paused seeks without resuming and keeps the timestamp frozen;
  - muting a playing tab keeps its card visible (past the focus-loss hold) with dimmed transport
    controls, and unmuting restores active playback controls while staying synced with the tab's
    speaker indicator.

## Not verified

- Floating CSD shadows under a nested KWin session, frosted glass backdrop blur over live tabs,
  and split-view tab hiding in a running browser (split-view policy is covered by unit tests).
- A tab with media dragged from one window to another in a running browser: its controller
  moving to the window that has the tab.
