// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_BROWSER_VIEW_PARTS_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_BROWSER_VIEW_PARTS_H_

#include "base/callback_list.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "base/time/time.h"
#include "ui/gfx/geometry/rect.h"

class BrowserAnimationController;
class BrowserView;
class PrefChangeRegistrar;

namespace gfx {
class Point;
}  // namespace gfx

namespace ui {
class Event;
}  // namespace ui

namespace zelium {

// What zelium adds to BrowserView: the state it keeps for a browser view, and
// the code that needs what BrowserView keeps to itself. BrowserView names
// this class its friend and owns one, and that is all zelium adds to
// browser_view.h. Some 200 files of the development build include that
// header, and a method or a member added to it rebuilt them all, five minutes
// and more. This header is included by browser_view.cc and
// browser_view_parts.cc alone.
//
// What the rest of zelium calls is declared in a header of its own, such as
// zen_mode_reveal.h, and defined in browser_view_parts.cc as a call of the
// method here. Chromium's files copy the declaration into their hooks header
// (see hooks/common_hooks.h), zelium's include that header.
class BrowserViewParts {
 public:
  // `hover_exit_grace_period` is how long BrowserView waits before it hides
  // chrome the pointer left.
  BrowserViewParts(BrowserView& browser_view,
                   base::TimeDelta hover_exit_grace_period);
  BrowserViewParts(const BrowserViewParts&) = delete;
  BrowserViewParts& operator=(const BrowserViewParts&) = delete;
  ~BrowserViewParts();

  // The parts of `browser_view`, which has them from its constructor's member
  // initializers to the end of its destructor's body, after its children are
  // gone.
  static BrowserViewParts& From(BrowserView& browser_view);
  static const BrowserViewParts& From(const BrowserView& browser_view);

  // Starts what watches the side panel and the prefs of the tab rows and of
  // unloaded tabs, and adds the sidebar's slide to the browser's animations
  // (sidebar_animations.h). Once, after the browser view has its side panel
  // and before it has a tab strip.
  void StartWatchers();

  // Has UpdateSidebarHidden() called when the prefs of sidebar_hide.h change,
  // or the layout's, and turns zen mode's pref into compact mode's, now and
  // whenever it is set. A profile's "Hide the top bar too" from before
  // kTopBarHidePref is moved into it first (MoveHideTopBarToTopBarHide()).
  // `registrar` is the browser view's and goes before these parts do.
  void WatchSidebarHiddenPref(PrefChangeRegistrar& registrar);

  // See zen_mode_reveal.h.
  void RevealZenModeSideChromeImmediately();
  void RefreshZenModeReveal();
  base::ScopedClosureRunner HoldSideChromeReveal();

  // Whether the sidebar is hidden, see sidebar_hide.h: what
  // UpdateSidebarHidden() last found. BrowserView then shows and hides the
  // strip as it does zen mode's unpinned sidebar, with the top chrome left
  // alone.
  bool sidebar_hidden() const { return sidebar_hidden_; }

  // Whether the top bar is hidden, see sidebar_hide.h: what
  // UpdateSidebarHidden() last found. BrowserView then shows and hides its
  // top chrome as in zen mode.
  bool top_bar_hidden() const { return top_bar_hidden_; }

  // Whether the sidebar or the top bar is hidden: BrowserView then watches
  // the pointer, the focus and its menus to bring them, as in zen mode.
  bool hides_chrome() const { return sidebar_hidden_ || top_bar_hidden_; }

  // Whether Helium's zen mode itself is on, which BrowserView keeps to
  // itself: IsZenModeEnabledForLayout() is also true for the hidden top bar.
  bool IsZenModeOn() const;

  // Looks again at whether the sidebar is hidden, and the top bar.
  // When that changed, what hides leaves at once, unless the pointer is on
  // it, or comes back. To be called when the prefs change and when zen mode,
  // fullscreen or the window's tab strip may have.
  void UpdateSidebarHidden();

  // See sidebar_hide.h.
  bool GetDockMotion(float& strip, float& page) const;
  bool GetCardMorph(gfx::Rect& card_bounds) const;
  bool IsDockSlidingOut() const;

  // Stops the sidebar's slide for good, without its end: BrowserView's
  // destructor, after which the end would ask the browser for its prefs.
  void StopDockSlide();

  // See browser_overlays.h.
  void RestackOverlays();

  // Finishes BrowserView::UpdateZenModeRevealFromCursor() for a pointer at
  // `cursor` when the strip holds the toolbar, where the strip comes first,
  // and outside zen mode, where the strip comes and goes, and the top chrome
  // when the top bar hides too. `at_top` is
  // whether the pointer is at the top chrome. Returns false, having done
  // nothing, when BrowserView's own result stands.
  bool RevealFromCursor(const gfx::Point& cursor,
                        bool in_side_trigger,
                        bool in_side_chrome,
                        bool leaving_through_side_gap,
                        bool at_top);

  // Adds what keeps chrome in sight whatever the pointer does, for
  // BrowserView::UpdateZenModeReveal(): the top chrome outside zen mode,
  // unless the top bar hides, and
  // the strip for a bubble of the toolbar in it, a drag of its edge, the
  // side panel that customizes the toolbar and a menu opened in it
  // (HoldSideChromeReveal()). Returns whether the toolbar is in the strip.
  bool AdjustReveal(bool& reveal_top, bool& reveal_side) const;

  // Whether the pointer left the window and is over none of its bubbles and
  // menus. Where it left is no place it is at. On Wayland a leave has no
  // place, so the last one known is at the window's edge, which shows the
  // strip. The screen is asked each time, as no event of this window tells
  // of a pointer that leaves a bubble.
  bool HasPointerLeftWindow() const;

  // Handles a mouse event of the window's monitor in zen mode and with a
  // hidden sidebar, and returns whether it did. A pointer that left is looked
  // for after the call: the window still has the pointer while the event is
  // dispatched (WaylandEventSource::OnPointerFocusChanged()).
  bool OnEvent(const ui::Event& event);

  // Looks again at what keeps the chrome in sight once the window's
  // activation has changed, in zen mode and with a hidden sidebar, and
  // returns whether it will. Not within the call: a bubble of this window
  // takes the activation before it is visible, so the chrome it is anchored
  // in would not find it and would leave under it.
  bool OnActivationChanged();

 private:
  // Whether the strip's edge of the window brings a hidden sidebar to a
  // pointer at `cursor`, a point of that edge in the browser view's
  // coordinates. Not with "expand on hover" off, and not from a bar across
  // the top of the window, whose own buttons are at that edge.
  bool DoesEdgeRevealHiddenSidebar(const gfx::Point& cursor) const;

  // Whether a bubble of the address field or of a toolbar button is open. A
  // strip with the toolbar in it stays in sight for it.
  bool HasOpenBubbleFromToolbar() const;

  // The top bar that hides with the sidebar slides over the page, see
  // top_bar_over_page.h: the top container has a layer and is above the page
  // and the floating sidebar, under the find bar, with the view that rounds
  // the page card's top under it. Otherwise it is where BrowserView put it.
  void PlaceTopContainer();

  // Compact mode is zelium's, and zen mode is never on
  // (HeliumLayoutStateController::IsZenModeEnabled()): zen mode's pref, from
  // a profile of before or from a sync, turns compact mode on and goes off.
  // See docs/frameless.md.
  void MoveZenModeToHiddenSidebar();
  // kHideTopBarPref set becomes kTopBarHidePref in compact mode, and the old
  // pref is cleared, see sidebar_hide.h.
  void MoveHideTopBarToTopBarHide();

  // Whether a docked sidebar that is hidden or put back slides out or in, as
  // a side panel does, rather than going or coming at once: the window is
  // built and in sight, animations are on, and the browser has its
  // animations.
  bool CanSlideSidebar() const;

  // The browser's animations, which have the sidebar's slide
  // (ZeliumSidebarAnimations::kSidebarDock); null without a browser.
  BrowserAnimationController* GetAnimations() const;

  // Whether the sidebar's slide is under way or not yet over: it moves, or
  // its values are not those of a docked sidebar, as when it has slid out
  // and is not hidden yet.
  bool IsDockSliding() const;
  // Whether the sidebar has slid all the way out of the window and is not
  // hidden yet.
  bool HasDockSlidOut() const;
  // Starts the slide out of the window, or into it, from where the sidebar
  // is.
  void StartDockSlide(bool show);
  // Ends the slide at once: its values go, which leaves the sidebar docked
  // until it is hidden, and so does the card it came from and a hide that
  // was to come at its end.
  void ClearDockSlide();
  // For ZeliumSidebarAnimations::kSidebarDock: lays the window out again.
  // At the end of a motion (`ended`) it hides the sidebar that has slid out
  // (`out`, the end of kHide), or forgets the card that one which has slid
  // in came from.
  void OnDockSlide(bool ended, bool out);

  // The column the docked sidebar had at the window's edge, in the browser
  // view's coordinates and with the leeway BrowserView keeps around chrome
  // under the pointer.
  gfx::Rect GetDockedStripArea() const;
  // Sends the strip of a sidebar that was docked and is now hidden out of
  // sight, see `suppress_side_reveal_`. A card it came from goes back to how
  // far it was out, and the pointer decides from there.
  void HideStripAfterDocked(float card_reveal);

  const raw_ref<BrowserView> browser_view_;
  const base::TimeDelta hover_exit_grace_period_;
  // Whether the pointer left the window and has not moved in it since.
  bool pointer_left_window_ = false;
  bool sidebar_hidden_ = false;
  bool top_bar_hidden_ = false;
  // Whether the window drew its vertical strip when UpdateSidebarHidden()
  // last looked. A strip that was not drawn, as in a page's fullscreen, is
  // hidden at once when it comes back: it has no docked sidebar to slide out.
  bool strip_drawn_ = false;
  // How far the card of the hidden sidebar was out when it was put back, and
  // where it was; 0 for a sidebar that slid in from out of sight. While it
  // is more, the docking sidebar goes from the card's place, corners and
  // shadow to its own (GetSidebarCardMorph()). Kept while the slide lasts,
  // also when it turns round, so that a sidebar hidden again goes back to
  // the card.
  float dock_card_reveal_ = 0.0f;
  gfx::Rect dock_card_bounds_;
  // Whether a pointer that was on the sidebar, or at its edge of the window,
  // when the sidebar was hidden has yet to leave `suppress_side_reveal_area_`.
  // Until it does it doesn't bring the hidden sidebar back: the button that
  // hides it is in the sidebar, and the card would come right back out under
  // the pointer that pressed it.
  bool suppress_side_reveal_ = false;
  gfx::Rect suppress_side_reveal_area_;
  // How many HoldSideChromeReveal() keep the strip in sight, see
  // AdjustReveal().
  int side_reveal_holds_ = 0;
  base::CallbackListSubscription dock_slide_subscription_;
  // For the end of a slide out, which hides the sidebar after the animation's
  // own end.
  base::WeakPtrFactory<BrowserViewParts> dock_slide_factory_{this};
};

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_BROWSER_VIEW_PARTS_H_
