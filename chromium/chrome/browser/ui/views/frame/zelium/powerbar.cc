// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/frame/zelium/powerbar.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "base/containers/enum_set.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/location_bar/location_bar.h"
#include "chrome/browser/ui/omnibox/omnibox_controller.h"
#include "chrome/browser/ui/omnibox/omnibox_edit_model.h"
#include "chrome/browser/ui/omnibox/omnibox_popup_view.h"
#include "chrome/browser/ui/omnibox/omnibox_view.h"
#include "chrome/browser/ui/omnibox/zelium/powerbar_state.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/zelium/browser_overlays.h"
#include "chrome/browser/ui/views/frame/zelium/powerbar_panel.h"
#include "chrome/browser/ui/views/frame/zelium/powerbar_rows.h"
#include "chrome/browser/ui/views/frame/zelium/zen_mode_reveal.h"
#include "chrome/browser/ui/views/location_bar/location_bar_view.h"
#include "chrome/browser/ui/views/omnibox/omnibox_view_views.h"
#include "chrome/browser/ui/views/toolbar/toolbar_view.h"
#include "components/omnibox/browser/autocomplete_controller.h"
#include "components/omnibox/browser/autocomplete_result.h"
#include "components/prefs/pref_service.h"
#include "ui/base/class_property.h"
#include "ui/events/event.h"
#include "ui/events/event_handler.h"
#include "ui/events/event_observer.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/events/types/event_type.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/event_monitor.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/view.h"
#include "ui/views/view_observer.h"
#include "ui/views/view_tracker.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_observer.h"

namespace zelium {

class Powerbar;

}  // namespace zelium

DEFINE_UI_CLASS_PROPERTY_TYPE(zelium::Powerbar*)

namespace zelium {

namespace {

// The card comes in with the sites in it, as one card: "чтобы suggestions
// были сразу в этом повербаре" (the user, 2026-12-12), after a panel that
// came as a field and then opened downwards for them. The sites are known at
// once from a window's second powerbar on; the first one asks the history
// service, and the panel waits for that this long at most.
constexpr base::TimeDelta kSitesWait = base::Milliseconds(80);

// How long the rows of the card may wait for the providers still at work
// after a key, see DeferPowerbarRowsUpdate(). As long as the first wait for
// the sites: a provider slower than that, a search engine's suggestions over
// the network, has the first pass drawn before it.
constexpr base::TimeDelta kRowsWait = base::Milliseconds(80);

// The default look's field text, a step above the rows' 14. Aster's 20 was
// far larger than the rows under it (the user, 2026-12-18: "очень огромный
// текст в поле ввода"). The text, and a keyword's chip before it, are in a
// band this high in the middle of the field.
constexpr int kFieldFontSize = 17;
constexpr int kFieldTextBandHeight = 32;

// Whether the focus is in `location_bar`.
bool IsFocusIn(const LocationBarView& location_bar) {
  const views::FocusManager* const focus_manager =
      location_bar.GetFocusManager();
  const views::View* const focused =
      focus_manager ? focus_manager->GetFocusedView() : nullptr;
  return focused && location_bar.Contains(focused);
}

// Sees the address field's keys before the field does. Escape closes the
// powerbar: the field alone would first put the page's address back, which
// the powerbar never showed.
class EscapeHandler : public ui::EventHandler {
 public:
  explicit EscapeHandler(base::RepeatingClosure on_escape)
      : on_escape_(std::move(on_escape)) {}
  EscapeHandler(const EscapeHandler&) = delete;
  EscapeHandler& operator=(const EscapeHandler&) = delete;
  ~EscapeHandler() override = default;

  // ui::EventHandler:
  void OnKeyEvent(ui::KeyEvent* event) override {
    if (event->type() == ui::EventType::kKeyPressed &&
        event->key_code() == ui::VKEY_ESCAPE) {
      event->StopPropagation();
      on_escape_.Run();
    }
  }

 private:
  const base::RepeatingClosure on_escape_;
};

}  // namespace

// The address field, the powerbar's for the lease's life: the constructor
// takes it from its toolbar into the panel, the destructor puts it back, the
// one the mirror of the other. Whatever closes the powerbar, Hide() or the
// window's end (Powerbar::TearDown()), ends the lease, and the field is the
// toolbar's again as it was.
class PowerbarFieldLease : public views::ViewObserver {
 public:
  // Takes `location_bar`, a child of its toolbar, into `panel`. Escape in it
  // runs `on_escape` meanwhile.
  PowerbarFieldLease(LocationBarView& location_bar,
                     PowerbarPanel& panel,
                     base::RepeatingClosure on_escape)
      : location_bar_(&location_bar),
        home_(location_bar.parent()),
        escape_handler_(std::move(on_escape)) {
    views::View& home = *location_bar.parent();
    location_bar_observation_.Observe(&location_bar);
    placeholder_.SetView(home.AddChildViewAt(
        std::make_unique<PowerbarPlaceholder>(location_bar),
        home.GetIndexOf(&location_bar).value()));
    // Shown before the field is in it, see PowerbarPanel::PlaceField().
    // Within the widget: the field isn't told that it left one.
    panel.SetVisible(true);
    panel.AddChildView(&location_bar);
    SetPowerbarField(static_cast<const LocationBar*>(&location_bar),
                     /*in_powerbar=*/true);
    // The field is a new tab's now and shows nothing of the tab it is over:
    // the tab's page actions, content setting icons, permission indicators
    // and the chip that says an extension debugs the browser are hidden
    // (LocationBarView::Update() asks IsInPowerbar()), before the panel is
    // laid out and seen.
    location_bar.UpdateWithoutTabRestore();
    // The placeholder's colour depends on where the field is.
    location_bar.omnibox_view()->InstallPlaceholderText();
    location_bar.omnibox_view()->AddPreTargetHandler(&escape_handler_);
    home.InvalidateLayout();
  }
  PowerbarFieldLease(const PowerbarFieldLease&) = delete;
  PowerbarFieldLease& operator=(const PowerbarFieldLease&) = delete;
  ~PowerbarFieldLease() override {
    views::View* const placeholder = placeholder_.view();
    if (LocationBarView* const location_bar = location_bar_) {
      location_bar_observation_.Reset();
      SetPowerbarField(static_cast<const LocationBar*>(location_bar),
                       /*in_powerbar=*/false);
      location_bar->omnibox_view()->RemovePreTargetHandler(&escape_handler_);
      views::View* const home = placeholder && placeholder->parent()
                                    ? placeholder->parent()
                                    : home_.view();
      if (home) {
        const std::optional<size_t> index =
            placeholder ? home->GetIndexOf(placeholder) : std::nullopt;
        if (index) {
          home->AddChildViewAt(location_bar, *index);
        } else {
          home->AddChildView(location_bar);
        }
        // Where the placeholder was, until the toolbar lays out. In the
        // toolbar, and with the clip of its layer worked out there: set in
        // the panel, the bounds were clipped to the panel's, and a field that
        // the toolbar then leaves where it is kept that clip. It showed as a
        // field cut off at the panel's width (the user, 2026-12-10, with
        // "Centered address bar" off, where the placeholder's bounds are the
        // field's).
        if (placeholder) {
          location_bar->SetBoundsRect(placeholder->bounds());
        }
        RefreshLayerClip(*location_bar);
        // The tab's again: what the field shows of the tab is back. Not as
        // the window goes, whose tabs and browser may be gone.
        if (!window_closing_) {
          location_bar->UpdateWithoutTabRestore();
        }
        home->InvalidateLayout();
      }
      location_bar->omnibox_view()->InstallPlaceholderText();
    }
    if (placeholder && placeholder->parent()) {
      placeholder->parent()->RemoveChildViewT(placeholder);
    }
  }

  // The field, null if it is gone, which it isn't before the window goes.
  LocationBarView* location_bar() const { return location_bar_; }

  // The window is going: the field is put back without an update for a tab.
  void set_window_closing() { window_closing_ = true; }

  // views::ViewObserver:
  void OnViewIsDeleting(views::View* observed_view) override {
    // The field is never compared with a field that is gone.
    SetPowerbarField(static_cast<const LocationBar*>(location_bar_.get()),
                     /*in_powerbar=*/false);
    location_bar_observation_.Reset();
    location_bar_ = nullptr;
  }

 private:
  raw_ptr<LocationBarView> location_bar_;
  base::ScopedObservation<views::View, views::ViewObserver>
      location_bar_observation_{this};
  // The toolbar the field came from, should the placeholder be gone.
  views::ViewTracker home_;
  // Keeps the field's place there, see PowerbarPlaceholder.
  views::ViewTracker placeholder_;
  EscapeHandler escape_handler_;
  bool window_closing_ = false;
};

// One window's powerbar: a panel over the page, and the address field leased
// into it while it is open.
class Powerbar : public views::ViewObserver,
                 public views::WidgetObserver,
                 public ui::EventObserver,
                 public AutocompleteController::Observer {
 public:
  enum class Phase {
    // The field is in its toolbar.
    kClosed,
    // The field is in the panel, which is unseen and waits for the sites,
    // see RequestSites().
    kRevealing,
    // The panel is seen, or coming in.
    kOpen,
  };

  explicit Powerbar(BrowserView& browser_view)
      : browser_view_(&browser_view) {
    browser_view_observation_.Observe(&browser_view);
    widget_observation_.Observe(browser_view.GetWidget());
  }
  Powerbar(const Powerbar&) = delete;
  Powerbar& operator=(const Powerbar&) = delete;
  // The browser view's children are gone by now; the widget's end closed the
  // powerbar before.
  ~Powerbar() override = default;

  bool is_open() const { return phase_ != Phase::kClosed; }

  bool Show() {
    views::Widget* const widget =
        browser_view_ ? browser_view_->GetWidget() : nullptr;
    LocationBarView* const location_bar =
        browser_view_ ? browser_view_->GetLocationBarView() : nullptr;
    // The rows are held in the card (HoldRows()) only when they are
    // Chromium's views; a field with a WebUI popup gets a new tab instead.
    if (!widget || widget->IsClosed() || !location_bar ||
        !location_bar->GetVisible() || !location_bar->GetOmniboxView() ||
        !browser_view_->GetIsNormalType() ||
        !CanHoldPowerbarRows(*location_bar)) {
      return false;
    }
    if (is_open()) {
      // Asked for again: what was typed so far is selected, to be typed over.
      // An overlay that came since stays under the panel.
      RestackBrowserOverlays(*browser_view_);
      location_bar->FocusLocation(/*is_user_initiated=*/true,
                                  /*clear_focus_if_failed=*/false);
      location_bar->GetOmniboxView()->SelectAll(/*reversed=*/false);
      return true;
    }
    if (!location_bar->parent() ||
        location_bar->parent() != browser_view_->toolbar()) {
      return false;
    }
    // What was being typed for the tab is dropped, and its suggestions with
    // it: the field is the new tab's now.
    location_bar->GetOmniboxView()->RevertAll();

    PowerbarPanel* panel = GetPanel();
    if (!panel) {
      // Over the page, the tab strip and every other overlay, under the find
      // bar alone: its place is kept by RestackBrowserOverlays(), see
      // browser_overlays.h.
      panel = browser_view_->AddChildView(std::make_unique<PowerbarPanel>());
      SetBrowserOverlayRole(*panel, BrowserOverlayRole::kPowerbar);
      panel_.SetView(panel);
    }
    // The look is the one set as it opens; a change shows at the next
    // opening.
    panel->SetClassic(IsClassic());
    RestackBrowserOverlays(*browser_view_);
    phase_ = Phase::kRevealing;
    lease_ = std::make_unique<PowerbarFieldLease>(
        *location_bar, *panel,
        base::BindRepeating(&Powerbar::RequestSettle, base::Unretained(this),
                            SettleRequest::kClose));
    UpdateBounds();
    // Unseen until it comes in with the sites, see RequestSites().
    panel->SetAway();

    location_bar->FocusLocation(/*is_user_initiated=*/true,
                                /*clear_focus_if_failed=*/false);
    // Empty, and as typed by the user: the page's address isn't what a new
    // tab starts from, and the field shows no icons of the page.
    location_bar->GetOmniboxView()->SetUserText(std::u16string());
    RequestSites();
    press_monitor_ = views::EventMonitor::CreateWindowMonitor(
        this, widget->GetNativeWindow(), {ui::EventType::kMousePressed});
    // Compact mode shows the toolbar for a focused address field, which
    // isn't in the toolbar now.
    RefreshZenModeReveal(*browser_view_);
    return true;
  }

  // How the powerbar closes, see Hide().
  enum class HideMode {
    // The user is done with it (Escape, a press beside the panel, the
    // address field asked for in its toolbar, what was typed opened): what
    // was typed is dropped, and the page gets the focus the field had.
    kByUser,
    // The focus went somewhere else: what was typed is dropped.
    kBlurred,
    // Another tab is active, which gave the field its own state: the field
    // keeps it, and the focus stays where the tab switch put it.
    kTabSwitched,
    // The window is going: nothing fades, and the field isn't updated for
    // a tab.
    kWindowClosing,
  };

  // Puts the address field back into the toolbar, see PowerbarFieldLease.
  void Hide(HideMode mode) {
    if (!is_open() || !browser_view_) {
      return;
    }
    // Once a tab switch kept the field's state for the tab it left, the
    // field has the next tab's, whatever closes the powerbar before Settle()
    // does: BrowserView::SetFocusToLocationBar() for that tab, say.
    if (settle_requests_.Has(SettleRequest::kTabSwitched) &&
        mode != HideMode::kWindowClosing) {
      mode = HideMode::kTabSwitched;
    }
    phase_ = Phase::kClosed;
    settle_requests_.Clear();
    weak_factory_.InvalidateWeakPtrs();
    reveal_timer_.Stop();
    rows_update_timer_.Stop();
    autocomplete_observation_.Reset();
    press_monitor_.reset();
    PowerbarPanel* const panel = GetPanel();
    // The card goes as it was, the field and the rows in it, while the field
    // is the toolbar's again at once. The field left a hole in the card
    // before, for all of its way out.
    if (panel && mode != HideMode::kWindowClosing) {
      panel->FadeOutCopy();
    }
    LocationBarView* const location_bar =
        lease_ ? lease_->location_bar() : nullptr;
    const bool focus_page = mode == HideMode::kByUser && location_bar &&
                            IsFocusIn(*location_bar);
    // The tab switch gave the field the next tab's state already.
    if (location_bar && mode != HideMode::kTabSwitched) {
      if (OmniboxView* const omnibox = location_bar->GetOmniboxView()) {
        omnibox->RevertAll();
      }
    }
    if (lease_ && mode == HideMode::kWindowClosing) {
      lease_->set_window_closing();
    }
    lease_.reset();
    // The rows closed as the field's text was reverted, and the card's copy
    // has them.
    rows_.Clear(panel);
    if (panel) {
      panel->SetVisible(false);
    }
    if (focus_page && browser_view_->GetContentsView()) {
      browser_view_->GetContentsView()->RequestFocus();
    }
    RefreshZenModeReveal(*browser_view_);
  }

  // The suggestions opened, changed their height or closed (0).
  void SetPopupHeight(int height, bool field_focused) {
    if (is_open()) {
      Follow(rows_.SetPopupHeight(height, field_focused));
    }
  }

  // The suggestions' `rows` are to open: they go into the card, under the
  // field, and are drawn with it, in its layer. See HoldPowerbarRows().
  bool HoldRows(views::View& rows) {
    PowerbarPanel* const panel = GetPanel();
    if (!is_open() || !panel) {
      return false;
    }
    rows_.Hold(*panel, rows);
    return true;
  }

  // The rows the card holds show their first matches. A card that waited
  // for the sites comes in with them in it; in a card that is there, or still
  // coming in, they are at once.
  void ShowRows() {
    if (phase_ == Phase::kRevealing) {
      Reveal();
    }
  }

  // The rows closed, see PowerbarRows::Release().
  void ReleaseRows() {
    if (PowerbarPanel* const panel = GetPanel()) {
      Follow(rows_.Release(*panel, /*stays=*/is_open()));
    }
  }

  // The suggestions in the card changed, see DeferPowerbarRowsUpdate().
  bool DeferRowsUpdate(const views::View& rows, bool results_done) {
    if (!is_open() || !ArePowerbarRows(rows) || results_done) {
      rows_update_timer_.Stop();
      return false;
    }
    // The first wait counts, or keys faster than kRowsWait would keep the
    // rows as they were for as long as they come.
    if (!rows_update_timer_.IsRunning()) {
      rows_update_timer_.Start(FROM_HERE, kRowsWait, this,
                               &Powerbar::UpdateRows);
    }
    return true;
  }

  // Redraws the rows that DeferRowsUpdate() put off, from the results there
  // are now.
  void FlushRowsUpdate() {
    if (rows_update_timer_.IsRunning()) {
      UpdateRows();
    }
  }

  // The focus went somewhere else, or the window is no longer the active
  // one. Not within the focus change that tells of it.
  void OnAddressBlurred() { RequestSettle(SettleRequest::kBlurred); }

  // The field's state is being kept for the tab it leaves: closes the
  // powerbar after the tab switch, see ClosePowerbarOf().
  void OnTabSwitch() { RequestSettle(SettleRequest::kTabSwitched); }

  // views::ViewObserver:
  void OnViewBoundsChanged(views::View* observed_view) override {
    if (is_open()) {
      UpdateBounds();
    }
  }
  void OnViewIsDeleting(views::View* observed_view) override { TearDown(); }

  // views::WidgetObserver:
  void OnWidgetDestroying(views::Widget* widget) override { TearDown(); }

  // AutocompleteController::Observer, while the panel waits for the sites:
  void OnResultChanged(AutocompleteController* controller,
                       bool default_match_changed) override {
    // None are to come. Sites that came open their rows, which brings the
    // panel in (ShowRows()).
    if (phase_ == Phase::kRevealing && controller->done() &&
        controller->result().empty()) {
      Reveal();
    }
  }
  void OnControllerDestroying(AutocompleteController* controller) override {
    autocomplete_observation_.Reset();
  }

  // ui::EventObserver, for the window's mouse presses:
  void OnEvent(const ui::Event& event) override {
    const PowerbarPanel* const panel = GetPanel();
    if (!is_open() || !panel || !press_monitor_) {
      return;
    }
    // A press on a row opens the match of its line: the rows show the
    // results first.
    FlushRowsUpdate();
    // A press beside the panel closes it, also where nothing takes the focus
    // from the field: the tab strip, the window's border. Presses on the
    // suggestions are within its bounds: it is under all of them.
    gfx::Rect bounds = panel->GetPanelBounds();
    views::View::ConvertRectToScreen(panel, &bounds);
    if (!bounds.Contains(press_monitor_->GetLastMouseLocation())) {
      RequestSettle(SettleRequest::kClose);
    }
  }

 private:
  // What a posted Settle() is to look at: what happened since it was
  // posted. They are gathered for one task, which weighs them together.
  enum class SettleRequest {
    // The suggestions closed (or their height went to 0) with the focus in
    // the field, see PowerbarRows::State::kClosedPendingSettle.
    kRows,
    // The field lost the focus.
    kBlurred,
    // Escape, or a press beside the panel.
    kClose,
    // The field's state was kept for the tab it leaves.
    kTabSwitched,
  };
  using SettleRequests = base::EnumSet<SettleRequest,
                                       SettleRequest::kRows,
                                       SettleRequest::kTabSwitched>;

  PowerbarPanel* GetPanel() {
    return views::AsViewClass<PowerbarPanel>(panel_.view());
  }

  bool IsCompact() const {
    return browser_view_->GetProfile()->GetPrefs()->GetBoolean(
        kPowerbarCompactPref);
  }

  bool IsClassic() const {
    return browser_view_->GetProfile()->GetPrefs()->GetBoolean(
        kPowerbarClassicPref);
  }

  bool IsFieldFocused() const {
    const LocationBarView* const location_bar =
        lease_ ? lease_->location_bar() : nullptr;
    return location_bar && IsFocusIn(*location_bar);
  }

  // `request` is for a task later, which weighs it with whatever else asks
  // for one meanwhile: not within the event, focus change, popup update or
  // tab switch that asks for it, which the field is in the middle of.
  void RequestSettle(SettleRequest request) {
    if (!is_open()) {
      return;
    }
    const bool posted = !settle_requests_.empty();
    settle_requests_.Put(request);
    if (!posted) {
      base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE,
          base::BindOnce(&Powerbar::Settle, weak_factory_.GetWeakPtr()));
    }
  }

  // The powerbar closes, or stays and lets go of the rows that closed. A
  // tab switch closes it whatever else happened, keeping the next tab's
  // state in the field. So does Escape or a press beside the panel, which
  // may have closed the suggestions before the focus left the field (on the
  // user's KDE desktop): the card then fades out at their height with them
  // in it, not shrunk first (2026-12-12, "suggestions в павербаре пропадают
  // когда я кликаю мышкой вне павербара"). The focus gone closes it too.
  // Otherwise, with the focus in the field, nothing matched what is typed,
  // or the focus came back: in one frame the rows that closed go and the
  // card is as high as what is left in it. Hide() drops the task.
  void Settle() {
    const SettleRequests requests = std::exchange(settle_requests_, {});
    if (!is_open()) {
      return;
    }
    if (requests.Has(SettleRequest::kTabSwitched)) {
      Hide(HideMode::kTabSwitched);
      return;
    }
    if (requests.Has(SettleRequest::kClose)) {
      Hide(HideMode::kByUser);
      return;
    }
    if (!IsFieldFocused()) {
      if (requests.Has(SettleRequest::kBlurred)) {
        Hide(HideMode::kBlurred);
      }
      // Else the focus left without a word yet: that word closes it.
      return;
    }
    if (PowerbarPanel* const panel = GetPanel()) {
      Follow(rows_.Settle(*panel));
    }
  }

  // Does what a change of the rows asks for.
  void Follow(PowerbarRows::Followup followup) {
    switch (followup) {
      case PowerbarRows::Followup::kNone:
        break;
      case PowerbarRows::Followup::kResize:
        UpdateBounds();
        break;
      case PowerbarRows::Followup::kSettle:
        RequestSettle(SettleRequest::kRows);
        break;
    }
  }

  // Asks for the sites visited most, under the field that is still empty, and
  // brings the panel in: with them when their rows open (ShowRows()),
  // which it does at once when they are known, alone when none are to come
  // or they take longer than kSitesWait. The provider gives them to an empty
  // field alone, and none to a compact powerbar.
  void RequestSites() {
    LocationBarView* const location_bar =
        lease_ ? lease_->location_bar() : nullptr;
    const OmniboxView* const omnibox =
        location_bar ? location_bar->GetOmniboxView() : nullptr;
    OmniboxController* const controller =
        location_bar ? location_bar->GetOmniboxController() : nullptr;
    if (!is_open() || !omnibox || !controller || IsCompact()) {
      Reveal();
      return;
    }
    if (omnibox->GetText().empty()) {
      controller->edit_model()->StartZeroSuggestRequest(
          /*user_clobbered_permanent_text=*/true);
    }
    AutocompleteController* const autocomplete =
        controller->autocomplete_controller();
    if (phase_ != Phase::kRevealing || !autocomplete ||
        (autocomplete->done() && autocomplete->result().empty())) {
      Reveal();
      return;
    }
    autocomplete_observation_.Observe(autocomplete);
    reveal_timer_.Start(FROM_HERE, kSitesWait, this, &Powerbar::Reveal);
  }

  // Brings in the panel that waited for the sites, with them in it when they
  // came, alone when none are to come or they took too long.
  void Reveal() {
    reveal_timer_.Stop();
    autocomplete_observation_.Reset();
    if (phase_ != Phase::kRevealing) {
      return;
    }
    phase_ = Phase::kOpen;
    if (PowerbarPanel* const panel = GetPanel()) {
      panel->AnimateIn();
    }
  }

  void UpdateRows() {
    rows_update_timer_.Stop();
    LocationBarView* const location_bar =
        lease_ ? lease_->location_bar() : nullptr;
    if (OmniboxPopupView* const rows =
            location_bar ? location_bar->GetOmniboxPopupView() : nullptr) {
      rows->UpdatePopupAppearance();
    }
  }

  void UpdateBounds() {
    if (PowerbarPanel* const panel = GetPanel(); panel && browser_view_) {
      panel->SetBoundsInWindow(browser_view_->GetLocalBounds(),
                               rows_.popup_height());
    }
  }

  // The window is going: the field is the toolbar's again before the views
  // are destroyed, and nothing is watched any more.
  void TearDown() {
    Hide(HideMode::kWindowClosing);
    browser_view_observation_.Reset();
    widget_observation_.Reset();
    browser_view_ = nullptr;
  }

  raw_ptr<BrowserView> browser_view_;
  views::ViewTracker panel_;
  Phase phase_ = Phase::kClosed;
  // The address field in the panel; set while the powerbar is open.
  std::unique_ptr<PowerbarFieldLease> lease_;
  // The suggestions' rows in the panel.
  PowerbarRows rows_;
  // What the posted Settle() is to look at; empty while none is posted.
  SettleRequests settle_requests_;
  // Ends the wait for the sites, see RequestSites().
  base::OneShotTimer reveal_timer_;
  // Ends a wait of the rows for the providers, see DeferRowsUpdate().
  base::OneShotTimer rows_update_timer_;
  // Says meanwhile when no sites are to come.
  base::ScopedObservation<AutocompleteController,
                          AutocompleteController::Observer>
      autocomplete_observation_{this};
  std::unique_ptr<views::EventMonitor> press_monitor_;
  base::ScopedObservation<views::View, views::ViewObserver>
      browser_view_observation_{this};
  base::ScopedObservation<views::Widget, views::WidgetObserver>
      widget_observation_{this};
  // For Settle(); a close drops it.
  base::WeakPtrFactory<Powerbar> weak_factory_{this};
};

namespace {

DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(Powerbar, kPowerbarKey)

BrowserView* GetBrowserView(const LocationBarView& location_bar) {
  const views::Widget* const widget = location_bar.GetWidget();
  return widget && widget->GetNativeWindow()
             ? BrowserView::GetBrowserViewForNativeWindow(
                   widget->GetNativeWindow())
             : nullptr;
}

Powerbar* GetPowerbar(const BrowserView* browser_view) {
  return browser_view ? browser_view->GetProperty(kPowerbarKey) : nullptr;
}

}  // namespace

bool ShowPowerbar(BrowserWindowInterface* browser) {
  BrowserView* const browser_view =
      BrowserView::GetBrowserViewForBrowser(browser);
  if (!browser_view || !browser_view->GetWidget()) {
    return false;
  }
  Powerbar* powerbar = GetPowerbar(browser_view);
  if (!powerbar) {
    browser_view->SetProperty(kPowerbarKey,
                              std::make_unique<Powerbar>(*browser_view));
    powerbar = GetPowerbar(browser_view);
  }
  return powerbar->Show();
}

void NewTabFromUser(BrowserWindowInterface* browser, NewTabTypes context) {
  // With no tab there is nothing for the powerbar to be over.
  if (browser->GetTabStripModel()->GetActiveWebContents() &&
      ShowPowerbar(browser)) {
    return;
  }
  chrome::NewTab(browser, context);
}

void HidePowerbar(BrowserView& browser_view) {
  if (Powerbar* const powerbar = GetPowerbar(&browser_view)) {
    powerbar->Hide(Powerbar::HideMode::kByUser);
  }
}

bool IsPowerbarOpen(const BrowserView& browser_view) {
  const Powerbar* const powerbar = GetPowerbar(&browser_view);
  return powerbar && powerbar->is_open();
}

bool TakePowerbarNavigation(BrowserWindowInterface* browser) {
  Powerbar* const powerbar =
      GetPowerbar(BrowserView::GetBrowserViewForBrowser(browser));
  if (!powerbar || !powerbar->is_open()) {
    return false;
  }
  powerbar->Hide(Powerbar::HideMode::kByUser);
  return true;
}

void OnPowerbarAddressBlurred(LocationBarView& location_bar) {
  if (!IsInPowerbar(location_bar)) {
    return;
  }
  if (Powerbar* const powerbar = GetPowerbar(GetBrowserView(location_bar))) {
    powerbar->OnAddressBlurred();
  }
}

void ClosePowerbarOf(LocationBarView& location_bar) {
  if (!IsInPowerbar(location_bar)) {
    return;
  }
  if (Powerbar* const powerbar = GetPowerbar(GetBrowserView(location_bar))) {
    powerbar->OnTabSwitch();
  }
}

void OnPowerbarPopupBounds(LocationBarView& location_bar,
                           const gfx::Rect& bounds) {
  if (!IsInPowerbar(location_bar)) {
    return;
  }
  if (Powerbar* const powerbar = GetPowerbar(GetBrowserView(location_bar))) {
    powerbar->SetPopupHeight(bounds.height(), IsFocusIn(location_bar));
  }
}

bool HoldPowerbarRows(LocationBarView& location_bar, views::View& rows) {
  if (!IsInPowerbar(location_bar)) {
    return false;
  }
  Powerbar* const powerbar = GetPowerbar(GetBrowserView(location_bar));
  return powerbar && powerbar->HoldRows(rows);
}

void ShowPowerbarRows(LocationBarView& location_bar) {
  if (Powerbar* const powerbar = GetPowerbar(GetBrowserView(location_bar))) {
    powerbar->ShowRows();
  }
}

void ReleasePowerbarRows(LocationBarView& location_bar, views::View& rows) {
  if (!PowerbarRows::MarkClosed(rows)) {
    return;
  }
  // The field may be back in the toolbar.
  if (Powerbar* const powerbar = GetPowerbar(GetBrowserView(location_bar))) {
    powerbar->ReleaseRows();
  }
}

bool DeferPowerbarRowsUpdate(LocationBarView& location_bar,
                             views::View& rows,
                             bool results_done) {
  Powerbar* const powerbar = GetPowerbar(GetBrowserView(location_bar));
  return powerbar && powerbar->DeferRowsUpdate(rows, results_done);
}

void FlushPowerbarRowsUpdate(LocationBarView& location_bar) {
  if (Powerbar* const powerbar = GetPowerbar(GetBrowserView(location_bar))) {
    powerbar->FlushRowsUpdate();
  }
}

bool IsInPowerbar(const LocationBarView& location_bar) {
  return views::IsViewClass<PowerbarPanel>(location_bar.parent());
}

bool HasPowerbarFieldLook(const LocationBarView& location_bar) {
  const PowerbarPanel* const panel =
      views::AsViewClass<PowerbarPanel>(location_bar.parent());
  return panel && !panel->classic();
}

gfx::FontList GetPowerbarFieldFont(const LocationBarView& location_bar,
                                   const gfx::FontList& font_list) {
  if (!HasPowerbarFieldLook(location_bar)) {
    return font_list;
  }
  return font_list.DeriveWithSizeDelta(kFieldFontSize -
                                       font_list.GetFontSize());
}

float GetPowerbarFieldTopRadius(const LocationBarView& location_bar) {
  const PowerbarPanel* const panel =
      views::AsViewClass<PowerbarPanel>(location_bar.parent());
  return panel ? panel->GetRadius() : 0;
}

int GetPowerbarFieldPadding(const LocationBarView& location_bar) {
  const PowerbarPanel* const panel =
      views::AsViewClass<PowerbarPanel>(location_bar.parent());
  return panel ? panel->GetFieldPadding() : 0;
}

void FitPowerbarFieldLayout(const LocationBarView& location_bar,
                            bool leading_decoration,
                            int& text_left,
                            int& text_right,
                            int& vertical_padding) {
  if (!HasPowerbarFieldLook(location_bar)) {
    return;
  }
  const gfx::Rect card =
      views::AsViewClass<PowerbarPanel>(location_bar.parent())
          ->GetPanelBounds();
  if (!leading_decoration) {
    text_left = PowerbarPanel::kTextInset - (location_bar.x() - card.x());
  }
  text_right =
      PowerbarPanel::kTextInset - (card.right() - location_bar.bounds().right());
  vertical_padding =
      std::max(0, (location_bar.height() - kFieldTextBandHeight) / 2);
}

int GetPowerbarRowsTop(const LocationBarView& location_bar) {
  const PowerbarPanel* const panel =
      views::AsViewClass<PowerbarPanel>(location_bar.parent());
  return panel ? panel->GetRowsTop() : 0;
}

views::View* GetPowerbarPlaceholder(const views::View& parent) {
  for (views::View* const child : parent.children()) {
    if (views::IsViewClass<PowerbarPlaceholder>(child)) {
      return child;
    }
  }
  return nullptr;
}

}  // namespace zelium
