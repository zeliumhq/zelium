// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/frame/zelium/tab_cycler.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/raw_ref.h"
#include "base/scoped_observation.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/essentials/essentials_util.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model_delegate.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "chrome/browser/ui/tabs/workspaces/workspace_model.h"
#include "chrome/browser/ui/thumbnails/thumbnail_tab_helper.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/zelium/browser_overlays.h"
#include "chrome/browser/ui/views/frame/zelium/powerbar.h"
#include "chrome/browser/ui/views/frame/zelium/tab_cycle_preview.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/class_property.h"
#include "ui/events/event.h"
#include "ui/events/event_constants.h"
#include "ui/events/event_observer.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/point_conversions.h"
#include "ui/views/event_monitor.h"
#include "ui/views/view.h"
#include "ui/views/view_tracker.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_observer.h"

#if defined(USE_AURA)
#include "ui/aura/window.h"
#include "ui/aura/window_event_dispatcher.h"
#include "ui/aura/window_tree_host.h"
#endif

namespace zelium {
class TabCycler;
}  // namespace zelium

DEFINE_UI_CLASS_PROPERTY_TYPE(zelium::TabCycler*)

namespace zelium {

namespace {

// A quick Ctrl+Tab switches without the preview flashing up: it comes when
// Ctrl is still held this long after the first press, or with the second.
constexpr base::TimeDelta kPreviewDelay = base::Milliseconds(150);

// The tabs of `model` that Ctrl+Tab goes through, in the order they were last
// used: the active tab first, then the others from the one seen last. A tab
// opened in the background was never seen and counts from when it was opened
// (WebContents::GetLastActiveTimeTicks()), so a link opened with a middle
// click is next. Hibernated Essentials and the tabs of other workspaces are
// left out, as Helium's cycling leaves them out.
std::vector<tabs::TabInterface*> GetCycleOrder(const TabStripModel& model) {
  const int active = model.active_index();
  std::vector<int> indices;
  for (int i = 0; i < model.count(); ++i) {
    indices.push_back(i);
  }
  EraseSkippedTabs(model, indices);
  std::erase_if(indices, [&model, active](int i) {
    return i != active && IsHiddenByWorkspace(model, i);
  });
  // Upstream sets the time when a tab is shown, not when it is left: the
  // active tab may be older than a tab opened since, and has to be put first
  // by hand.
  std::ranges::stable_sort(indices, [&model, active](int a, int b) {
    if ((a == active) != (b == active)) {
      return a == active;
    }
    return model.GetWebContentsAt(a)->GetLastActiveTimeTicks() >
           model.GetWebContentsAt(b)->GetLastActiveTimeTicks();
  });
  std::vector<tabs::TabInterface*> tabs;
  for (int i : indices) {
    tabs.push_back(model.GetTabAtIndex(i));
  }
  return tabs;
}

// Whether Ctrl is held for the press: false when the window is dispatching
// another event than a key with Ctrl, such as the key of a shortcut remapped
// to one without Ctrl. A press the window isn't dispatching (one that came
// back from the page, or out of an input method) is taken to be Ctrl+Tab:
// TabCycler::OnEvent() ends a cycle at the first key without Ctrl. Without
// aura the window's event is out of reach, and every press is taken so.
bool IsCtrlHeld(const views::Widget& widget) {
#if defined(USE_AURA)
  const gfx::NativeWindow window = widget.GetNativeWindow();
  aura::WindowTreeHost* const host = window ? window->GetHost() : nullptr;
  const ui::Event* const event =
      host && host->dispatcher() ? host->dispatcher()->current_event()
                                 : nullptr;
  return !event ||
         (event->IsKeyEvent() && (event->flags() & ui::EF_CONTROL_DOWN));
#else
  return true;
#endif
}

}  // namespace

// The cycle of one window: from the first Ctrl+Tab to Ctrl's release. Owned
// by the browser view (kTabCyclerKey), made with the window's first cycle.
class TabCycler : public ui::EventObserver,
                  public views::WidgetObserver,
                  public TabStripModelObserver {
 public:
  explicit TabCycler(BrowserView& browser_view)
      : browser_view_(browser_view) {}
  TabCycler(const TabCycler&) = delete;
  TabCycler& operator=(const TabCycler&) = delete;
  ~TabCycler() override { Stop(); }

  void Cycle(TabStripModel& model,
             bool forward,
             TabStripUserGestureDetails detail) {
    if (!model_) {
      std::vector<tabs::TabInterface*> tabs = GetCycleOrder(model);
      if (tabs.size() < 2) {
        return;
      }
      views::Widget* const widget = browser_view_->GetWidget();
      if (!widget || !widget->GetNativeWindow() || !IsCtrlHeld(*widget)) {
        // Nothing to hold: the previous tab, or the one before the last with
        // Shift.
        Activate(model, forward ? tabs[1] : tabs.back(), detail);
        return;
      }
      Start(model, *widget, std::move(tabs));
    }
    const size_t count = tabs_.size();
    selected_ = forward ? (selected_ + 1) % count : (selected_ + count - 1) % count;
    detail_ = detail;
    if (++presses_ > 1) {
      ShowPreview();
    }
    UpdatePreview();
  }

 private:
  void Start(TabStripModel& model,
             views::Widget& widget,
             std::vector<tabs::TabInterface*> tabs) {
    // Over the page in the powerbar's place: the powerbar goes as it would
    // with the tab switch.
    HidePowerbar(*browser_view_);
    model_ = &model;
    model.AddObserver(this);
    for (tabs::TabInterface* const tab : tabs) {
      tabs_.push_back(tab->GetHandle());
    }
    selected_ = 0;
    presses_ = 0;
    // The preview of the page in sight is the one taken when it was last
    // left: a new one, before the preview shows.
    if (ThumbnailTabHelper* const thumbnails =
            ThumbnailTabHelper::From(tabs.front())) {
      thumbnails->CaptureThumbnailOnTabBackgrounded();
    }
    monitor_ = views::EventMonitor::CreateWindowMonitor(
        this, widget.GetNativeWindow(),
        {ui::EventType::kKeyPressed, ui::EventType::kKeyReleased,
         ui::EventType::kMousePressed});
    widget_observation_.Observe(&widget);
    preview_timer_.Start(FROM_HERE, kPreviewDelay,
                         base::BindOnce(&TabCycler::ShowPreview,
                                        base::Unretained(this)));
  }

  // Ends the cycle without a switch. The preview fades.
  void Stop() {
    preview_timer_.Stop();
    monitor_.reset();
    widget_observation_.Reset();
    if (model_) {
      model_->RemoveObserver(this);
      model_ = nullptr;
    }
    tabs_.clear();
    detail_.reset();
    if (auto* const preview =
            static_cast<TabCyclePreview*>(preview_.view())) {
      preview->AnimateOut();
    }
  }

  // Ends the cycle in `tab`, the selected one unless a click chose another.
  void Commit(tabs::TabInterface* tab) {
    TabStripModel* const model = model_;
    const std::optional<TabStripUserGestureDetails> detail = detail_;
    Stop();
    if (model && tab && detail) {
      Activate(*model, tab, *detail);
    }
  }

  tabs::TabInterface* GetSelected() const {
    return selected_ < tabs_.size() ? tabs_[selected_].Get() : nullptr;
  }

  static void Activate(TabStripModel& model,
                       tabs::TabInterface* tab,
                       TabStripUserGestureDetails detail) {
    const int index = model.GetIndexOfTab(tab);
    if (index != TabStripModel::kNoTab && index != model.active_index()) {
      model.ActivateTabAt(index, detail);
    }
  }

  void ShowPreview() {
    preview_timer_.Stop();
    if (!model_) {
      return;
    }
    auto* preview = static_cast<TabCyclePreview*>(preview_.view());
    if (!preview) {
      preview = browser_view_->AddChildView(
          std::make_unique<TabCyclePreview>(base::BindRepeating(
              &TabCycler::Commit, base::Unretained(this))));
      SetBrowserOverlayRole(*preview, BrowserOverlayRole::kTabCyclePreview);
      preview_.SetView(preview);
    } else if (preview->IsShown()) {
      return;
    }
    RestackBrowserOverlays(*browser_view_);
    preview->Clear();
    UpdatePreview(/*force=*/true);
    preview->AnimateIn();
  }

  // Shows the tabs and the selection in a preview that is up, or one about to
  // come (`force`).
  void UpdatePreview(bool force = false) {
    auto* const preview = static_cast<TabCyclePreview*>(preview_.view());
    if (!preview || !model_ || (!force && !preview->IsShown())) {
      return;
    }
    std::vector<tabs::TabInterface*> tabs;
    size_t selected = 0;
    for (size_t i = 0; i < tabs_.size(); ++i) {
      if (tabs::TabInterface* const tab = tabs_[i].Get()) {
        if (i == selected_) {
          selected = tabs.size();
        }
        tabs.push_back(tab);
      }
    }
    preview->Update(tabs, selected, browser_view_->GetLocalBounds());
  }

  // ui::EventObserver:
  void OnEvent(const ui::Event& event) override {
    if (event.IsKeyEvent()) {
      const ui::KeyboardCode key = event.AsKeyEvent()->key_code();
      if (event.type() == ui::EventType::kKeyPressed &&
          key == ui::VKEY_ESCAPE) {
        Stop();
      } else if (key == ui::VKEY_CONTROL
                     ? event.type() == ui::EventType::kKeyReleased
                     : !(event.flags() & ui::EF_CONTROL_DOWN)) {
        // Ctrl was let go, or a key without it says so when its release
        // went elsewhere.
        Commit(GetSelected());
      }
      return;
    }
    if (event.type() == ui::EventType::kMousePressed &&
        event.IsLocatedEvent()) {
      // A press on the card is the card's: it picks a tab. Anywhere else it
      // ends the cycle where it began. The monitor gives the root location in
      // screen coordinates (aura::Env's EventObserverAdapter); without aura
      // the event has it in the window, and the monitor has the pointer's.
      auto* const preview = static_cast<TabCyclePreview*>(preview_.view());
#if defined(USE_AURA)
      gfx::Point point =
          gfx::ToFlooredPoint(event.AsLocatedEvent()->root_location_f());
#else
      gfx::Point point = monitor_->GetLastMouseLocation();
#endif
      if (preview) {
        views::View::ConvertPointFromScreen(preview, &point);
      }
      if (!preview || !preview->IsInCard(point)) {
        Stop();
      }
    }
  }

  // views::WidgetObserver:
  void OnWidgetActivationChanged(views::Widget* widget, bool active) override {
    // Ctrl's release goes to another window now.
    if (!active) {
      Stop();
    }
  }
  void OnWidgetDestroying(views::Widget* widget) override { Stop(); }

  // TabStripModelObserver:
  void OnTabStripModelChanged(TabStripModel* model,
                              const TabStripModelChange& change,
                              const TabStripSelectionChange& selection) override {
    // Another tab was activated by something else than the cycle, such as a
    // workspace switch: the order the cycle began with is stale.
    if (selection.active_tab_changed() &&
        change.type() != TabStripModelChange::kRemoved) {
      Stop();
      return;
    }
    if (change.type() != TabStripModelChange::kRemoved) {
      return;
    }
    // A tab that closed or left the window leaves the cycle.
    const tabs::TabInterface* const selected = GetSelected();
    std::erase_if(tabs_, [model](const tabs::TabHandle& handle) {
      const tabs::TabInterface* const tab = handle.Get();
      return !tab || model->GetIndexOfTab(tab) == TabStripModel::kNoTab;
    });
    if (tabs_.size() < 2) {
      Stop();
      return;
    }
    const auto still = std::ranges::find_if(
        tabs_, [selected](const tabs::TabHandle& handle) {
          return handle.Get() == selected;
        });
    selected_ = still != tabs_.end()
                    ? static_cast<size_t>(still - tabs_.begin())
                    : std::min(selected_, tabs_.size() - 1);
    UpdatePreview();
  }
  void OnTabStripModelDestroyed(TabStripModel* model) override {
    model_ = nullptr;
    Stop();
  }

  const raw_ref<BrowserView> browser_view_;
  // The window's tabs while a cycle is on, null otherwise.
  raw_ptr<TabStripModel> model_ = nullptr;
  // The tabs of the cycle in their order, from GetCycleOrder() as it began.
  std::vector<tabs::TabHandle> tabs_;
  size_t selected_ = 0;
  // Presses of Ctrl+Tab in this cycle.
  int presses_ = 0;
  // Of the last press, for the switch.
  std::optional<TabStripUserGestureDetails> detail_;
  std::unique_ptr<views::EventMonitor> monitor_;
  base::ScopedObservation<views::Widget, views::WidgetObserver>
      widget_observation_{this};
  base::OneShotTimer preview_timer_;
  views::ViewTracker preview_;
};

namespace {

DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(TabCycler, kTabCyclerKey)

}  // namespace

bool CycleTabs(TabStripModel& model,
               bool forward,
               TabStripUserGestureDetails detail) {
  TabStripModelDelegate* const delegate = model.delegate();
  BrowserView* const browser_view =
      delegate ? BrowserView::GetBrowserViewForBrowser(
                     delegate->GetBrowserWindowInterface())
               : nullptr;
  if (!browser_view) {
    return false;
  }
  TabCycler* cycler = browser_view->GetProperty(kTabCyclerKey);
  if (!cycler) {
    browser_view->SetProperty(kTabCyclerKey,
                              std::make_unique<TabCycler>(*browser_view));
    cycler = browser_view->GetProperty(kTabCyclerKey);
  }
  cycler->Cycle(model, forward, detail);
  return true;
}

}  // namespace zelium
