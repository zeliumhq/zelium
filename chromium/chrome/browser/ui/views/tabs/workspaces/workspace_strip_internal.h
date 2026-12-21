// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_TABS_WORKSPACES_WORKSPACE_STRIP_INTERNAL_H_
#define CHROME_BROWSER_UI_VIEWS_TABS_WORKSPACES_WORKSPACE_STRIP_INTERNAL_H_

#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "base/callback_list.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "chrome/browser/ui/tabs/workspaces/workspace_model.h"
#include "components/prefs/pref_member.h"
#include "components/tabs/public/tab_interface.h"
#include "ui/base/mojom/menu_source_type.mojom-forward.h"
#include "ui/events/event_handler.h"
#include "ui/gfx/animation/slide_animation.h"
#include "ui/gfx/geometry/point.h"
#include "ui/views/animation/animation_delegate_views.h"
#include "ui/views/view_tracker.h"

class BrowserWindowInterface;
enum class EndDragReason;
class TabStripCollectionController;
class TabStripModel;
class TabView;
class UnpinnedTabContainerView;

namespace gfx {
class Animation;
}  // namespace gfx

namespace ui {
class MouseEvent;
class MouseWheelEvent;
class ScrollEvent;
}  // namespace ui

namespace views {
class Label;
class View;
}  // namespace views

// The parts of the workspace strip (workspace_strip.h) that its files share.
// No other file includes this header.
//
// WorkspaceStrip is one class whose definitions are split by what they do:
//   workspace_strip.cc         the entry points that find the strip by its
//                              TabStripModel, the strip's lifecycle, the
//                              workspaces' pages in the unpinned container,
//                              their menu and the creation of a workspace;
//   workspace_strip_switch.cc  the slide between the workspaces' columns, and
//                              the tab drag that switches workspaces and rides
//                              the slide;
//   workspace_strip_input.cc   touchpad swipes, wheels and double clicks on
//                              the strip, and the tab renamer;
//   workspace_strip_layout.cc  WorkspaceColumns, the column of a row, and the
//                              rows of collapsed pinned tabs folding away;
//   workspace_strip_views.cc   the views of a workspace's page, declared in
//                              workspace_strip_views.h.
namespace zelium::workspace_strip_internal {

class NameField;
class WindowPressWatcher;
class WorkspaceCreationForm;
class WorkspaceHeader;
class WorkspaceLine;

// Zen's height of a workspace's header (zen-workspaces.css), in DIP.
inline constexpr int kHeaderHeight = 44;
// Rows of collapsed pinned tabs move on the strip's spring of 200 ms
// (docs/strip-motion.md) and leave the layout once it is done.
inline constexpr base::TimeDelta kFoldDuration = base::Milliseconds(200);

// The tab a row of the unpinned container stands for: its own, the first of a
// split, the first of a tab group.
const tabs::TabInterface* GetRowTab(const views::View* row);

}  // namespace zelium::workspace_strip_internal

namespace zelium {

// Owned by the vertical TabStripView: keeps a header, a line and a "New Tab"
// row in the unpinned container for every workspace, and slides between the
// workspaces' columns.
class WorkspaceStrip : public WorkspaceModel::Observer,
                       public views::AnimationDelegateViews,
                       public ui::EventHandler {
 public:
  struct Page {
    raw_ptr<workspace_strip_internal::WorkspaceHeader> header = nullptr;
    raw_ptr<workspace_strip_internal::WorkspaceLine> line = nullptr;
    raw_ptr<views::View> new_tab = nullptr;
    // The creation form, while the workspace is being created.
    raw_ptr<workspace_strip_internal::WorkspaceCreationForm> form = nullptr;
  };

  // The tabs of a tab drag while the columns slide to `to`, where they go once
  // the columns are still.
  struct Carry {
    std::vector<tabs::TabHandle> tabs;
    std::string to;
    // The pointer let go during the slide, see DeferDrop().
    bool drop = false;
    // The drag ended during the slide some other way, by a key for one.
    bool ended = false;
  };

  WorkspaceStrip(views::View* tab_strip_view,
                 TabStripModel* model,
                 TabStripCollectionController* collection_controller);
  WorkspaceStrip(const WorkspaceStrip&) = delete;
  WorkspaceStrip& operator=(const WorkspaceStrip&) = delete;
  ~WorkspaceStrip() override;

  // The strip of the tab strip that holds `view`.
  static WorkspaceStrip* For(const views::View* view);

  WorkspaceModel* model() { return model_.get(); }
  TabStripModel* tab_strip_model() { return tab_strip_model_; }

  BrowserWindowInterface* browser();

  // The workspaces of the columns shown: the one at the slide's offset, and
  // while sliding the one beside it.
  const std::string& primary() const { return primary_; }
  const std::string& secondary() const { return secondary_; }

  std::optional<int> ColumnOfWorkspace(const std::string& id) const;

  // Where the layout puts the column along x, away from its place at rest:
  // the column coming in is a strip's width beside the one shown. The slide
  // moves both from there by their layers' transforms, see
  // UpdateSlideTransforms().
  int XOffset(int column) const;

  // How far the slide draws `row`, a child of the unpinned container, beyond
  // where the layout puts it: the columns' offset while it moves the row
  // along, else 0.
  float GetRowSlideX(const views::View* row) const;

  // Whether the workspaces' "New Tab" rows show, and under the tabs.
  bool ShowsNewTab() const {
    return !show_new_tab_.prefs() || show_new_tab_.GetValue();
  }
  bool IsNewTabAtBottom() const {
    return new_tab_at_bottom_.prefs() && new_tab_at_bottom_.GetValue();
  }

  Page* FindPage(const std::string& id);

  // Whether a field over the row of `tab` takes the user's title for it.
  bool IsRenaming(const tabs::TabInterface* tab) const {
    return tab && renaming_tab_ == tab->GetHandle();
  }

  // Adds the views of workspaces that have none to the unpinned container and
  // removes those of workspaces that are gone. Never during a layout: they
  // are added later when asked then.
  void EnsurePages();

  void SchedulePages();

  void ShowMenu(const std::string& id,
                views::View* anchor,
                const gfx::Point& point,
                ui::mojom::MenuSourceType source_type,
                bool from_header);

  // Zen's creation: a workspace named "Space" comes after the one shown and
  // slides in, with the form in its column instead of a header and tabs.
  void StartCreation();

  // The form's Create Space: the workspace keeps the name and the window
  // shows its empty tab, or a new tab without one.
  void FinishCreation(const std::u16string& name);

  // The form's Cancel, or a switch away from it: back to the workspace shown
  // before, and the half-made one goes once the columns are still.
  void CancelCreation(bool switch_back);

  const std::string& creating_id() const { return creating_id_; }

  // The room below the Essentials down to the strip's foot, which the
  // creation form fills. The scroll view and the tab strip are only as tall
  // as their contents, so it is measured on the strip's region: down to the
  // workspaces' own foot while the toolbar is on top, else down to the room
  // the toolbar's rows at the foot take.
  int GetViewportHeight() const;

  void StartRename(const std::string& id);

  // Zen's click on the header: collapses the pinned tabs of workspace `id`,
  // or opens them.
  void TogglePins(const std::string& id);

  // Whether `row` is a pinned tab that collapsed pinned tabs hide: all but
  // the one their workspace showed last, which stays as it does in Zen.
  bool IsRowFolded(const views::View* row) const;

  // WorkspaceModel::Observer:
  void OnWorkspacesChanged() override;
  void OnActiveWorkspaceChanged(const std::string& from,
                                const std::string& to,
                                int direction) override;
  void OnWorkspaceTabsChanged() override;

  // Where the pinned tabs of the column shown end along y in the unpinned
  // container: the middle of its line. Where the line takes no room, without
  // unpinned tabs or hidden under the Essentials alone, that is as far into
  // the row after it, whose top then pins a dragged tab. Neither way flips
  // back as the line comes and goes: a tab pinned there is above the line
  // that comes, and one dragged below the middle of a line that goes is below
  // the top of the row after it.
  void set_pin_line_y(std::optional<int> y) { pin_line_y_ = y; }

  // A step of a tab drag, with the pointer at `point_in_screen`. Over a dot
  // of the switcher the window shows that workspace, and at the strip's side
  // edge the one on that side after a while. The dragged tabs go along
  // (WorkspaceModel::Activate()). Then the dragged tabs of the workspace shown
  // are pinned in it while the pointer is above its line, as dropping a tab
  // among Zen's pinned tabs or onto an empty pinned section pins it, and
  // unpinned below. Tab groups and Essentials keep their state, and nothing
  // changes while the columns slide, the form shows or the pointer is below
  // the container.
  void UpdateDrag(const gfx::Point& point_in_screen);

  // The pinning of UpdateDrag(): above the line of the workspace shown the
  // dragged tabs are pinned in it, below it not.
  void UpdatePins(const gfx::Point& point_in_screen);

  // Whether the strip slides to another workspace during a tab drag. The
  // drag moves no tabs until the columns are still.
  bool IsCarrying() const { return carry_ && !carry_->ended; }

  // The drag would end for `reason` while the strip slides. Letting go holds
  // the drop until the columns are still, and so does the loss of capture
  // that follows. Anything else that ends a drag lands a held drop at once.
  // Returns whether the drag keeps running for now.
  bool DeferDrop(EndDragReason reason);

  // Whether `row` shows a tab of a drag while the strip slides: it stays
  // under the pointer rather than going along with its column, and keeps its
  // room only in the column going away when it comes from there.
  bool IsLiftedRow(const views::View* row) const;

  // A tab drag starts in the strip, or comes into it from another window.
  void StartDrag();

  // A tab drag in the strip ended, dropped, cancelled or taken out of the
  // window. The drag held the mouse, so the dots got no exit of their own.
  void EndDrag();

  // A press, or a switch, while the tabs of a drag that is let go or over
  // wait for the slide: the slide ends at once and the tabs land, before the
  // press or the switch does anything of its own. A drag still held goes on.
  void Settle();

  // A field over the row's title, Zen's tab renamer: Enter keeps the title,
  // an empty one gives the page's back, Escape and losing the focus cancel.
  void OnTabRenameRequested(tabs::TabInterface* tab) override;

  // views::AnimationDelegateViews:
  void AnimationProgressed(const gfx::Animation* animation) override;
  void AnimationEnded(const gfx::Animation* animation) override;

  // A creation form that was cancelled by a switch slid out with its column;
  // it goes once the columns are still.
  void FlushPagesAfterSlide();

  // ui::EventHandler: touchpad swipes and wheels on the strip, and whether
  // the pointer is on it.
  void OnMouseEvent(ui::MouseEvent* event) override;
  void OnScrollEvent(ui::ScrollEvent* event) override;

 private:
  void OnModelCreated(WorkspaceModel* workspaces);

  void Attach(WorkspaceModel* workspaces);

  void AttachToRegion();

  UnpinnedTabContainerView* GetContainer() const;

  // The tabs of the tab drag running in this strip, or nullopt: before the
  // pointer moved far enough to start it, and once it let go, the tabs are
  // not being dragged.
  std::optional<std::vector<tabs::TabInterface*>> GetDraggedTabs();

  // -1 while the pointer, at `point_in_screen`, is at the strip's leading
  // edge, 1 at its trailing edge, else 0: the side of the workspace a tab
  // dragged there switches to. Not while the strip is collapsed, as Zen
  // does it only in its expanded sidebar.
  int GetDragSwitchDirection(const gfx::Point& point_in_screen);

  // The pointer of a tab drag stayed at the strip's side edge: the window
  // shows the workspace on that side, the dragged tabs with it. The timer
  // goes on while the pointer stays there and stops with the drag.
  void OnDragSwitchTimer();

  float GetSlideWidth() const;

  // The columns' offset, on whole pixels of the strip's display. The
  // compositor draws a layer moved by a fraction of a pixel between pixels,
  // which blurs its text; by whole pixels it is drawn as it was painted.
  float GetSlideX() const;

  // Moves the rows and pages of the columns shown sideways by the slide's
  // offset with their layers' transforms. The layout keeps them where they
  // rest (XOffset()), so a frame of the slide lays nothing out and paints
  // nothing anew. A row coming into a column gets a layer of its own and
  // goes along until the slide ends, closing or not. Rows of a tab drag are
  // left to the drag's transform, and rows the strip carries stay where the
  // layout puts them, under the pointer.
  void UpdateSlideTransforms();

  // Whether `child` of the unpinned container is a row or a page of a column
  // shown that the slide moves: not a row the strip carries.
  bool SlidesWithColumn(const views::View* child) const;

  // Gives the rows the slide moved their place back and lets go of their
  // layers.
  void ReleaseSlidingRows();

  void Relayout();

  // Whether `view`, a row or a part of one, shows `tab`.
  static bool RowHasTab(const views::View* view,
                        const tabs::TabInterface* tab);

  // The strip's collection controller, or null once the strip let go of it.
  TabStripCollectionController* GetCollectionController();

  // Lays the container out again, and folds away the rows collapsed pinned
  // tabs came to hide, and opens those they no longer hide, as Zen folds its
  // pinned tabs. Rows new to the strip just take their place.
  void UpdateFold();

  using Rows = std::vector<std::unique_ptr<views::ViewTracker>>;

  static void SetOpacity(const Rows& rows, double opacity);

  void StartFold(const std::vector<views::View*>& folding,
                 const std::vector<views::View*>& unfolding);

  // Leaves the folded rows hidden and every row opaque.
  void FinishFold(bool relayout);

  // A step of `fold_`: the rows folding away fade out, those opening fade in.
  void FadeFoldingRows();

  void AnimateTo(float target);

  // Ends a slide where it was going: the column of the workspace the window
  // shows is the one at rest.
  void FinishSlide(bool relayout = true);

  // A slide cut short, or none at all, leaves the dragged tabs to a task of
  // their own: FinishSlide() may run while the model tells its observers of
  // a change, and moving tabs then would tell them again.
  void ScheduleCarryFlush();

  // Takes the tabs of a drag, which stayed behind while the columns slid, to
  // the workspace the switch showed. While the drag goes on, a step of it at
  // the pointer moves them there, and the rows under the pointer part for
  // them as they do for any dragged tab, and a drop that waited for the slide
  // lands. A switch that a later one cut short only takes them along.
  void FlushCarry();

  // The move of FlushCarry(), before the drop.
  void MoveCarriedTabs(const Carry& carry);

  // Swipes.

  void ResetSwipeTracking();

  // Returns whether the scroll belongs to a sideways swipe.
  bool TrackSwipe(float dx, float dy);

  void BeginSwipe();

  void UpdateSwipe(float dx);

  // The fingers lifted, moving at `speed` DIP a second.
  void EndSwipe(float speed);

  void OnWheel(ui::MouseWheelEvent* event);

  // The row's title. Its text changes only with the tab's data, which has
  // no title of the user's, so a change of that sets the text here.
  static views::Label* FindTitle(TabView* tab_view);

  void RefreshTabTitle(const tabs::TabInterface* tab);

  // The tab of the workspace row under `event`, not counting its buttons and
  // the Essentials, which aren't in the unpinned container.
  const tabs::TabInterface* GetDoubleClickedTab(const ui::MouseEvent& event);

  // The Essential whose tile is under `event`, not counting its buttons.
  const tabs::TabInterface* GetDoubleClickedEssential(
      const ui::MouseEvent& event);

  static TabView* FindTabView(views::View* view,
                              const tabs::TabInterface* tab);

  void OnTabRenamed(tabs::TabHandle handle,
                    std::optional<std::u16string> title);

  enum class Axis { kNone, kHorizontal, kVertical };

  const raw_ptr<views::View> tab_strip_view_;
  const raw_ptr<TabStripModel> tab_strip_model_;
  // May outlive the controller with the strip; see GetCollectionController().
  const raw_ptr<TabStripCollectionController, DanglingUntriaged>
      collection_controller_;
  raw_ptr<views::View> region_ = nullptr;
  base::WeakPtr<WorkspaceModel> model_;
  base::CallbackListSubscription created_subscription_;
  std::map<std::string, Page> pages_;
  bool pages_scheduled_ = false;
  BooleanPrefMember show_new_tab_;
  BooleanPrefMember new_tab_at_bottom_;
  std::optional<int> pin_line_y_;
  // Where the pointer of a tab drag was at its last step, in screen
  // coordinates, and the wait at the strip's edge before a switch.
  std::optional<gfx::Point> drag_point_;
  base::RepeatingTimer drag_switch_timer_;
  // Set while FlushCarry() replays a step of the drag at the pointer.
  bool replaying_ = false;
  // Whether the pointer of the drag was away from the strip's side edges.
  bool drag_edge_armed_ = false;
  // The dragged tabs while the strip slides, see Carry.
  std::optional<Carry> carry_;
  std::unique_ptr<workspace_strip_internal::WindowPressWatcher> press_watcher_;

  std::string primary_;
  std::string secondary_;
  int direction_ = 1;
  float offset_ = 0;
  float slide_from_ = 0;
  float slide_to_ = 0;
  gfx::SlideAnimation slide_{this};
  bool finishing_ = false;
  // The rows and pages the slide moves, and how far it moved them last.
  Rows sliding_rows_;
  float slide_x_ = 0;

  bool swipe_ = false;
  Axis axis_ = Axis::kNone;
  float track_x_ = 0;
  float track_y_ = 0;
  float raw_offset_ = 0;
  float swipe_speed_ = 0;
  base::TimeTicks last_swipe_time_;
  base::OneShotTimer swipe_idle_;
  base::OneShotTimer wheel_reset_;
  base::TimeTicks last_wheel_step_;
  base::TimeTicks last_scroll_event_;

  std::string creating_id_;
  std::string previous_id_;
  bool pages_after_slide_ = false;

  // The rows of the container, and those of them collapsed pinned tabs hid,
  // at the last UpdateFold().
  std::set<tabs::TabHandle> rows_;
  std::set<tabs::TabHandle> folded_rows_;
  gfx::SlideAnimation fold_{this};
  Rows folding_rows_;
  Rows unfolding_rows_;

  raw_ptr<workspace_strip_internal::NameField> rename_field_ = nullptr;
  tabs::TabHandle renaming_tab_;
  // The tab of a row that got a double click, renamed once the button is up.
  tabs::TabHandle rename_on_release_;
  // The Essential that got a double click, reset once the button is up.
  tabs::TabHandle reset_on_release_;

  base::WeakPtrFactory<WorkspaceStrip> weak_factory_{this};
};

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_TABS_WORKSPACES_WORKSPACE_STRIP_INTERNAL_H_
