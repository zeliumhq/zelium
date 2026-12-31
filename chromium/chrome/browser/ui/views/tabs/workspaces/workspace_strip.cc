// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

// The entry points of workspace_strip.h that find the strip by its
// TabStripModel, and WorkspaceStrip's lifecycle, the workspaces' pages in the
// unpinned container, their menu and the creation of a workspace. The strip's
// other parts are listed in workspace_strip_internal.h.

#include "chrome/browser/ui/views/tabs/workspaces/workspace_strip.h"

#include <algorithm>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/location.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/scoped_observation.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/single_thread_task_runner.h"
#include "base/time/time.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model_delegate.h"
#include "chrome/browser/ui/tabs/workspaces/empty_tab.h"
#include "chrome/browser/ui/tabs/workspaces/workspace_model.h"
#include "chrome/browser/ui/tabs/zelium/workspace_prefs.h"
#include "chrome/browser/ui/views/frame/vertical_tab_strip_region_view.h"
#include "chrome/browser/ui/views/frame/zelium/media_player.h"
#include "chrome/browser/ui/views/frame/zelium/sidebar_toolbar.h"
#include "chrome/browser/ui/views/frame/zelium/tab_rows.h"
#include "chrome/browser/ui/views/frame/zelium/workspace_switcher.h"
#include "chrome/browser/ui/views/tabs/common/tab_strip_view.h"
#include "chrome/browser/ui/views/tabs/common/unpinned_tab_container_view.h"
#include "chrome/browser/ui/views/tabs/workspaces/pin_reset_button.h"
#include "chrome/browser/ui/views/tabs/workspaces/workspace_menu.h"
#include "chrome/browser/ui/views/tabs/workspaces/workspace_strip_internal.h"
#include "chrome/browser/ui/views/tabs/workspaces/workspace_strip_views.h"
#include "chrome/common/pref_names.h"
#include "chrome/grit/zelium_strings.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "ui/base/class_property.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/mojom/menu_source_type.mojom.h"
#include "ui/events/event.h"
#include "ui/events/event_handler.h"
#include "ui/events/event_target.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/slide_animation.h"
#include "ui/gfx/animation/tween.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/point.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/view.h"
#include "ui/views/view_observer.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"
#include "url/gurl.h"

#if defined(USE_AURA)
#include "ui/aura/window.h"
#include "ui/aura/window_observer.h"
#else
#include "ui/events/event_observer.h"
#include "ui/gfx/native_ui_types.h"
#include "ui/views/event_monitor.h"
#endif

namespace zelium::workspace_strip_internal {

#if defined(USE_AURA)
// Runs `on_press` at every mouse press or touch in the window of `view`, the
// page's included, before anything in the window sees it.
class WindowPressWatcher : public ui::EventHandler,
                           public views::ViewObserver,
                           public aura::WindowObserver {
 public:
  WindowPressWatcher(views::View* view, base::RepeatingClosure on_press)
      : view_(view), on_press_(std::move(on_press)) {
    view_observation_.Observe(view);
    Attach();
  }
  WindowPressWatcher(const WindowPressWatcher&) = delete;
  WindowPressWatcher& operator=(const WindowPressWatcher&) = delete;
  ~WindowPressWatcher() override { Detach(); }

  // ui::EventHandler:
  void OnMouseEvent(ui::MouseEvent* event) override {
    if (event->type() == ui::EventType::kMousePressed) {
      on_press_.Run();
    }
  }
  void OnTouchEvent(ui::TouchEvent* event) override {
    if (event->type() == ui::EventType::kTouchPressed) {
      on_press_.Run();
    }
  }

  // views::ViewObserver:
  void OnViewAddedToWidget(views::View* view) override { Attach(); }
  void OnViewRemovedFromWidget(views::View* view) override { Detach(); }
  void OnViewIsDeleting(views::View* view) override {
    Detach();
    view_observation_.Reset();
  }

  // aura::WindowObserver:
  void OnWindowDestroying(aura::Window* window) override { Detach(); }

 private:
  void Attach() {
    views::Widget* const widget = view_->GetWidget();
    aura::Window* const window = widget ? widget->GetNativeView() : nullptr;
    if (window == window_) {
      return;
    }
    Detach();
    if (!window) {
      return;
    }
    window_ = window;
    window_->AddPreTargetHandler(this, ui::EventTarget::Priority::kSystem);
    window_observation_.Observe(window_);
  }

  void Detach() {
    if (!window_) {
      return;
    }
    window_->RemovePreTargetHandler(this);
    window_observation_.Reset();
    window_ = nullptr;
  }

  const raw_ptr<views::View> view_;
  base::RepeatingClosure on_press_;
  raw_ptr<aura::Window> window_ = nullptr;
  base::ScopedObservation<views::View, views::ViewObserver> view_observation_{
      this};
  base::ScopedObservation<aura::Window, aura::WindowObserver>
      window_observation_{this};
};
#else
// Runs `on_press` at every mouse press in the window of `view`, the page's
// included, before anything in the window sees it. An event monitor sees the
// window's events where there is no aura window to put a handler on.
class WindowPressWatcher : public ui::EventObserver,
                           public views::ViewObserver {
 public:
  WindowPressWatcher(views::View* view, base::RepeatingClosure on_press)
      : view_(view), on_press_(std::move(on_press)) {
    view_observation_.Observe(view);
    Attach();
  }
  WindowPressWatcher(const WindowPressWatcher&) = delete;
  WindowPressWatcher& operator=(const WindowPressWatcher&) = delete;
  ~WindowPressWatcher() override = default;

  // ui::EventObserver:
  void OnEvent(const ui::Event& event) override { on_press_.Run(); }

  // views::ViewObserver:
  void OnViewAddedToWidget(views::View* view) override { Attach(); }
  void OnViewRemovedFromWidget(views::View* view) override { Detach(); }
  void OnViewIsDeleting(views::View* view) override {
    Detach();
    view_observation_.Reset();
  }

 private:
  void Attach() {
    views::Widget* const widget = view_->GetWidget();
    const gfx::NativeWindow window =
        widget ? widget->GetNativeWindow() : gfx::NativeWindow();
    if (window == window_) {
      return;
    }
    Detach();
    if (!window) {
      return;
    }
    window_ = window;
    monitor_ = views::EventMonitor::CreateWindowMonitor(
        this, window_, {ui::EventType::kMousePressed});
  }

  void Detach() {
    monitor_.reset();
    window_ = gfx::NativeWindow();
  }

  const raw_ptr<views::View> view_;
  base::RepeatingClosure on_press_;
  gfx::NativeWindow window_;
  std::unique_ptr<views::EventMonitor> monitor_;
  base::ScopedObservation<views::View, views::ViewObserver> view_observation_{
      this};
};
#endif

}  // namespace zelium::workspace_strip_internal

DEFINE_UI_CLASS_PROPERTY_TYPE(zelium::WorkspaceStrip*)

namespace zelium {

using workspace_strip_internal::DisableSubpixelText;
using workspace_strip_internal::kFoldDuration;
using workspace_strip_internal::WindowPressWatcher;
using workspace_strip_internal::WorkspaceCreationForm;
using workspace_strip_internal::WorkspaceHeader;
using workspace_strip_internal::WorkspaceLine;
using workspace_strip_internal::WorkspaceNewTabRow;

namespace {

// What the creation form leaves above the toolbar's rows at the strip's foot
// (the foot, and the row above it when that shows).
constexpr int kFormFootGap = 6;
// Zen's switch: a spring without bounce over 250 ms.
constexpr base::TimeDelta kSwitchDuration = base::Milliseconds(250);

DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(WorkspaceStrip, kWorkspaceStripKey)

std::map<const TabStripModel*, WorkspaceStrip*>& Strips() {
  static base::NoDestructor<std::map<const TabStripModel*, WorkspaceStrip*>>
      strips;
  return *strips;
}

}  // namespace

WorkspaceStrip::WorkspaceStrip(
    views::View* tab_strip_view,
    TabStripModel* model,
    TabStripCollectionController* collection_controller)
    : AnimationDelegateViews(tab_strip_view),
      tab_strip_view_(tab_strip_view),
      tab_strip_model_(model),
      collection_controller_(collection_controller) {
  Strips()[model] = this;
  press_watcher_ = std::make_unique<WindowPressWatcher>(
      tab_strip_view, base::BindRepeating(&WorkspaceStrip::Settle,
                                          weak_factory_.GetWeakPtr()));
  slide_.SetSlideDuration(
      gfx::Animation::RichAnimationDuration(kSwitchDuration));
  slide_.SetTweenType(gfx::Tween::LINEAR);
  fold_.SetSlideDuration(
      gfx::Animation::RichAnimationDuration(kFoldDuration));
  fold_.SetTweenType(gfx::Tween::LINEAR);
  if (WorkspaceModel* const workspaces = WorkspaceModel::ForModel(model)) {
    Attach(workspaces);
  } else {
    created_subscription_ =
        WorkspaceModel::RegisterCreatedCallback(base::BindRepeating(
            &WorkspaceStrip::OnModelCreated, base::Unretained(this)));
  }
  // The "New Tab" rows: shown with Helium's New tab switch, and over or
  // under the tabs (docs/workspaces.md).
  if (model && model->profile()) {
    PrefService* const prefs = model->profile()->GetPrefs();
    const auto relayout = base::BindRepeating(
        [](WorkspaceStrip* strip) {
          if (UnpinnedTabContainerView* const container =
                  strip->GetContainer()) {
            container->InvalidateLayout();
          }
        },
        base::Unretained(this));
    show_new_tab_.Init(prefs::kShowDynamicNewTabButton, prefs, relayout);
    new_tab_at_bottom_.Init(kNewTabAtBottomPref, prefs, relayout);
  }
}

WorkspaceStrip::~WorkspaceStrip() {
  FinishFold(/*relayout=*/false);
  ReleaseSlidingRows();
  if (auto it = Strips().find(tab_strip_model_.get());
      it != Strips().end() && it->second == this) {
    Strips().erase(it);
  }
  if (region_) {
    region_->RemovePreTargetHandler(this);
  }
  if (model_) {
    model_->RemoveObserver(this);
  }
}

// static
WorkspaceStrip* WorkspaceStrip::For(const views::View* view) {
  for (; view; view = view->parent()) {
    if (WorkspaceStrip* const strip = view->GetProperty(kWorkspaceStripKey)) {
      return strip;
    }
  }
  return nullptr;
}

BrowserWindowInterface* WorkspaceStrip::browser() {
  return tab_strip_model_->delegate()->GetBrowserWindowInterface();
}

WorkspaceStrip::Page* WorkspaceStrip::FindPage(const std::string& id) {
  auto it = pages_.find(id);
  return it == pages_.end() ? nullptr : &it->second;
}

void WorkspaceStrip::EnsurePages() {
  UnpinnedTabContainerView* const container = GetContainer();
  if (!model_ || !container) {
    return;
  }
  std::map<std::string, Page> pages;
  for (const Workspace& workspace : model_->workspaces()) {
    auto it = pages_.find(workspace.id);
    Page page;
    if (it != pages_.end() && it->second.header &&
        it->second.header->parent() == container) {
      page = it->second;
    } else {
      page.header = container->AddChildView(
          std::make_unique<WorkspaceHeader>(this, workspace.id));
      page.line =
          container->AddChildView(std::make_unique<WorkspaceLine>());
      auto new_tab = std::make_unique<WorkspaceNewTabRow>(
          browser(), tab_strip_model_->profile()->GetPrefs());
      StyleNewTabRow(*new_tab);
      DisableSubpixelText(new_tab.get());
      new_tab->SetText(
          l10n_util::GetStringUTF16(IDS_ZELIUM_WORKSPACE_NEW_TAB));
      page.new_tab = container->AddChildView(std::move(new_tab));
    }
    page.header->Update(workspace, model_->HasPinnedTabs(workspace.id));
    if (workspace.id == creating_id_ && !page.form) {
      page.form = container->AddChildView(
          std::make_unique<WorkspaceCreationForm>(this, workspace.id));
    } else if (workspace.id != creating_id_ && page.form) {
      container->RemoveChildViewT(page.form.get());
      page.form = nullptr;
    }
    if (page.form) {
      page.form->UpdateIcon(workspace.icon);
    }
    pages[workspace.id] = page;
  }
  for (auto& [id, page] : pages_) {
    if (!pages.contains(id) && page.header &&
        page.header->parent() == container) {
      container->RemoveChildViewT(page.header.get());
      container->RemoveChildViewT(page.line.get());
      container->RemoveChildViewT(page.new_tab.get());
      if (page.form) {
        container->RemoveChildViewT(page.form.get());
      }
    }
  }
  pages_ = std::move(pages);
  container->InvalidateLayout();
}

void WorkspaceStrip::SchedulePages() {
  if (pages_scheduled_) {
    return;
  }
  pages_scheduled_ = true;
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(
                     [](base::WeakPtr<WorkspaceStrip> self) {
                       if (self) {
                         self->pages_scheduled_ = false;
                         self->EnsurePages();
                       }
                     },
                     weak_factory_.GetWeakPtr()));
}

void WorkspaceStrip::ShowMenu(const std::string& id,
                              views::View* anchor,
                              const gfx::Point& point,
                              ui::mojom::MenuSourceType source_type,
                              bool from_header) {
  if (!model_) {
    return;
  }
  ShowWorkspaceMenu(*model_, id, anchor, point, source_type, from_header,
                    base::BindRepeating(&WorkspaceStrip::StartRename,
                                        weak_factory_.GetWeakPtr()),
                    base::BindRepeating(&WorkspaceStrip::StartCreation,
                                        weak_factory_.GetWeakPtr()));
}

void WorkspaceStrip::StartCreation() {
  if (!model_) {
    return;
  }
  if (!creating_id_.empty()) {
    if (Page* const page = FindPage(creating_id_); page && page->form) {
      page->form->Focus();
    }
    return;
  }
  previous_id_ = model_->active_id();
  const std::string id = model_->CreateWorkspace(
      l10n_util::GetStringUTF8(IDS_ZELIUM_WORKSPACE_DEFAULT_NAME),
      std::string(), /*open_tab=*/false);
  if (id.empty()) {
    return;
  }
  creating_id_ = id;
  EnsurePages();
  if (Page* const page = FindPage(id); page && page->form) {
    page->form->Focus();
  }
}

void WorkspaceStrip::FinishCreation(const std::u16string& name) {
  if (creating_id_.empty() || !model_) {
    return;
  }
  const std::string id = std::exchange(creating_id_, std::string());
  model_->Rename(id, base::UTF16ToUTF8(name));
  EnsurePages();
  if (model_->active_id() != id) {
    return;
  }
  if (model_->HasUnpinnedTabs() || model_->HasPinnedTabs(id)) {
    // Keep a tab opened during creation.
    model_->Activate(id);
  } else if (!ShowEmptyTab(*model_->model())) {
    model_->model()->delegate()->AddTabAt(GURL(), -1, /*foreground=*/true);
  }
}

void WorkspaceStrip::CancelCreation(bool switch_back) {
  if (creating_id_.empty() || !model_) {
    return;
  }
  const std::string id = std::exchange(creating_id_, std::string());
  // The form slides out with its column, then goes.
  pages_after_slide_ = true;
  if (switch_back) {
    if (model_->Find(previous_id_)) {
      model_->Activate(previous_id_);
    }
    if (!slide_.is_animating()) {
      FlushPagesAfterSlide();
    }
  }
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE,
      base::BindOnce(
          [](base::WeakPtr<WorkspaceModel> model, std::string id) {
            if (model && model->active_id() != id) {
              model->DeleteWorkspaceIfEmpty(id);
            }
          },
          model_, id),
      kSwitchDuration + base::Milliseconds(50));
}

int WorkspaceStrip::GetViewportHeight() const {
  const auto* const strip = views::AsViewClass<TabStripView>(tab_strip_view_);
  const views::ScrollView* const scroll =
      strip ? strip->unpinned_tabs_scroll_view() : nullptr;
  if (!scroll || !region_) {
    return 0;
  }
  gfx::Point origin;
  views::View::ConvertPointToTarget(scroll, region_, &origin);
  std::optional<int> bottom = GetWorkspaceFootTop(*region_);
  if (!bottom) {
    const views::View* const toolbar = FindSidebarToolbar(*region_);
    bottom = region_->height() - kFormFootGap -
             (toolbar ? GetSidebarToolbarInsets(*toolbar).bottom() : 0);
  }
  // The tabs end above the media player's card.
  *bottom -= GetSidebarMediaPlayerReservedHeight(*region_);
  return std::max(0, *bottom - origin.y());
}

void WorkspaceStrip::StartRename(const std::string& id) {
  if (Page* const page = FindPage(id); page && page->header) {
    page->header->StartRename();
  }
}

void WorkspaceStrip::TogglePins(const std::string& id) {
  const Workspace* const workspace = model_ ? model_->Find(id) : nullptr;
  if (workspace) {
    model_->SetPinsCollapsed(id, !workspace->pins_collapsed);
  }
}

void WorkspaceStrip::OnWorkspacesChanged() {
  EnsurePages();
  if (!model_->Find(primary_)) {
    FinishSlide();
    primary_ = model_->active_id();
  }
  UpdateFold();
}

void WorkspaceStrip::OnWorkspaceTabsChanged() {
  // A tab's home or its pinned state may have changed, and with it its
  // reset button.
  if (UnpinnedTabContainerView* const container = GetContainer()) {
    UpdatePinResetButtons(*container);
  }
  // Whether a workspace has pinned tabs may have changed.
  for (const Workspace& workspace : model_->workspaces()) {
    if (Page* const page = FindPage(workspace.id); page && page->header) {
      page->header->Update(workspace, model_->HasPinnedTabs(workspace.id));
    }
  }
  UpdateFold();
}

void WorkspaceStrip::FlushPagesAfterSlide() {
  if (pages_after_slide_) {
    pages_after_slide_ = false;
    EnsurePages();
  }
}

void WorkspaceStrip::OnModelCreated(WorkspaceModel* workspaces) {
  if (workspaces->model() == tab_strip_model_) {
    Attach(workspaces);
    created_subscription_ = {};
  }
}

void WorkspaceStrip::Attach(WorkspaceModel* workspaces) {
  model_ = workspaces->GetWeakPtr();
  workspaces->AddObserver(this);
  workspaces->SetDraggedTabsCallback(base::BindRepeating(
      [](base::WeakPtr<WorkspaceStrip> strip)
          -> std::optional<std::vector<tabs::TabInterface*>> {
        return strip ? strip->GetDraggedTabs() : std::nullopt;
      },
      weak_factory_.GetWeakPtr()));
  workspaces->SetSettleDragCallback(base::BindRepeating(
      &WorkspaceStrip::Settle, weak_factory_.GetWeakPtr()));
  primary_ = workspaces->active_id();
  SchedulePages();
  // The strip's region takes the swipes; it may come later than the strip.
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&WorkspaceStrip::AttachToRegion,
                                weak_factory_.GetWeakPtr()));
}

void WorkspaceStrip::AttachToRegion() {
  if (region_) {
    return;
  }
  for (views::View* view = tab_strip_view_->parent(); view;
       view = view->parent()) {
    if (views::IsViewClass<VerticalTabStripRegionView>(view)) {
      region_ = view;
      region_->AddPreTargetHandler(this);
      return;
    }
  }
}

UnpinnedTabContainerView* WorkspaceStrip::GetContainer() const {
  const auto* const strip = views::AsViewClass<TabStripView>(tab_strip_view_);
  return strip ? strip->GetUnpinnedTabsContainer() : nullptr;
}

void WorkspaceStrip::Relayout() {
  if (UnpinnedTabContainerView* const container = GetContainer()) {
    container->InvalidateLayout();
  }
}

TabStripCollectionController* WorkspaceStrip::GetCollectionController() {
  const auto* const strip = views::AsViewClass<TabStripView>(tab_strip_view_);
  return strip && strip->GetController() ? collection_controller_.get()
                                         : nullptr;
}

void InstallWorkspaceStrip(views::View* tab_strip_view,
                           TabStripModel* model,
                           TabStripCollectionController* controller) {
  tab_strip_view->SetProperty(
      kWorkspaceStripKey,
      std::make_unique<WorkspaceStrip>(tab_strip_view, model, controller));
}

void CreateWorkspaceInStrip(TabStripModel* model) {
  if (auto it = Strips().find(model); it != Strips().end()) {
    it->second->StartCreation();
  }
}

void ShowWorkspaceMenuInStrip(TabStripModel* model,
                              const std::string& id,
                              views::View* anchor,
                              const gfx::Point& point) {
  if (auto it = Strips().find(model); it != Strips().end()) {
    it->second->ShowMenu(id, anchor, point,
                         ui::mojom::MenuSourceType::kMouse,
                         /*from_header=*/false);
  }
}

void StartWorkspaceDrag(TabStripModel& model) {
  if (auto it = Strips().find(&model); it != Strips().end()) {
    it->second->StartDrag();
  }
}

void EndWorkspaceDrag(TabStripModel& model) {
  if (auto it = Strips().find(&model); it != Strips().end()) {
    it->second->EndDrag();
  }
}

bool DeferWorkspaceDrop(TabStripModel& model, EndDragReason reason) {
  auto it = Strips().find(&model);
  return it != Strips().end() && it->second->DeferDrop(reason);
}

bool IsWorkspaceDragHeld(const TabStripModel& model) {
  auto it = Strips().find(&model);
  return it != Strips().end() && it->second->IsCarrying();
}

bool IsInWorkspaceDragArea(TabStripModel& model,
                           const gfx::Rect& draggable_bounds,
                           const gfx::Point& point_in_screen) {
  return IsInWorkspaceSwitcherArea(&model, draggable_bounds, point_in_screen);
}

void UpdateWorkspaceDrag(TabStripModel& model,
                         const gfx::Point& point_in_screen) {
  if (auto it = Strips().find(&model); it != Strips().end()) {
    it->second->UpdateDrag(point_in_screen);
  }
}

}  // namespace zelium
