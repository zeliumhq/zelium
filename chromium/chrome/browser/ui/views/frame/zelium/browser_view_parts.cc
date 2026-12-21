// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/frame/zelium/browser_view_parts.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "base/check_op.h"
#include "base/containers/adapters.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/memory/weak_ptr.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/animation/browser_animation_controller.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/vertical_tab_strip_state_controller.h"
#include "chrome/browser/ui/toasts/toast_view.h"
#include "chrome/browser/ui/views/frame/browser_frame_view.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/multi_contents_view.h"
#include "chrome/browser/ui/views/frame/top_container_view.h"
#include "chrome/browser/ui/views/frame/vertical_tab_strip_region_view.h"
#include "chrome/browser/ui/views/frame/zelium/browser_overlays.h"
#include "chrome/browser/ui/views/frame/zelium/corner_style.h"
#include "chrome/browser/ui/views/frame/zelium/glass_material.h"
#include "chrome/browser/ui/views/frame/zelium/powerbar.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_animations.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_hide.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_toolbar.h"
#include "chrome/browser/ui/views/frame/zelium/tab_rows.h"
#include "chrome/browser/ui/views/frame/zelium/toolbar_customization.h"
#include "chrome/browser/ui/views/frame/zelium/toolbar_place.h"
#include "chrome/browser/ui/views/frame/zelium/top_bar_over_page.h"
#include "chrome/browser/ui/views/frame/zelium/unloaded_tabs.h"
#include "chrome/browser/ui/views/frame/zelium/window_controls.h"
#include "chrome/browser/ui/views/frame/zelium/window_glass.h"
#include "chrome/browser/ui/views/frame/zelium/zen_mode_reveal.h"
#include "chrome/browser/ui/views/helium/zen_mode_controller.h"
#include "chrome/browser/ui/views/location_bar/location_bar_view.h"
#include "chrome/browser/ui/views/tabs/organizer/organizer_tray_view.h"
#include "chrome/browser/ui/views/toolbar/toolbar_view.h"
#include "chrome/common/pref_names.h"
#include "components/prefs/pref_change_registrar.h"
#include "components/prefs/pref_service.h"
#include "ui/base/class_property.h"
#include "ui/compositor/layer.h"
#include "ui/display/screen.h"
#include "ui/events/event.h"
#include "ui/events/types/event_type.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/vector2d.h"
#include "ui/gfx/native_ui_types.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/view.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_delegate.h"

#if defined(USE_AURA)
#include "ui/aura/window.h"
#endif

DEFINE_UI_CLASS_PROPERTY_TYPE(zelium::BrowserOverlayRole)

namespace zelium {

namespace {

DEFINE_UI_CLASS_PROPERTY_KEY(BrowserOverlayRole,
                             kBrowserOverlayRoleKey,
                             BrowserOverlayRole::kNone)

// The leeway zen mode keeps around chrome under the pointer
// (kChromeHoverLeeway in zen_mode_controller.cc).
constexpr int kDockedStripLeeway = 8;

// How far from the window's edge the pointer brings chrome, and how long
// chrome the pointer left stays (kRevealTriggerThickness and
// kHoverExitGracePeriod in zen_mode_controller.cc).
constexpr int kRevealTriggerThickness = 6;
constexpr base::TimeDelta kHoverExitGracePeriod = base::Milliseconds(150);

// The children of `parent` that have `role`, in their order.
std::vector<views::View*> GetOverlays(views::View& parent,
                                      BrowserOverlayRole role) {
  std::vector<views::View*> overlays;
  for (views::View* const child : parent.children()) {
    if (GetBrowserOverlayRole(*child) == role) {
      overlays.push_back(child);
    }
  }
  return overlays;
}

// `child` of `parent`, or null when it is not one.
views::View* AsChildOf(views::View& parent, views::View* child) {
  return child && child->parent() == &parent ? child : nullptr;
}

size_t IndexOf(const views::View& parent, const views::View* child) {
  return parent.GetIndexOf(child).value();
}

// Puts `child` right under `anchor`, both children of `parent`; layers stack
// in the order of the children (View::ReorderLayers()). Does nothing when it
// is there already, as ReorderChildView() lays the parent out again.
void PlaceRightBelow(views::View& parent,
                     views::View* child,
                     const views::View* anchor) {
  const size_t index = IndexOf(parent, child);
  const size_t anchor_index = IndexOf(parent, anchor);
  if (index + 1 == anchor_index) {
    return;
  }
  parent.ReorderChildView(
      child, index < anchor_index ? anchor_index - 1 : anchor_index);
}

// Puts `child` right above `anchor`, as PlaceRightBelow().
void PlaceRightAbove(views::View& parent,
                     views::View* child,
                     const views::View* anchor) {
  const size_t index = IndexOf(parent, child);
  const size_t anchor_index = IndexOf(parent, anchor);
  if (index == anchor_index + 1) {
    return;
  }
  parent.ReorderChildView(
      child, index < anchor_index ? anchor_index : anchor_index + 1);
}

// Whether `widget` is an open bubble anchored in `anchor_root`, a toast
// aside. The same test as BrowserView's for the top container.
bool IsOpenBubbleAnchoredIn(views::Widget* widget,
                            const views::View* anchor_root) {
  if (!widget || widget->IsClosed() || !widget->IsVisible()) {
    return false;
  }
  views::WidgetDelegate* const widget_delegate = widget->widget_delegate();
  views::BubbleDialogDelegate* const bubble_delegate =
      widget_delegate ? widget_delegate->AsBubbleDialogDelegate() : nullptr;
  if (!bubble_delegate) {
    return false;
  }
  views::View* const contents_view = bubble_delegate->GetContentsView();
  if (contents_view &&
      contents_view->GetProperty(views::kElementIdentifierKey) ==
          toasts::ToastView::kToastViewId) {
    return false;
  }
  views::View* const anchor_view = bubble_delegate->GetAnchorView();
  return anchor_view && anchor_root->Contains(anchor_view);
}

}  // namespace

BrowserViewParts::BrowserViewParts(BrowserView& browser_view)
    : browser_view_(browser_view) {}

BrowserViewParts::~BrowserViewParts() = default;

// static
BrowserViewParts& BrowserViewParts::From(BrowserView& browser_view) {
  return *browser_view.zelium_;
}

// static
const BrowserViewParts& BrowserViewParts::From(
    const BrowserView& browser_view) {
  return *browser_view.zelium_;
}

bool BrowserViewParts::IsZenModeOn() const {
  return browser_view_->zen_mode_.enabled_;
}

void BrowserViewParts::StartWatchers() {
  WatchToolbarCustomization(*browser_view_);
  WatchUnloadedTabDimming(*browser_view_);
  WatchTabRowStyle(*browser_view_);
  WatchCornerStyle(*browser_view_);
  WatchGlassMaterial(*browser_view_);
  // The sidebar's slide is one of the browser's animations, as the side
  // panel's is, and runs at the compositor's rate. The provider is the
  // browser's and is added once.
  BrowserAnimationController* const animations = GetAnimations();
  if (!animations) {
    return;
  }
  if (!animations->GetAnimationProvider<ZeliumSidebarAnimations>()) {
    animations->AddAnimationProvider(
        std::make_unique<ZeliumSidebarAnimations>());
  }
  dock_slide_subscription_ = animations->Subscribe(
      ZeliumSidebarAnimations::kSidebarDock,
      base::BindRepeating(
          [](BrowserViewParts* parts,
             const BrowserAnimationController* controller,
             BrowserAnimationUpdate update) {
            const bool ended = update == BrowserAnimationUpdate::kEnded;
            // The motion is still the group's while its end is told.
            parts->OnDockSlide(
                ended, ended && controller->GetCurrentMotion(
                                    ZeliumSidebarAnimations::kSidebarDock) ==
                                    ZeliumSidebarAnimations::kHide);
          },
          // The subscription goes with these parts.
          base::Unretained(this)));
}

void BrowserViewParts::WatchSidebarHiddenPref(PrefChangeRegistrar& registrar) {
  // Before UpdateSidebarHidden() looks at the prefs.
  MoveHideTopBarToTopBarHide();
  // The toolbar on top is a bar to hide too.
  for (const char* const pref : {kSidebarHiddenPref, kSidebarHidePref,
                                 kTopBarHidePref, kToolbarOnTopPref}) {
    registrar.Add(pref,
                  base::BindRepeating(&BrowserViewParts::UpdateSidebarHidden,
                                      base::Unretained(this)));
  }
  registrar.Add(
      prefs::kHeliumZenMode,
      base::BindRepeating(&BrowserViewParts::MoveZenModeToHiddenSidebar,
                          base::Unretained(this)));
  MoveZenModeToHiddenSidebar();
}

void BrowserViewParts::MoveZenModeToHiddenSidebar() {
  PrefService* const pref_service = browser_view_->GetProfile()->GetPrefs();
  // A policy that sets it would have every new window hide the sidebar.
  if (!pref_service->GetBoolean(prefs::kHeliumZenMode) ||
      !pref_service->IsUserModifiablePreference(prefs::kHeliumZenMode)) {
    return;
  }
  pref_service->SetBoolean(kSidebarHiddenPref, true);
  pref_service->SetBoolean(prefs::kHeliumZenMode, false);
}

void BrowserViewParts::MoveHideTopBarToTopBarHide() {
  PrefService* const pref_service = browser_view_->GetProfile()->GetPrefs();
  if (!pref_service->HasPrefPath(kHideTopBarPref)) {
    return;
  }
  // A choice made since wins over the old pref.
  if (pref_service->GetBoolean(kHideTopBarPref) &&
      !pref_service->HasPrefPath(kTopBarHidePref)) {
    pref_service->SetInteger(kTopBarHidePref,
                             static_cast<int>(HideMode::kInCompactMode));
  }
  pref_service->ClearPref(kHideTopBarPref);
}

// What ZenModeController::RevealTopChromeImmediately() is to a toolbar on
// top. Something is about to be shown at the toolbar in the strip, which a
// hidden strip can't anchor.
void BrowserViewParts::RevealZenModeSideChromeImmediately() {
  BrowserView& view = *browser_view_;
  ZenModeController& zen = view.zen_mode_;
  if ((!zen.enabled_ && !hides_chrome()) || zen.reveal_paused_ ||
      !view.ShouldDrawVerticalTabStrip()) {
    return;
  }
  // Layout() would do nothing in these, and an anchor is asked for at any
  // time.
  if (!view.initialized_ || view.suppress_layout_for_teardown_ ||
      view.in_process_fullscreen_ || !view.GetWidget() ||
      view.GetWidget()->IsClosed()) {
    return;
  }
  // The toolbar on top hides with the top bar: it comes as the strip does,
  // and leaves as the strip does.
  if (!IsToolbarInSidebar(view.toolbar_.get())) {
    if (!top_bar_hidden_ || (zen.top_chrome_animation_.IsShowing() &&
                             !zen.top_chrome_animation_.is_animating())) {
      return;
    }
    // RevealTopChromeImmediately(), which is for zen mode alone.
    zen.top_chrome_animation_.Reset(1);
    zen.UpdateTopChromeLayout();
    view.DeprecatedLayoutImmediately();
    zen.cursor_exit_timer_.Start(
        FROM_HERE, kHoverExitGracePeriod,
        base::BindOnce(&ZenModeController::UpdateRevealFromCursor,
                       base::Unretained(&zen)));
    return;
  }
  // A docked strip is in sight already.
  if (!zen.enabled_ && !sidebar_hidden_) {
    return;
  }
  if (zen.side_chrome_animation_.IsShowing() &&
      !zen.side_chrome_animation_.is_animating()) {
    return;
  }
  // Asked for: the pointer that hid the sidebar no longer keeps it out.
  suppress_side_reveal_ = false;
  zen.side_chrome_animation_.Reset(1);
  if (view.toolbar_) {
    view.toolbar_->AbortToolbarContainerAnimationsForZenReveal();
  }
  view.InvalidateLayout();
  view.DeprecatedLayoutImmediately();
  // Whatever it was for keeps the strip from here on, see AdjustReveal(). If
  // nothing came, the strip leaves again, unless the pointer is on it: the
  // timer looks at the pointer, which starts the usual collapse.
  zen.cursor_exit_timer_.Start(
      FROM_HERE, kHoverExitGracePeriod,
      base::BindOnce(&ZenModeController::UpdateRevealFromCursor,
                     base::Unretained(&zen)));
}

void BrowserViewParts::PlaceTopContainer() {
  BrowserView& view = *browser_view_;
  views::View* const top_container = view.top_container_;
  // Immersive mode, which Linux has not, keeps it elsewhere.
  if (!top_container || top_container->parent() != &view) {
    return;
  }
  if (top_bar_hidden_) {
    if (!top_container->layer()) {
      top_container->SetPaintToLayer();
      top_container->layer()->SetFillsBoundsOpaquely(false);
    }
    // Out of sight it is above the window's top edge, where the frame's
    // shadow band of a window with client-side decorations is: its layer
    // shows nothing beyond the browser view, as the floating sidebar's.
    top_container->SetClipLayerToVisibleBounds(true);
  } else {
    top_container->SetClipLayerToVisibleBounds(false);
    // Only immersive mode gave it one, and the top container is elsewhere
    // then.
    top_container->DestroyLayer();
  }
  // The bar frosts the page under it in a window of glass (window_glass.h).
  UpdateTopBarGlass(*top_container, top_bar_hidden_);
  // Over the page and the floating sidebar, under the find bar; otherwise
  // where BrowserView put it. See browser_overlays.h.
  RestackOverlays();
  view.InvalidateLayout();
}

void BrowserViewParts::RestackOverlays() {
  BrowserView& view = *browser_view_;
  views::View* const strip =
      AsChildOf(view, view.vertical_tab_strip_region_view_);
  views::View* const find_bar = AsChildOf(view, view.find_bar_host_view_);
  views::View* const top = AsChildOf(view, view.top_container_);
  const bool top_over_page = top && top_bar_hidden_;
  const std::vector<views::View*> controls_over_page =
      GetOverlays(view, BrowserOverlayRole::kWindowControlsOverPage);
  const std::vector<views::View*> controls_in_strip =
      GetOverlays(view, BrowserOverlayRole::kWindowControlsInStrip);
  const std::vector<views::View*> powerbars =
      GetOverlays(view, BrowserOverlayRole::kPowerbar);
  const std::vector<views::View*> tab_cycle_previews =
      GetOverlays(view, BrowserOverlayRole::kTabCyclePreview);

  // Each view is moved right next to its anchor, which keeps the order of
  // all the others, from the bottom up: what goes right under the find bar
  // later goes above what went there before.
  if (top && !top_over_page && view.top_container_insertion_index_) {
    const size_t target = std::min(*view.top_container_insertion_index_,
                                   view.children().size() - 1);
    if (IndexOf(view, top) != target) {
      view.ReorderChildView(top, target);
    }
  }
  // The find bar is always there; without it these would go last.
  const auto place_below_find_bar = [&](views::View* child) {
    if (find_bar) {
      PlaceRightBelow(view, child, find_bar);
    } else {
      view.ReorderChildView(child, view.children().size());
    }
  };
  if (strip) {
    for (views::View* const child : controls_over_page) {
      PlaceRightBelow(view, child, strip);
    }
    for (views::View* const child : base::Reversed(controls_in_strip)) {
      PlaceRightAbove(view, child, strip);
    }
  } else {
    // Nothing to be next to: still under what is over the page.
    for (views::View* const child : controls_over_page) {
      place_below_find_bar(child);
    }
    for (views::View* const child : controls_in_strip) {
      place_below_find_bar(child);
    }
  }
  if (top_over_page) {
    place_below_find_bar(top);
  }
  for (views::View* const child : powerbars) {
    place_below_find_bar(child);
  }
  // Over the find bar too: it is up only while Ctrl is held.
  for (views::View* const child : tab_cycle_previews) {
    view.ReorderChildView(child, view.children().size());
  }

#if DCHECK_IS_ON()
  // The canonical order of browser_overlays.h.
  const views::View* const organizer = AsChildOf(view, view.organizer_tray_);
  const auto index = [&view](const views::View* child) {
    return IndexOf(view, child);
  };
  // `overlays` are right below `anchor` (`below`) or above it, in their
  // order.
  const auto check_next_to = [&index](const std::vector<views::View*>& overlays,
                                      const views::View* anchor, bool below) {
    const size_t anchor_index = index(anchor);
    for (size_t i = 0; i < overlays.size(); ++i) {
      DCHECK_EQ(index(overlays[i]), below ? anchor_index - overlays.size() + i
                                          : anchor_index + 1 + i);
    }
  };
  if (top && !top_over_page && view.top_container_insertion_index_) {
    DCHECK_EQ(index(top), std::min(*view.top_container_insertion_index_,
                                   view.children().size() - 1));
  }
  if (strip) {
    check_next_to(controls_over_page, strip, /*below=*/true);
    check_next_to(controls_in_strip, strip, /*below=*/false);
    if (organizer) {
      DCHECK_LT(index(strip), index(organizer));
      for (const views::View* const child : controls_in_strip) {
        DCHECK_LT(index(child), index(organizer));
      }
    }
  }
  if (top_over_page) {
    if (strip) {
      DCHECK_GT(index(top), index(strip));
    }
    if (organizer) {
      DCHECK_GT(index(top), index(organizer));
    }
    for (const auto* const controls :
         {&controls_over_page, &controls_in_strip}) {
      for (const views::View* const child : *controls) {
        DCHECK_GT(index(top), index(child));
      }
    }
  }
  if (find_bar) {
    check_next_to(powerbars, find_bar, /*below=*/true);
  }
  // The powerbar is over every other overlay.
  for (const views::View* const powerbar : powerbars) {
    for (const auto* const others :
         {&controls_over_page, &controls_in_strip}) {
      for (const views::View* const child : *others) {
        DCHECK_GT(index(powerbar), index(child));
      }
    }
    if (top_over_page) {
      DCHECK_GT(index(powerbar), index(top));
    }
  }
  // The preview of Ctrl+Tab is last.
  for (size_t i = 0; i < tab_cycle_previews.size(); ++i) {
    DCHECK_EQ(index(tab_cycle_previews[i]),
              view.children().size() - tab_cycle_previews.size() + i);
  }
#endif  // DCHECK_IS_ON()
}

void BrowserViewParts::RefreshZenModeReveal() {
  // It returns at once when nothing is there to show or hide.
  browser_view_->zen_mode_.UpdateRevealFromCursor();
}

base::ScopedClosureRunner BrowserViewParts::HoldSideChromeReveal() {
  ++side_reveal_holds_;
  return base::ScopedClosureRunner(base::BindOnce(
      [](base::WeakPtr<BrowserView> browser_view) {
        // The window may be going, with the menu that held the strip: then
        // it has its parts until the end of its destructor's body, and no
        // weak pointers after it.
        if (!browser_view) {
          return;
        }
        BrowserViewParts& parts = From(*browser_view);
        CHECK_GT(parts.side_reveal_holds_, 0);
        --parts.side_reveal_holds_;
        // The pointer decides again, after the call: the hold goes in the
        // middle of a menu's command, or of the window's destructor.
        base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
            FROM_HERE, base::BindOnce(
                           [](base::WeakPtr<BrowserView> browser_view) {
                             if (browser_view) {
                               zelium::RefreshZenModeReveal(*browser_view);
                             }
                           },
                           browser_view));
      },
      browser_view_->weak_ptr_factory_.GetWeakPtr()));
}

void BrowserViewParts::UpdateSidebarHidden() {
  BrowserView& view = *browser_view_;
  ZenModeController& zen = view.zen_mode_;
  const PrefService* const prefs = view.GetProfile()->GetPrefs();
  // A window without its widget, which is being built or is going, draws
  // none, and has no fullscreen to ask about.
  const bool draws_strip =
      view.GetWidget() && view.ShouldDrawVerticalTabStrip();
  const bool can_hide = draws_strip && !zen.IsEnabled();
  const bool compact_mode = prefs->GetBoolean(kSidebarHiddenPref);
  const bool hidden =
      can_hide &&
      IsHiddenBy(ToHideMode(prefs->GetInteger(kSidebarHidePref),
                            HideMode::kInCompactMode),
                 compact_mode);
  // From the prefs alone, which every window of the profile has: the toolbar
  // may not have moved yet when the layout changes.
  const bool top_hidden =
      can_hide && prefs->GetBoolean(kToolbarOnTopPref) &&
      IsHiddenBy(ToHideMode(prefs->GetInteger(kTopBarHidePref),
                            HideMode::kNever),
                 compact_mode);
  // Before anything returns, so that the next call knows.
  const bool strip_was_drawn = std::exchange(strip_drawn_, draws_strip);
  BrowserAnimationController* const animations = GetAnimations();
  const bool can_slide = animations && strip_was_drawn && CanSlideSidebar();
  // A docked sidebar slides out of the window before it is hidden, and is
  // hidden once it is out (OnDockSlide()). Not with a top bar that hides
  // too, which would go at once at the end, nor a strip that was not drawn,
  // as a page that leaves its fullscreen brings it back: no docked sidebar
  // was in sight to slide out. Put back meanwhile, it turns round from where
  // it is, and so does one that slides in and is hidden again.
  if (!sidebar_hidden_ && can_slide && top_hidden == top_bar_hidden_) {
    const BrowserAnimationMotion motion =
        animations->GetCurrentMotion(ZeliumSidebarAnimations::kSidebarDock);
    if (hidden && !HasDockSlidOut()) {
      if (motion != ZeliumSidebarAnimations::kHide) {
        StartDockSlide(/*show=*/false);
      }
      return;
    }
    if (!hidden && IsDockSliding() &&
        motion != ZeliumSidebarAnimations::kShow) {
      StartDockSlide(/*show=*/true);
      return;
    }
  }
  if (hidden == sidebar_hidden_ && top_hidden == top_bar_hidden_) {
    // A slide that can't go on, as zen mode or fullscreen came, or the
    // window went out of sight before its end: the sidebar is where it is
    // docked, not stuck halfway.
    if (!sidebar_hidden_ && !can_slide && IsDockSliding()) {
      ClearDockSlide();
      view.InvalidateLayout();
    }
    // A change of what compact mode hides may give the sidebar button a use
    // or take it, see CompactModeHidesSidebar().
    zen.UpdateCollapseButtonVisibility();
    return;
  }
  // How far the card of a hidden sidebar is out and where, for one put back,
  // and how far the card a docking sidebar came from was, for one hidden
  // again. The card is where the last layout put it.
  const float revealed = zen.GetSideChromeRevealRatio();
  const views::View* const strip = view.vertical_tab_strip_region_view_;
  const gfx::Rect card_bounds =
      strip && strip->parent() == &view ? strip->bounds() : gfx::Rect();
  const float card_reveal = dock_card_reveal_;
  // Hidden or put back now, or the top bar with it: the slide, if any, is
  // over, and so is a hide it was to end with.
  ClearDockSlide();
  const bool sidebar_changed = hidden != sidebar_hidden_;
  const bool top_changed = top_hidden != top_bar_hidden_;
  sidebar_hidden_ = hidden;
  top_bar_hidden_ = top_hidden;
  // A window that is going away has nothing left to bring in line.
  if (!view.GetWidget()) {
    return;
  }
  zen.UpdateEventMonitor(zen.IsEnabled());
  // The window buttons are not in a strip that floats, see window_controls.h.
  UpdateSidebarToolbar(view, view.vertical_tab_strip_region_view_);
  if (top_changed) {
    PlaceTopContainer();
    // As the sidebar below: the top chrome leaves at once, unless the
    // pointer is on it, or comes back.
    gfx::Point cursor;
    if (!top_hidden) {
      zen.top_chrome_animation_.Reset(1);
    } else if (!view.initialized_ ||
               !zen.GetCursorLocationInBrowserView(&cursor) ||
               (!zen.IsPointInTopTrigger(cursor, kRevealTriggerThickness) &&
                !zen.IsPointInTopChromeBounds(cursor))) {
      zen.top_chrome_animation_.Reset(0);
    }
    if (BrowserFrameView* const frame_view = view.GetFrameView()) {
      frame_view->SetCaptionButtonsOpacity(zen.GetTopChromeRevealRatio());
    }
    if (view.multi_contents_view_) {
      view.multi_contents_view_->MaybeUpdateBorderForZenReveal();
    }
    if (!sidebar_changed && top_hidden) {
      zen.UpdateRevealFromCursor();
    }
  }
  if (sidebar_changed && hidden) {
    HideStripAfterDocked(card_reveal);
  } else if (sidebar_changed && !zen.enabled_) {
    // Docked again. In zen mode the strip is zen mode's to show.
    zen.cursor_exit_timer_.Stop();
    suppress_side_reveal_ = false;
    zen.side_chrome_animation_.Reset(1);
    // It slides in, from the card when that was out, and the page makes room
    // for it as it does. Not with a top bar that comes back with it, at once,
    // as one that hides with it keeps it from sliding out.
    if (can_slide && !top_changed) {
      if (!card_bounds.IsEmpty()) {
        dock_card_reveal_ = std::clamp(revealed, 0.0f, 1.0f);
        dock_card_bounds_ = card_bounds;
      }
      StartDockSlide(/*show=*/true);
    }
  }
  if (view.vertical_tab_strip_region_view_) {
    view.vertical_tab_strip_region_view_->UpdateInteriorMargin();
  }
  if (view.multi_contents_view_) {
    view.multi_contents_view_->MaybeUpdateContentsBorderAndOverlay();
  }
  zen.UpdateCollapseButtonVisibility();
  view.InvalidateLayout();
}

bool BrowserViewParts::GetDockMotion(float& strip, float& page) const {
  if (sidebar_hidden_ || !IsDockSliding()) {
    return false;
  }
  const BrowserAnimationController* const animations = GetAnimations();
  const auto value = [animations](BrowserAnimationSequence sequence) {
    return std::clamp(
        static_cast<float>(
            animations
                ->GetCurrentValue(ZeliumSidebarAnimations::kSidebarDock,
                                  sequence)
                .value_or(1.0)),
        0.0f, 1.0f);
  };
  strip = value(ZeliumSidebarAnimations::kStripReveal);
  page = value(ZeliumSidebarAnimations::kPageRoom);
  return true;
}

bool BrowserViewParts::IsDockSlidingOut() const {
  if (sidebar_hidden_ || !IsDockSliding()) {
    return false;
  }
  const BrowserAnimationController* const animations = GetAnimations();
  if (animations->IsAnimating(ZeliumSidebarAnimations::kSidebarDock)) {
    return animations->GetCurrentMotion(
               ZeliumSidebarAnimations::kSidebarDock) ==
           ZeliumSidebarAnimations::kHide;
  }
  // Out, and not hidden yet (OnDockSlide()).
  return animations
             ->GetCurrentValue(ZeliumSidebarAnimations::kSidebarDock,
                               ZeliumSidebarAnimations::kPageRoom)
             .value_or(1.0) <= 0.0;
}

bool BrowserViewParts::GetCardMorph(gfx::Rect& card_bounds) const {
  if (sidebar_hidden_ || dock_card_reveal_ <= 0.0f || !IsDockSliding()) {
    return false;
  }
  card_bounds = dock_card_bounds_;
  return true;
}

void BrowserViewParts::StopDockSlide() {
  dock_slide_subscription_ = {};
  dock_slide_factory_.InvalidateWeakPtrs();
  dock_card_reveal_ = 0.0f;
  dock_card_bounds_ = gfx::Rect();
  if (BrowserAnimationController* const animations = GetAnimations()) {
    animations->Clear(ZeliumSidebarAnimations::kSidebarDock);
  }
}

bool BrowserViewParts::CanSlideSidebar() const {
  const BrowserView& view = *browser_view_;
  const views::Widget* const widget = view.GetWidget();
  return view.initialized_ && widget && widget->IsVisible() &&
         !widget->IsMinimized() && !view.zen_mode_.enabled_ &&
         view.ShouldDrawVerticalTabStrip() &&
         gfx::Animation::ShouldRenderRichAnimation();
}

BrowserAnimationController* BrowserViewParts::GetAnimations() const {
  BrowserWindowInterface* const browser = browser_view_->browser();
  return browser ? BrowserAnimationController::From(browser) : nullptr;
}

bool BrowserViewParts::IsDockSliding() const {
  const BrowserAnimationController* const animations = GetAnimations();
  if (!animations) {
    return false;
  }
  if (animations->IsAnimating(ZeliumSidebarAnimations::kSidebarDock)) {
    return true;
  }
  // Values that persist after the motion: those of a sidebar that is out
  // and not hidden yet, or that stopped on the way.
  for (const BrowserAnimationSequence sequence :
       {ZeliumSidebarAnimations::kStripReveal,
        ZeliumSidebarAnimations::kPageRoom}) {
    if (animations
            ->GetCurrentValue(ZeliumSidebarAnimations::kSidebarDock, sequence)
            .value_or(1.0) < 1.0) {
      return true;
    }
  }
  return false;
}

bool BrowserViewParts::HasDockSlidOut() const {
  const BrowserAnimationController* const animations = GetAnimations();
  return animations &&
         !animations->IsAnimating(ZeliumSidebarAnimations::kSidebarDock) &&
         animations
                 ->GetCurrentValue(ZeliumSidebarAnimations::kSidebarDock,
                                   ZeliumSidebarAnimations::kStripReveal)
                 .value_or(1.0) <= 0.0;
}

void BrowserViewParts::StartDockSlide(bool show) {
  BrowserAnimationController* const animations = GetAnimations();
  if (!animations) {
    return;
  }
  // From docked it slides out of the window. A card it came from stays for a
  // turn round, to go back to.
  if (!show && !IsDockSliding()) {
    dock_card_reveal_ = 0.0f;
    dock_card_bounds_ = gfx::Rect();
  }
  // From where it is: the motions start at the old values.
  animations->Start(
      ZeliumSidebarAnimations::kSidebarDock,
      show ? ZeliumSidebarAnimations::kShow : ZeliumSidebarAnimations::kHide);
  browser_view_->InvalidateLayout();
}

void BrowserViewParts::ClearDockSlide() {
  dock_card_reveal_ = 0.0f;
  dock_card_bounds_ = gfx::Rect();
  dock_slide_factory_.InvalidateWeakPtrs();
  if (BrowserAnimationController* const animations = GetAnimations()) {
    animations->Clear(ZeliumSidebarAnimations::kSidebarDock);
  }
}

void BrowserViewParts::OnDockSlide(bool ended, bool out) {
  // The page beside it, laid out at its size, also at the end.
  browser_view_->InvalidateLayout();
  if (!ended) {
    return;
  }
  if (!out) {
    // Docked: hidden from here, it slides out of the window.
    dock_card_reveal_ = 0.0f;
    dock_card_bounds_ = gfx::Rect();
    return;
  }
  // Out of the window: now it is hidden. Not within the end, which a motion
  // of the group started meanwhile would break.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&BrowserViewParts::UpdateSidebarHidden,
                                dock_slide_factory_.GetWeakPtr()));
}

gfx::Rect BrowserViewParts::GetDockedStripArea() const {
  const BrowserView& view = *browser_view_;
  const views::View* const strip = view.vertical_tab_strip_region_view_;
  // The slide keeps the strip's width.
  const int width =
      std::min(view.width(), (strip ? strip->width() : 0) + kDockedStripLeeway);
  gfx::Rect area(0, 0, width, view.height());
  // As ZenModeController::IsPointInSideTrigger() has it.
  if (view.IsVerticalTabStripRightAligned()) {
    area.set_x(view.width() - width);
  }
  return area;
}

void BrowserViewParts::HideStripAfterDocked(float card_reveal) {
  BrowserView& view = *browser_view_;
  ZenModeController& zen = view.zen_mode_;
  if (card_reveal > 0.0f) {
    // A card put back and hidden again before it docked is where it was when
    // it was put back, and the pointer decides from there.
    suppress_side_reveal_ = false;
    zen.side_chrome_animation_.Reset(card_reveal);
    if (card_reveal < 1.0f) {
      // Reset() to a part of the way leaves it neither showing nor hiding.
      zen.side_chrome_animation_.Show();
    }
    zen.UpdateRevealFromCursor();
    return;
  }
  // The sidebar slid out of the window, or went at once. Its card doesn't
  // come back out under the pointer that hid it, which is where the button
  // that hides it was: only once the pointer has left where the sidebar was
  // and comes back to the window's edge (RevealFromCursor()). A window that
  // is being built starts without it.
  gfx::Point cursor;
  suppress_side_reveal_area_ = GetDockedStripArea();
  suppress_side_reveal_ =
      view.initialized_ && zen.GetCursorLocationInBrowserView(&cursor) &&
      (suppress_side_reveal_area_.Contains(cursor) ||
       zen.IsPointInSideTrigger(cursor, kRevealTriggerThickness));
  zen.side_chrome_animation_.Reset(0);
  // What keeps the strip in sight whatever the pointer does brings the card
  // out from there, as a bubble of the toolbar in it.
  bool reveal_top = false;
  bool reveal_side = false;
  AdjustReveal(reveal_top, reveal_side);
  if (reveal_side && view.ShouldDrawVerticalTabStrip()) {
    zen.side_chrome_animation_.Show();
  }
  zen.UpdateRevealFromCursor();
}

bool BrowserViewParts::RevealFromCursor(const gfx::Point& cursor,
                                        bool in_side_trigger,
                                        bool in_side_chrome,
                                        bool leaving_through_side_gap,
                                        bool at_top) {
  BrowserView& view = *browser_view_;
  ZenModeController& zen = view.zen_mode_;
  const bool toolbar_in_strip = IsToolbarInSidebar(view.toolbar_.get());
  if (!toolbar_in_strip && zen.enabled_) {
    return false;
  }
  // The top bar that slides over the page stops at a side panel, whose top
  // edge doesn't bring it: a pointer there is on its way to the side panel's
  // header, which the bar would cover. A pointer on the window's border is at
  // the edge beside it. See top_bar_over_page.h.
  if (at_top && view.top_container_ && IsTopBarOverPage(&view)) {
    const gfx::Rect top_bar = view.top_container_->GetMirroredBounds();
    const int x = std::clamp(cursor.x(), 0, std::max(0, view.width() - 1));
    at_top = x >= top_bar.x() && x < top_bar.right();
  }
  // The pointer that hid the sidebar brings it back once it has left where
  // the sidebar was, see HideStripAfterDocked().
  if (suppress_side_reveal_ && !zen.enabled_) {
    if (suppress_side_reveal_area_.Contains(cursor)) {
      in_side_trigger = false;
      in_side_chrome = false;
    } else {
      suppress_side_reveal_ = false;
    }
  }
  bool reveal_top = at_top;
  bool reveal_side = false;
  // With the toolbar in the strip the top chrome holds the bookmarks bar at
  // most, and its hover area reaches down over the strip's first row.
  if (toolbar_in_strip) {
    // Not from the open bar with the window buttons, though: the button in
    // the window's corner is at the strip's edge of the window.
    const bool on_window_controls_bar = IsOverWindowControlsBar(view, cursor);
    reveal_side = !leaving_through_side_gap &&
                  ((in_side_trigger && !on_window_controls_bar) ||
                   in_side_chrome);
    reveal_top = !reveal_side && at_top;
  }
  // Outside zen mode the top chrome is there all the time and takes nothing
  // from the strip, unless the top bar hides too. A strip that is all out of
  // the window keeps its bounds beside the window's edge, which are no place
  // to hover: only the edge brings it, when it may.
  if (!zen.enabled_) {
    const bool strip_in_sight =
        zen.side_chrome_animation_.GetCurrentValue() > 0;
    // The toolbar on top that hides comes first, as in zen mode: its sidebar
    // button is at the strip's edge of the window.
    const bool top_first = top_bar_hidden_ && !toolbar_in_strip && at_top;
    // A docked strip, beside a top bar that hides alone, is in sight already.
    reveal_side =
        sidebar_hidden_ && !top_first && !leaving_through_side_gap &&
        ((in_side_trigger && DoesEdgeRevealHiddenSidebar(cursor)) ||
         (in_side_chrome && strip_in_sight));
    reveal_top = top_bar_hidden_ && !reveal_side && at_top;
  }
  // The rest of ZenModeController::UpdateRevealForPoint().
  if (!reveal_top && !reveal_side) {
    zen.StartCollapseTimer(kHoverExitGracePeriod);
    return true;
  }
  zen.cursor_exit_timer_.Stop();
  zen.UpdateReveal(reveal_top, reveal_side);
  return true;
}

bool BrowserViewParts::AdjustReveal(bool& reveal_top, bool& reveal_side) const {
  const BrowserView& view = *browser_view_;
  // Outside zen mode the top chrome is never hidden, unless the top bar
  // hides with the sidebar.
  if (!view.zen_mode_.enabled_ && !top_bar_hidden_) {
    reveal_top = true;
  }
  const bool toolbar_in_strip = IsToolbarInSidebar(view.toolbar_.get());
  if (toolbar_in_strip && !reveal_side && HasOpenBubbleFromToolbar()) {
    reveal_side = true;
  }
  // The strip stays while its edge is dragged. The pointer may be ahead of
  // the edge or out of the window meanwhile.
  if (!reveal_side) {
    const auto* const strip_state =
        tabs::VerticalTabStripStateController::From(view.browser());
    if (strip_state && strip_state->IsResizing()) {
      reveal_side = true;
    }
  }
  // The side panel that pins toolbar buttons shows the toolbar they go to.
  if (toolbar_in_strip && !reveal_side && IsCustomizingToolbar(view)) {
    reveal_side = true;
  }
  // A menu opened in the floating strip keeps it while the pointer is on the
  // menu, which may reach past the strip or out of the window.
  if (side_reveal_holds_ > 0) {
    reveal_side = true;
  }
  return toolbar_in_strip;
}

bool BrowserViewParts::HasOpenBubbleFromToolbar() const {
  const BrowserView& view = *browser_view_;
  if (!view.toolbar_ || !view.GetWidget()) {
    return false;
  }
  return std::ranges::any_of(
      views::Widget::GetAllOwnedWidgets(view.GetWidget()->GetNativeView()),
      [&view](views::Widget* widget) {
        return IsOpenBubbleAnchoredIn(widget, view.toolbar_);
      });
}

bool BrowserViewParts::HasPointerLeftWindow() const {
  const views::Widget* const widget = browser_view_->GetWidget();
  return pointer_left_window_ &&
         (!widget || !IsPointerOverWidgetOrOwned(*widget));
}

bool BrowserViewParts::OnEvent(const ui::Event& event) {
  BrowserView& view = *browser_view_;
  if ((!view.zen_mode_.enabled_ && !hides_chrome()) || !event.IsMouseEvent()) {
    return false;
  }
  if (event.type() == ui::EventType::kMouseExited) {
    // Helium took the pointer for inside when the last place known was. On
    // Wayland that is where the pointer went out, so a strip shown by the
    // pointer crossing its edge of the window stayed until the pointer came
    // back.
    pointer_left_window_ = true;
    // A pointer that comes back in at the strip's edge means it.
    suppress_side_reveal_ = false;
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(
                       [](base::WeakPtr<BrowserView> browser_view) {
                         if (browser_view) {
                           zelium::RefreshZenModeReveal(*browser_view);
                         }
                       },
                       view.weak_ptr_factory_.GetWeakPtr()));
    return true;
  }
  pointer_left_window_ = false;
  view.zen_mode_.UpdateRevealFromCursor();
  return true;
}

bool BrowserViewParts::OnActivationChanged() {
  BrowserView& view = *browser_view_;
  ZenModeController& zen = view.zen_mode_;
  if (!zen.enabled_ && !hides_chrome()) {
    return false;
  }
  // A bubble takes the activation while it is being shown
  // (DesktopWindowTreeHostPlatform::Show()). On Wayland that is every bubble
  // of an active window (WaylandWindow::ActivateBubble()). The activation
  // coming back is looked at too: a bubble that closed without a move of the
  // pointer left the chrome it had kept in sight.
  zen.cursor_exit_timer_.Start(
      FROM_HERE, base::TimeDelta(),
      base::BindOnce(
          [](BrowserView* browser_view) {
            ZenModeController& zen = browser_view->zen_mode_;
            const views::Widget* const widget = browser_view->GetWidget();
            if (widget && widget->IsActive()) {
              // Only the pointer keeps the chrome of an active window.
              zen.UpdateRevealFromCursor();
            } else {
              zen.UpdateReveal(/*reveal_top=*/false, /*reveal_side=*/false);
            }
          },
          base::Unretained(&view)));
  return true;
}

bool BrowserViewParts::DoesEdgeRevealHiddenSidebar(
    const gfx::Point& cursor) const {
  const BrowserView& view = *browser_view_;
  const auto* const strip_state =
      tabs::VerticalTabStripStateController::From(view.browser());
  if (!strip_state || !strip_state->IsExpandOnHoverEnabled()) {
    return false;
  }
  // A pointer on the window's border is at the edge beside it.
  const gfx::Rect bounds = view.GetLocalBounds();
  gfx::Point point = cursor;
  point.SetToMax(bounds.origin());
  point.SetToMin(bounds.bottom_right() - gfx::Vector2d(1, 1));
  // The toolbar on top has the sidebar button at that edge, the bookmarks bar
  // its first bookmark and the open bar with the window buttons a button.
  if (IsOverWindowControlsBar(view, point)) {
    return false;
  }
  const views::View* const top = view.top_container_;
  return !top || !top->GetVisible() || top->parent() != &view ||
         !top->bounds().Contains(point);
}

void RevealZenModeSideChromeImmediately(BrowserView& browser_view) {
  BrowserViewParts::From(browser_view).RevealZenModeSideChromeImmediately();
}

void RefreshZenModeReveal(BrowserView& browser_view) {
  BrowserViewParts::From(browser_view).RefreshZenModeReveal();
}

base::ScopedClosureRunner HoldZenModeSideChromeReveal(
    BrowserView& browser_view) {
  return BrowserViewParts::From(browser_view).HoldSideChromeReveal();
}

bool IsSidebarHidden(const BrowserView* browser_view) {
  return browser_view && BrowserViewParts::From(*browser_view).sidebar_hidden();
}

bool IsTopBarHidden(const BrowserView* browser_view) {
  return browser_view && BrowserViewParts::From(*browser_view).top_bar_hidden();
}

bool GetSidebarDockMotion(const BrowserView* browser_view,
                          float& strip,
                          float& page) {
  return browser_view &&
         BrowserViewParts::From(*browser_view).GetDockMotion(strip, page);
}

bool GetSidebarCardMorph(const BrowserView* browser_view,
                         gfx::Rect& card_bounds) {
  return browser_view &&
         BrowserViewParts::From(*browser_view).GetCardMorph(card_bounds);
}

bool IsSidebarSlidingOut(const BrowserView* browser_view) {
  return browser_view &&
         BrowserViewParts::From(*browser_view).IsDockSlidingOut();
}

float GetSidebarCardLook(const BrowserView* browser_view) {
  gfx::Rect card_bounds;
  float strip = 1.0f;
  float page = 1.0f;
  if (!GetSidebarCardMorph(browser_view, card_bounds) ||
      !GetSidebarDockMotion(browser_view, strip, page)) {
    return 0.0f;
  }
  return 1.0f - page;
}

bool CompactModeHidesSidebar(const BrowserView* browser_view) {
  return browser_view &&
         ToHideMode(browser_view->GetProfile()->GetPrefs()->GetInteger(
                        kSidebarHidePref),
                    HideMode::kInCompactMode) == HideMode::kInCompactMode;
}

bool IsSidebarFloating(const BrowserView* browser_view) {
  // Zen mode itself, not the top bar that hides as in zen mode beside a
  // docked strip (ZenModeController::GetState()).
  return browser_view &&
         (IsSidebarHidden(browser_view) ||
          (BrowserViewParts::From(*browser_view).IsZenModeOn() &&
           browser_view->ShouldDrawVerticalTabStrip() &&
           !browser_view->zen_mode().IsSideChromePinned()));
}

void SetBrowserOverlayRole(views::View& view, BrowserOverlayRole role) {
  view.SetProperty(kBrowserOverlayRoleKey, role);
}

BrowserOverlayRole GetBrowserOverlayRole(const views::View& view) {
  return view.GetProperty(kBrowserOverlayRoleKey);
}

void RestackBrowserOverlays(BrowserView& browser_view) {
  BrowserViewParts::From(browser_view).RestackOverlays();
}

bool IsPointerOverWidgetOrOwned(const views::Widget& root) {
  display::Screen* const screen = display::Screen::Get();
  const gfx::NativeWindow under = screen->GetLocalProcessWindowAtPoint(
      screen->GetCursorScreenPoint(), {});
  if (!under) {
    return false;
  }
  const auto is_under = [under](const views::Widget* widget) {
    const gfx::NativeWindow window = widget->GetNativeWindow();
#if defined(USE_AURA)
    return window && window->GetRootWindow() == under->GetRootWindow();
#else
    // Each top-level widget has a window of its own here.
    return window && window == under;
#endif
  };
  if (is_under(&root)) {
    return true;
  }
  return std::ranges::any_of(
      views::Widget::GetAllOwnedWidgets(root.GetNativeView()), is_under);
}

void ToggleSidebar(BrowserWindowInterface* browser) {
  BrowserView* const browser_view =
      BrowserView::GetBrowserViewForBrowser(browser);
  if (!browser_view) {
    return;
  }
  PrefService* const prefs = browser_view->GetProfile()->GetPrefs();
  const bool hides_sidebar = CompactModeHidesSidebar(browser_view);
  const bool hides_top_bar =
      prefs->GetBoolean(kToolbarOnTopPref) &&
      ToHideMode(prefs->GetInteger(kTopBarHidePref), HideMode::kNever) ==
          HideMode::kInCompactMode;
  const bool hide = !prefs->GetBoolean(kSidebarHiddenPref);
  // Nothing to hide: compact mode stays off, rather than hide what the
  // settings set to hide in it later. It can always be turned off.
  if (hide && !hides_sidebar && !hides_top_bar) {
    return;
  }
  // The focus in the address field keeps the sidebar or the bar that has it
  // out, and the user asked for it to go: the page gets the focus.
  if (hide &&
      (IsToolbarInSidebar(browser_view) ? hides_sidebar : hides_top_bar) &&
      !IsPowerbarOpen(*browser_view)) {
    const LocationBarView* const location_bar =
        browser_view->GetLocationBarView();
    views::View* const contents = browser_view->GetContentsView();
    if (location_bar && location_bar->HasFocus() && contents) {
      contents->RequestFocus();
    }
  }
  prefs->SetBoolean(kSidebarHiddenPref, hide);
}

}  // namespace zelium
