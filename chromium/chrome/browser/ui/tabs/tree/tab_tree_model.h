// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_TABS_TREE_TAB_TREE_MODEL_H_
#define CHROME_BROWSER_UI_TABS_TREE_TAB_TREE_MODEL_H_

#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "base/callback_list.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/observer_list.h"
#include "base/observer_list_types.h"
#include "base/token.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "components/prefs/pref_change_registrar.h"
#include "components/tab_groups/tab_group_id.h"
#include "components/tabs/public/tab_interface.h"
#include "ui/base/page_transition_types.h"

class TabStripModel;

namespace content {
class WebContents;
}  // namespace content

namespace zelium {

// Session extra data of a tab in the tree: its id, and on a closed tab of a
// folded branch that closed together, the id of the branch's root.
inline constexpr char kTabTreeIdKey[] = "zelium.tree_id";
inline constexpr char kTabTreeClosedBranchKey[] = "zelium.tree_closed_branch";

// The deepest level of the tree. A tab opened from a tab this deep becomes its
// sibling, so every level the tree has is one the strip can indent.
inline constexpr int kTabTreeMaxDepth = 6;

// A Sidebery-style tree over the unpinned tabs of one TabStripModel.
//
// Every tab has an optional parent. The strip order is kept equal to the
// depth-first order of the tree, so a branch is always a contiguous range of
// tabs, and a branch never crosses a tab group boundary. The TabStripModel is
// not restructured: the tree chooses where new tabs go, and the views indent
// rows by depth and hide the rows of collapsed branches.
//
// Tab drags move whole branches (see AddBranchesToDrag). Moves made by
// anything else (extensions, grouping, keyboard shortcuts) are repaired by a
// normalization pass that runs after the model settles.
//
// kTreeTabsPref turns the tree off and on without losing it. Off, the tree is
// still kept, normalized and saved to the session, but nothing shows it or
// acts on it: the queries below report a flat strip (every tab a root,
// nothing folded or hidden), tabs go where Chromium puts them, drags move
// single tabs, a tab closes alone and nothing folds. Tabs opened, moved,
// pinned or grouped meanwhile are fitted into the kept tree where they stand,
// and a closing tab's children move up to its parent. Turned on again, the
// tree is back as it was kept.
class TabTreeModel : public TabStripModelObserver {
 public:
  class Observer : public base::CheckedObserver {
   public:
    // Parents, collapsed state or visibility of some tabs changed.
    virtual void OnTabTreeChanged() = 0;
  };

  explicit TabTreeModel(TabStripModel* model);
  TabTreeModel(const TabTreeModel&) = delete;
  TabTreeModel& operator=(const TabTreeModel&) = delete;
  ~TabTreeModel() override;

  // Returns the tree of `model`, or of the strip holding `tab`, or nullptr.
  static TabTreeModel* ForModel(const TabStripModel* model);
  static TabTreeModel* ForTab(const tabs::TabInterface* tab);

  // The close of the tab holding `contents` was canceled, for example on its
  // beforeunload dialog: it no longer closes a branch.
  static void OnCloseCanceled(content::WebContents* contents);

  // Runs `callback` with every tree created from now on. Trees are created
  // lazily, when the first tab is added to a strip, which is usually after
  // the strip's views.
  using CreatedCallbackList = base::RepeatingCallbackList<void(TabTreeModel*)>;
  static base::CallbackListSubscription RegisterCreatedCallback(
      CreatedCallbackList::CallbackType callback);

  // Keeps a restored tab's tree state from its session `extra_data` until the
  // tab is inserted into a strip.
  static void StashRestoredState(
      content::WebContents* contents,
      const std::map<std::string, std::string>& extra_data);

  // Returns the tree state of the tab holding `contents` as session extra data.
  static std::map<std::string, std::string> GetSessionExtraData(
      content::WebContents* contents);
  // The same for the tab's history entry, which also keeps how it closes: with
  // its parent's id while a branch closes from its root, and the branch.
  static std::map<std::string, std::string> GetHistoryExtraData(
      content::WebContents* contents);

  // Called by TabStripModel::AddTab before `tab` is inserted. Picks the tab's
  // parent and may change the insertion `index` and `group`.
  // `requested_index` is the index AddTab was called with. Off, it leaves the
  // place to Chromium and Helium.
  void PlaceNewTab(const tabs::TabInterface* tab,
                   ui::PageTransition transition,
                   int add_types,
                   int requested_index,
                   int& index,
                   std::optional<tab_groups::TabGroupId>& group);

  // The tree as the strip shows it. Off, the strip is flat: no tab has a
  // parent, children or a fold, and none is hidden.
  tabs::TabInterface* GetParent(const tabs::TabInterface* tab) const;
  int GetDepth(const tabs::TabInterface* tab) const;
  bool HasChildren(const tabs::TabInterface* tab) const;
  // Number of tabs in the branch below `tab`.
  int GetDescendantCount(const tabs::TabInterface* tab) const;
  bool IsCollapsed(const tabs::TabInterface* tab) const;
  // Whether a branch holding `tab` is collapsed.
  bool IsHidden(const tabs::TabInterface* tab) const;

  // Collapses or expands the branch below `tab`. Collapsing a branch that holds
  // the active tab activates `tab`. Does nothing while the tree is off.
  void SetCollapsed(const tabs::TabInterface* tab, bool collapsed);

  // Makes the next close of `tab` close the branch below it too, like a
  // folded branch, so reopening the tab brings the whole branch back. Not for
  // pinned or split tabs, nor while the tree is off.
  void SetClosesWithBranch(const tabs::TabInterface* tab);

  // Tab drags. A dragged tab takes the branch below it along. While the drag
  // moves tabs around, the rest of the tree is left alone, and the dragged
  // branches take the level of the tab above them (or their own level, back
  // at the place they came from), moved `levels` in or out as far as the tabs
  // around them allow: at most a child of the tab above, at least the level of
  // the tab below.

  // Returns `tabs` with the branches below them, in strip order, for a drag of
  // `tabs` that may start. Off, `tabs` alone.
  std::vector<tabs::TabInterface*> AddBranchesToDrag(
      std::vector<tabs::TabInterface*> tabs);
  // The selected tabs started moving in this strip.
  void BeginDrag();
  // The drag that may move tabs between strips ended; forgets what it carried.
  static void EndDragSession();
  // The pointer moved `levels` levels in (or out, when negative) since the
  // drag started.
  void UpdateDrag(int levels);
  // The tabs were dropped here, or left for another window when `dropped` is
  // false. Restores the selection of the tabs the drag started with.
  void EndDrag(bool dropped);
  // The drag was canceled and the tabs went back to their places.
  void CancelDrag();
  // Whether `tab` moves with a drag in this strip that the tree shows.
  bool IsDragged(const tabs::TabInterface* tab) const;

  // Keeps the tree as it is, while the tabs of a closed branch come back one
  // by one with parents that may not be there yet, until the returned runner
  // goes away.
  [[nodiscard]] base::ScopedClosureRunner SuspendNormalize();

  // Closes the branches whose roots just closed with them. A posted task does
  // it otherwise; closing them right after their roots, in the same task, lets
  // them leave the strip in one animation, before the tree changes around them.
  void CloseBranches();

  void AddObserver(Observer* observer);
  void RemoveObserver(Observer* observer);

  TabStripModel* model() const { return model_; }
  base::WeakPtr<TabTreeModel> GetWeakPtr() {
    return weak_factory_.GetWeakPtr();
  }

  // TabStripModelObserver:
  void OnTabStripModelChanged(
      TabStripModel* tab_strip_model,
      const TabStripModelChange& change,
      const TabStripSelectionChange& selection) override;
  void OnTabWillBeRemoved(tabs::TabInterface* tab, int index) override;
  void OnTabCloseCancelled(const tabs::TabInterface* tab) override;
  void OnTabPinnedStateChanged(tabs::TabInterface* tab, int index) override;
  void TabGroupedStateChanged(TabStripModel* tab_strip_model,
                              std::optional<tab_groups::TabGroupId> old_group,
                              std::optional<tab_groups::TabGroupId> new_group,
                              tabs::TabInterface* tab,
                              int index) override;
  void OnSplitTabChanged(const SplitTabChange& change) override;
  void WillCloseAllTabs(TabStripModel* tab_strip_model) override;
  void CloseAllTabsStopped(TabStripModel* tab_strip_model,
                           CloseAllStoppedReason reason) override;
  void OnTabStripModelDestroyed(TabStripModel* tab_strip_model) override;

 private:
  struct Node {
    Node();
    Node(const Node&);
    Node& operator=(const Node&);
    ~Node();

    base::Token id;
    // Null for a root.
    tabs::TabHandle parent;
    // A restored parent that isn't in the strip (yet).
    std::optional<base::Token> pending_parent;
    bool collapsed = false;
    // Closing this tab closes the branch below it, as if it were folded.
    bool closes_with_branch = false;
    // The root of the folded branch closing with this tab.
    std::optional<base::Token> closing_branch;
    // The id of the parent, kept while a folded branch closes from its root.
    std::optional<base::Token> closing_parent;
    // The children of an unfolded tab that closes, which its first child
    // adopts; the history entry keeps them, so that restoring the tab makes
    // it their parent again.
    std::vector<base::Token> closing_children;
    // Restored children to take back from the tab that adopted them.
    std::vector<base::Token> adopt_children;
    // Set by PlaceNewTab, so the insertion keeps the chosen parent.
    bool placed = false;
    // Opened, moved, pinned or grouped while the tree was off, since the last
    // normalization, which fits the tab in where it stands.
    bool changed_while_off = false;

    // What was last written to the session.
    bool saved = false;
    std::optional<base::Token> saved_parent;
    bool saved_collapsed = false;
  };

  // A branch whose root was removed, waiting for kRemoved.
  struct Removal {
    Removal();
    Removal(Removal&&);
    Removal& operator=(Removal&&);
    ~Removal();

    // The branch below the tab closes with it.
    bool closes_branch = false;
    tabs::TabHandle parent;
    std::vector<tabs::TabHandle> descendants;
  };

  // A tab drag in this strip.
  struct Drag {
    Drag();
    Drag(const Drag&);
    Drag& operator=(const Drag&);
    ~Drag();

    std::set<tabs::TabHandle> tabs;
    // The dragged tabs whose parent isn't dragged, with their parents and the
    // level of the first one before the drag.
    std::vector<std::pair<tabs::TabHandle, tabs::TabHandle>> roots;
    int depth = 0;
    // How many levels the dragged branches reach below their roots.
    int height = 0;
    // The tabs around the dragged ones before the drag.
    tabs::TabHandle prev;
    tabs::TabHandle next;
    int levels = 0;
    bool canceled = false;
  };

  Node* FindNode(const tabs::TabInterface* tab);
  const Node* FindNode(const tabs::TabInterface* tab) const;
  // Sets Node::changed_while_off on `tab` if the tree is off.
  void MarkChangedWhileOff(const tabs::TabInterface* tab);

  // The tree as it is kept, shown or not. Everything but the queries above
  // works on it.
  tabs::TabInterface* ParentOf(const tabs::TabInterface* tab) const;
  int DepthOf(const tabs::TabInterface* tab) const;
  int CountDescendants(const tabs::TabInterface* tab) const;
  bool IsFolded(const tabs::TabInterface* tab) const;
  // Whether a folded branch holds `tab`.
  bool IsInFoldedBranch(const tabs::TabInterface* tab) const;

  // The tab standing for `tab` in the tree: the first tab of its split.
  tabs::TabInterface* Canonical(tabs::TabInterface* tab) const;
  bool IsDescendantOf(const tabs::TabInterface* tab,
                      const tabs::TabInterface* ancestor) const;
  // Index after the last tab of the branch below `tab`, skipping `ignore`.
  int GetBranchEnd(const tabs::TabInterface* tab,
                   const tabs::TabInterface* ignore = nullptr) const;
  std::vector<tabs::TabInterface*> GetChildren(
      const tabs::TabInterface* tab) const;

  // Makes the restored tab of `node` the parent again of the children it had
  // when it closed, if they are still right below it as they were left. Part
  // of Normalize, which saves and notifies.
  void AdoptRestoredChildren(tabs::TabInterface* tab, Node& node);

  void OnTabInserted(tabs::TabInterface* tab, int index);
  void OnTabRemoved(tabs::TabInterface* tab, TabRemovedReason reason);
  // Points Chromium's openers at the tree parents, so that closing a tab
  // activates its first child, then a sibling, then its parent.
  void SyncOpeners(const tabs::TabInterface* removing_tab);
  // Unfolds the branches holding `tab`. Returns whether any was folded.
  bool UnfoldAncestors(const tabs::TabInterface* tab);
  // The same, then saves and notifies.
  void ExpandAncestors(const tabs::TabInterface* tab);

  // Gives the dragged branches the level that fits where they are now.
  void PlaceDraggedBranches();

  void ScheduleNormalize();
  // Whether Normalize would run now rather than wait.
  bool CanNormalize() const;
  // Performs queued moves, restores the tree invariants, saves changes to the
  // session and notifies observers. Runs whether the tree is on or off.
  void Normalize();
  // The part of Normalize before saving and notifying.
  void RestoreInvariants();
  void CloseBranch(base::Token root_id, std::vector<tabs::TabHandle> tabs);
  void SaveToSession();
  void NotifyChanged();
  // Follows kTreeTabsPref. Neither way changes the kept tree, except that
  // turned on, the branches holding the selected tabs unfold.
  void OnEnabledChanged();

  std::optional<base::Token> SessionParent(const Node& node) const;

  // `for_history` adds the closing marks, see GetHistoryExtraData(). The
  // session gets empty ones, so that marks saved before are cleared. The same
  // whether the tree is on or off, so a tree kept off survives a restart.
  std::map<std::string, std::string> GetExtraData(const tabs::TabInterface* tab,
                                                  bool for_history) const;

  raw_ptr<TabStripModel> model_;
  PrefChangeRegistrar pref_registrar_;
  // kTreeTabsPref. Off, the tree is kept but neither shown nor acted on, see
  // the class comment.
  bool enabled_ = false;
  std::map<tabs::TabHandle, Node> nodes_;
  std::map<base::Token, tabs::TabHandle> by_id_;
  std::map<tabs::TabHandle, Removal> removals_;
  // Duplicated tabs to move after the branch of the tab they were copied from.
  std::vector<std::pair<tabs::TabHandle, tabs::TabHandle>> pending_moves_;
  std::optional<Drag> drag_;
  bool closing_all_ = false;
  bool normalize_scheduled_ = false;
  int normalize_suspended_ = 0;

  base::ObserverList<Observer> observers_;
  // The branches to close below roots that closed, by root id.
  std::vector<std::pair<base::Token, std::vector<tabs::TabHandle>>>
      pending_branch_closes_;

  base::WeakPtrFactory<TabTreeModel> weak_factory_{this};
};

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_TABS_TREE_TAB_TREE_MODEL_H_
