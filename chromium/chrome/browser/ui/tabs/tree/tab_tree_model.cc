// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/tabs/tree/tab_tree_model.h"

#include <algorithm>
#include <set>
#include <string>
#include <string_view>
#include <utility>

#include "base/containers/map_util.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/no_destructor.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/task/single_thread_task_runner.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/sessions/session_service.h"
#include "chrome/browser/sessions/session_service_factory.h"
#include "chrome/browser/tab_list/tab_removed_reason.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/workspaces/empty_tab.h"
#include "chrome/browser/ui/tabs/workspaces/workspace_model.h"
#include "chrome/browser/ui/tabs/zelium/tree_tabs_prefs.h"
#include "chrome/common/pref_names.h"
#include "components/prefs/pref_service.h"
#include "components/sessions/content/session_tab_helper.h"
#include "components/sessions/core/session_id.h"
#include "components/tabs/public/split_tab_data.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_user_data.h"
#include "ui/base/models/list_selection_model.h"

namespace zelium {

namespace {

// Session extra data keys.
constexpr const char* kIdKey = kTabTreeIdKey;
constexpr char kParentKey[] = "zelium.tree_parent";
constexpr char kCollapsedKey[] = "zelium.tree_collapsed";
constexpr char kChildrenKey[] = "zelium.tree_children";

std::map<const TabStripModel*, TabTreeModel*>& Registry() {
  static base::NoDestructor<std::map<const TabStripModel*, TabTreeModel*>>
      registry;
  return *registry;
}

TabTreeModel::CreatedCallbackList& CreatedCallbacks() {
  static base::NoDestructor<TabTreeModel::CreatedCallbackList> callbacks;
  return *callbacks;
}

std::optional<base::Token> FindToken(
    const std::map<std::string, std::string>& extra_data,
    const char* key) {
  const std::string* const value = base::FindOrNull(extra_data, key);
  if (!value || value->empty()) {
    return std::nullopt;
  }
  return base::Token::FromString(*value);
}

// Carries a restored tab's tree state until the tab is inserted into a strip.
class RestoredTreeState
    : public content::WebContentsUserData<RestoredTreeState> {
 public:
  ~RestoredTreeState() override = default;

  std::optional<base::Token> id;
  std::optional<base::Token> parent;
  bool collapsed = false;
  std::vector<base::Token> children;

 private:
  friend class content::WebContentsUserData<RestoredTreeState>;

  explicit RestoredTreeState(content::WebContents* contents)
      : content::WebContentsUserData<RestoredTreeState>(*contents) {}

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

WEB_CONTENTS_USER_DATA_KEY_IMPL(RestoredTreeState);

// A tab drag, which may take its tabs through several windows' strips.
struct DragSession {
  DragSession();
  ~DragSession();

  // The tabs the user selected, before their branches were added.
  std::vector<tabs::TabHandle> selection;
  // The dragged tabs' parents and folds, for a strip they move into.
  std::map<tabs::TabHandle, tabs::TabHandle> parents;
  std::set<tabs::TabHandle> collapsed;
};

DragSession::DragSession() = default;
DragSession::~DragSession() = default;

DragSession& CurrentDragSession() {
  static base::NoDestructor<DragSession> session;
  return *session;
}

}  // namespace

TabTreeModel::Node::Node() = default;
TabTreeModel::Node::Node(const Node&) = default;
TabTreeModel::Node& TabTreeModel::Node::operator=(const Node&) = default;
TabTreeModel::Node::~Node() = default;

TabTreeModel::Removal::Removal() = default;
TabTreeModel::Removal::Removal(Removal&&) = default;
TabTreeModel::Removal& TabTreeModel::Removal::operator=(Removal&&) = default;
TabTreeModel::Removal::~Removal() = default;

TabTreeModel::Drag::Drag() = default;
TabTreeModel::Drag::Drag(const Drag&) = default;
TabTreeModel::Drag& TabTreeModel::Drag::operator=(const Drag&) = default;
TabTreeModel::Drag::~Drag() = default;

TabTreeModel::TabTreeModel(TabStripModel* model) : model_(model) {
  Registry()[model_] = this;
  for (tabs::TabInterface* tab : *model_) {
    Node& node = nodes_[tab->GetHandle()];
    node.id = base::Token::CreateRandom();
    by_id_[node.id] = tab->GetHandle();
  }
  model_->AddObserver(this);
  if (model_->profile()) {
    pref_registrar_.Init(model_->profile()->GetPrefs());
    pref_registrar_.Add(kTreeTabsPref,
                        base::BindRepeating(&TabTreeModel::OnEnabledChanged,
                                            base::Unretained(this)));
    enabled_ = pref_registrar_.prefs()->GetBoolean(kTreeTabsPref);
  }
  CreatedCallbacks().Notify(this);
}

TabTreeModel::~TabTreeModel() {
  if (model_) {
    Registry().erase(model_);
    model_->RemoveObserver(this);
  }
}

// static
TabTreeModel* TabTreeModel::ForModel(const TabStripModel* model) {
  TabTreeModel* const* tree = base::FindOrNull(Registry(), model);
  return tree ? *tree : nullptr;
}

// static
TabTreeModel* TabTreeModel::ForTab(const tabs::TabInterface* tab) {
  if (!tab) {
    return nullptr;
  }
  const tabs::TabHandle handle = tab->GetHandle();
  for (const auto& [model, tree] : Registry()) {
    if (tree->nodes_.contains(handle)) {
      return tree;
    }
  }
  return nullptr;
}

// static
base::CallbackListSubscription TabTreeModel::RegisterCreatedCallback(
    CreatedCallbackList::CallbackType callback) {
  return CreatedCallbacks().Add(std::move(callback));
}

// static
void TabTreeModel::StashRestoredState(
    content::WebContents* contents,
    const std::map<std::string, std::string>& extra_data) {
  std::optional<base::Token> id = FindToken(extra_data, kIdKey);
  if (!id) {
    return;
  }
  RestoredTreeState::CreateForWebContents(contents);
  RestoredTreeState* const state = RestoredTreeState::FromWebContents(contents);
  state->id = id;
  state->parent = FindToken(extra_data, kParentKey);
  const std::string* const collapsed =
      base::FindOrNull(extra_data, kCollapsedKey);
  state->collapsed = collapsed && *collapsed == "1";
  if (const std::string* const children =
          base::FindOrNull(extra_data, kChildrenKey)) {
    for (std::string_view child :
         base::SplitStringPiece(*children, ",", base::TRIM_WHITESPACE,
                                base::SPLIT_WANT_NONEMPTY)) {
      if (std::optional<base::Token> token = base::Token::FromString(child)) {
        state->children.push_back(*token);
      }
    }
  }
}

// static
std::map<std::string, std::string> TabTreeModel::GetSessionExtraData(
    content::WebContents* contents) {
  const tabs::TabInterface* const tab =
      tabs::TabInterface::MaybeGetFromContents(contents);
  const TabTreeModel* const tree = ForTab(tab);
  return tree ? tree->GetExtraData(tab, /*for_history=*/false)
              : std::map<std::string, std::string>();
}

// static
std::map<std::string, std::string> TabTreeModel::GetHistoryExtraData(
    content::WebContents* contents) {
  const tabs::TabInterface* const tab =
      tabs::TabInterface::MaybeGetFromContents(contents);
  const TabTreeModel* const tree = ForTab(tab);
  return tree ? tree->GetExtraData(tab, /*for_history=*/true)
              : std::map<std::string, std::string>();
}

void TabTreeModel::PlaceNewTab(const tabs::TabInterface* tab,
                               ui::PageTransition transition,
                               int add_types,
                               int requested_index,
                               int& index,
                               std::optional<tab_groups::TabGroupId>& group) {
  // A flat strip leaves the place to Chromium and Helium.
  if (!enabled_ || (add_types & AddTabTypes::ADD_PINNED)) {
    return;
  }

  Node& node = nodes_[tab->GetHandle()];
  node.placed = true;
  node.parent = tabs::TabHandle::Null();

  // The empty tab is no parent nor sibling to anything.
  tabs::TabInterface* const active =
      model_->GetActiveTab() && !IsEmptyTab(model_->GetActiveTab())
          ? Canonical(model_->GetActiveTab())
          : nullptr;

  // A link opened in a new tab becomes the last child of the tab it was opened
  // from.
  if (ui::PageTransitionTypeIncludingQualifiersIs(transition,
                                                  ui::PAGE_TRANSITION_LINK) &&
      !(add_types & AddTabTypes::ADD_FORCE_INDEX)) {
    tabs::TabInterface* parent =
        static_cast<const tabs::TabModel*>(tab)->opener();
    if (!parent || !FindNode(parent)) {
      parent = active;
    }
    // zelium: a tab pinned in its workspace has no children either.
    const WorkspaceModel* const workspaces = WorkspaceModel::ForModel(model_);
    if (!parent || parent->IsPinned() ||
        (workspaces && workspaces->IsPinned(parent))) {
      return;
    }
    parent = Canonical(parent);
    group = parent->GetGroup();
    if (DepthOf(parent) < kTabTreeMaxDepth) {
      node.parent = parent->GetHandle();
      index = GetBranchEnd(parent);
      return;
    }
    // At the deepest level the tab becomes a sibling, after the ones opened
    // from the same tab before it.
    tabs::TabInterface* const grandparent = ParentOf(parent);
    node.parent =
        grandparent ? grandparent->GetHandle() : tabs::TabHandle::Null();
    const tabs::TabInterface* const source = parent;
    index = GetBranchEnd(source);
    while (index < model_->count()) {
      tabs::TabInterface* const sibling = model_->GetTabAtIndex(index);
      if (ParentOf(sibling) != grandparent ||
          static_cast<const tabs::TabModel*>(sibling)->opener() != source) {
        break;
      }
      index = GetBranchEnd(sibling);
    }
    return;
  }

  // With Helium's "open new tabs next to the active tab", a new tab becomes a
  // sibling after the active tab's branch.
  const bool unspecified_index =
      requested_index < 0 || requested_index > model_->count();
  if (unspecified_index && active && !active->IsPinned() &&
      model_->profile()->GetPrefs()->GetBoolean(prefs::kNewTabNextToActive)) {
    tabs::TabInterface* const parent = ParentOf(active);
    node.parent = parent ? parent->GetHandle() : tabs::TabHandle::Null();
    index = GetBranchEnd(active);
    return;
  }

  // Anywhere else the tab takes the level of the tab it is inserted before,
  // which keeps every branch contiguous.
  if (index >= 0 && index < model_->count()) {
    tabs::TabInterface* const next = model_->GetTabAtIndex(index);
    if (!next->IsPinned()) {
      tabs::TabInterface* const parent = ParentOf(next);
      node.parent = parent ? parent->GetHandle() : tabs::TabHandle::Null();
    }
  }
}

tabs::TabInterface* TabTreeModel::GetParent(
    const tabs::TabInterface* tab) const {
  return enabled_ ? ParentOf(tab) : nullptr;
}

int TabTreeModel::GetDepth(const tabs::TabInterface* tab) const {
  return enabled_ ? DepthOf(tab) : 0;
}

bool TabTreeModel::HasChildren(const tabs::TabInterface* tab) const {
  return GetDescendantCount(tab) > 0;
}

int TabTreeModel::GetDescendantCount(const tabs::TabInterface* tab) const {
  return enabled_ ? CountDescendants(tab) : 0;
}

bool TabTreeModel::IsCollapsed(const tabs::TabInterface* tab) const {
  return enabled_ && IsFolded(tab);
}

bool TabTreeModel::IsHidden(const tabs::TabInterface* tab) const {
  return enabled_ && IsInFoldedBranch(tab);
}

tabs::TabInterface* TabTreeModel::ParentOf(
    const tabs::TabInterface* tab) const {
  const Node* const node = FindNode(tab);
  if (!node || !nodes_.contains(node->parent)) {
    return nullptr;
  }
  return node->parent.Get();
}

int TabTreeModel::DepthOf(const tabs::TabInterface* tab) const {
  int depth = 0;
  // Bounded, so a cycle from a bug can't hang the browser.
  for (const tabs::TabInterface* parent = ParentOf(tab);
       parent && depth <= static_cast<int>(nodes_.size());
       parent = ParentOf(parent)) {
    ++depth;
  }
  return depth;
}

int TabTreeModel::CountDescendants(const tabs::TabInterface* tab) const {
  const int index = model_ ? model_->GetIndexOfTab(tab) : TabStripModel::kNoTab;
  if (index == TabStripModel::kNoTab) {
    return 0;
  }
  int count = 0;
  const int end = GetBranchEnd(tab);
  for (int i = index + 1; i < end; ++i) {
    if (Canonical(model_->GetTabAtIndex(i)) != tab) {
      ++count;
    }
  }
  return count;
}

bool TabTreeModel::IsFolded(const tabs::TabInterface* tab) const {
  const Node* const node = FindNode(tab);
  return node && node->collapsed;
}

bool TabTreeModel::IsInFoldedBranch(const tabs::TabInterface* tab) const {
  int steps = 0;
  for (const tabs::TabInterface* parent = ParentOf(tab);
       parent && steps <= static_cast<int>(nodes_.size());
       parent = ParentOf(parent), ++steps) {
    if (IsFolded(parent)) {
      return true;
    }
  }
  return false;
}

void TabTreeModel::SetClosesWithBranch(const tabs::TabInterface* tab) {
  // A flat strip closes the tab alone.
  if (!enabled_) {
    return;
  }
  // A split row's tabs close one by one, and the branch hangs from the row.
  Node* const node = FindNode(tab);
  if (node && !tab->IsPinned() && !tab->IsSplit() &&
      CountDescendants(tab) > 0) {
    node->closes_with_branch = true;
  }
}

// static
void TabTreeModel::OnCloseCanceled(content::WebContents* contents) {
  const tabs::TabInterface* const tab =
      contents ? tabs::TabInterface::MaybeGetFromContents(contents) : nullptr;
  if (TabTreeModel* const tree = ForTab(tab)) {
    tree->OnTabCloseCancelled(tab);
  }
}

void TabTreeModel::OnTabCloseCancelled(const tabs::TabInterface* tab) {
  Node* const node = FindNode(tab);
  if (!node) {
    return;
  }
  const bool saved_marks = node->closing_branch || node->closing_parent;
  node->closes_with_branch = false;
  node->closing_branch.reset();
  node->closing_parent.reset();
  // The session may hold the marks or the parent they hid.
  if (saved_marks) {
    ScheduleNormalize();
  }
}

void TabTreeModel::SetCollapsed(const tabs::TabInterface* tab, bool collapsed) {
  Node* const node = FindNode(tab);
  if (!enabled_ || !node || node->collapsed == collapsed ||
      (collapsed && CountDescendants(tab) == 0)) {
    return;
  }
  node->collapsed = collapsed;
  SaveToSession();
  // Before activating `tab` below, whose relayout would otherwise fold the
  // branch at once instead of animating it.
  NotifyChanged();

  if (collapsed) {
    tabs::TabInterface* const active = model_->GetActiveTab();
    if (active && IsDescendantOf(Canonical(active), tab)) {
      model_->ActivateTabAt(model_->GetIndexOfTab(tab));
    }
  }
}

std::vector<tabs::TabInterface*> TabTreeModel::AddBranchesToDrag(
    std::vector<tabs::TabInterface*> tabs) {
  DragSession& session = CurrentDragSession();
  session = DragSession();
  // A flat strip drags the tabs alone, and carries no tree to another window.
  if (!model_ || !enabled_) {
    return tabs;
  }
  std::set<const tabs::TabInterface*> dragged;
  for (tabs::TabInterface* tab : tabs) {
    session.selection.push_back(tab->GetHandle());
    dragged.insert(tab);
  }
  const size_t selected = tabs.size();
  for (size_t i = 0; i < selected; ++i) {
    tabs::TabInterface* const tab = Canonical(tabs[i]);
    if (tab->IsPinned() || !FindNode(tab)) {
      continue;
    }
    const int end = GetBranchEnd(tab);
    for (int j = model_->GetIndexOfTab(tab); j < end; ++j) {
      tabs::TabInterface* const other = model_->GetTabAtIndex(j);
      if (dragged.insert(other).second) {
        tabs.push_back(other);
      }
    }
  }
  if (tabs.size() > selected) {
    std::ranges::sort(tabs, {}, [this](const tabs::TabInterface* tab) {
      return model_->GetIndexOfTab(tab);
    });
  }
  for (const tabs::TabInterface* tab : tabs) {
    const Node* const node = FindNode(tab);
    if (!node) {
      continue;
    }
    if (nodes_.contains(node->parent)) {
      session.parents[tab->GetHandle()] = node->parent;
    }
    if (node->collapsed) {
      session.collapsed.insert(tab->GetHandle());
    }
  }
  return tabs;
}

// static
void TabTreeModel::EndDragSession() {
  CurrentDragSession() = DragSession();
}

void TabTreeModel::BeginDrag() {
  drag_.reset();
  if (!model_) {
    return;
  }
  Drag drag;
  int first = model_->count();
  int last = -1;
  for (size_t index :
       model_->selection_model().GetListSelectionModel().selected_indices()) {
    tabs::TabInterface* const tab =
        model_->GetTabAtIndex(static_cast<int>(index));
    if (tab->IsPinned() || !FindNode(tab)) {
      continue;
    }
    drag.tabs.insert(tab->GetHandle());
    first = std::min(first, static_cast<int>(index));
    last = std::max(last, static_cast<int>(index));
  }
  if (drag.tabs.empty()) {
    return;
  }
  for (const tabs::TabHandle& handle : drag.tabs) {
    tabs::TabInterface* const tab = handle.Get();
    tabs::TabInterface* const parent = ParentOf(tab);
    if (Canonical(tab) != tab ||
        (parent && drag.tabs.contains(parent->GetHandle()))) {
      continue;
    }
    drag.roots.emplace_back(
        handle, parent ? parent->GetHandle() : tabs::TabHandle::Null());
  }
  std::ranges::sort(drag.roots, {}, [this](const auto& root) {
    return model_->GetIndexOfTab(root.first.Get());
  });
  drag.depth = drag.roots.empty() ? 0 : DepthOf(drag.roots.front().first.Get());
  // All roots drop at one level, so the deepest tab below its own root counts.
  for (const tabs::TabHandle& handle : drag.tabs) {
    int height = 0;
    for (const tabs::TabInterface* parent = ParentOf(handle.Get());
         parent && drag.tabs.contains(parent->GetHandle()) &&
         height <= static_cast<int>(drag.tabs.size());
         parent = ParentOf(parent)) {
      ++height;
    }
    drag.height = std::max(drag.height, height);
  }
  if (first > 0) {
    drag.prev = model_->GetTabAtIndex(first - 1)->GetHandle();
  }
  if (last + 1 < model_->count()) {
    drag.next = model_->GetTabAtIndex(last + 1)->GetHandle();
  }
  drag_ = std::move(drag);
}

void TabTreeModel::UpdateDrag(int levels) {
  if (!enabled_ || !drag_ || drag_->canceled) {
    return;
  }
  drag_->levels = levels;
  PlaceDraggedBranches();
}

void TabTreeModel::CancelDrag() {
  if (!drag_ || drag_->canceled) {
    return;
  }
  drag_->canceled = true;
  for (const auto& [root, parent] : drag_->roots) {
    if (Node* const node = FindNode(root.Get())) {
      node->parent = parent;
    }
  }
}

void TabTreeModel::EndDrag(bool dropped) {
  if (!drag_) {
    return;
  }
  if (!model_) {
    drag_.reset();
    return;
  }
  if (dropped && !drag_->canceled) {
    PlaceDraggedBranches();
  }
  const bool canceled = drag_->canceled;
  drag_.reset();

  // The drag selected the branches it took along; select what the user did,
  // in whichever strip the tabs were dropped. A drag that left this strip for
  // another one goes on there.
  DragSession& session = CurrentDragSession();
  if (dropped && !canceled) {
    ui::ListSelectionModel selection;
    for (const tabs::TabHandle& handle : session.selection) {
      const int index = model_->GetIndexOfTab(handle.Get());
      if (index != TabStripModel::kNoTab) {
        selection.AddIndexToSelection(static_cast<size_t>(index));
      }
    }
    const ui::ListSelectionModel& current =
        model_->selection_model().GetListSelectionModel();
    if (!selection.empty() &&
        selection.selected_indices() != current.selected_indices()) {
      size_t active = static_cast<size_t>(model_->active_index());
      if (!selection.IsSelected(active)) {
        active = *selection.selected_indices().begin();
      }
      selection.set_active(active);
      selection.set_anchor(active);
      model_->SetSelectionFromModel(std::move(selection));
    }
  }
  if (dropped || canceled) {
    session = DragSession();
  }
  Normalize();
}

void TabTreeModel::AddObserver(Observer* observer) {
  observers_.AddObserver(observer);
}

void TabTreeModel::RemoveObserver(Observer* observer) {
  observers_.RemoveObserver(observer);
}

void TabTreeModel::OnTabStripModelChanged(
    TabStripModel* tab_strip_model,
    const TabStripModelChange& change,
    const TabStripSelectionChange& selection) {
  switch (change.type()) {
    case TabStripModelChange::kInserted:
      for (const auto& inserted : change.GetInsert()->contents) {
        OnTabInserted(inserted.tab, inserted.index);
      }
      ScheduleNormalize();
      break;
    case TabStripModelChange::kRemoved:
      for (const auto& removed : change.GetRemove()->contents) {
        OnTabRemoved(removed.tab, removed.remove_reason);
      }
      ScheduleNormalize();
      break;
    case TabStripModelChange::kMoved:
      MarkChangedWhileOff(change.GetMove()->tab);
      ScheduleNormalize();
      break;
    case TabStripModelChange::kReplaced:
    case TabStripModelChange::kSelectionOnly:
      break;
  }

  // Off, folds hide nothing and stay for later.
  if (enabled_ && selection.active_tab_changed() && selection.new_tab &&
      FindNode(selection.new_tab)) {
    ExpandAncestors(selection.new_tab);
  }
}

void TabTreeModel::OnTabWillBeRemoved(tabs::TabInterface* tab, int index) {
  if (closing_all_) {
    return;
  }
  Node* const node = FindNode(tab);
  if (!node || tab->IsPinned()) {
    return;
  }

  // A flat strip closes the tab alone, folded or not, and Chromium picks the
  // next active tab. The tab's children move up to its parent when it goes
  // (OnTabRemoved); its history entry keeps them, so that reopening it makes
  // it their parent again.
  if (!enabled_) {
    if (!node->closing_branch) {
      node->closing_children.clear();
      for (const tabs::TabInterface* child : GetChildren(tab)) {
        node->closing_children.push_back(FindNode(child)->id);
      }
    }
    return;
  }

  Removal removal;
  const bool closes_branch = node->collapsed || node->closes_with_branch;
  removal.closes_branch = closes_branch;
  removal.parent = node->parent;
  const int end = GetBranchEnd(tab);
  for (int i = index + 1; i < end; ++i) {
    tabs::TabInterface* const descendant = model_->GetTabAtIndex(i);
    if (Canonical(descendant) != tab) {
      removal.descendants.push_back(descendant->GetHandle());
    }
  }
  // A folded branch closes with its root, and its tabs remember that for
  // restoring it as a whole (the history entry is made after this).
  if (closes_branch && !removal.descendants.empty() && !node->closing_branch) {
    node->closing_branch = node->id;
    // The root goes first, so keep the parents' ids for the history entries
    // of the tabs below it.
    for (const tabs::TabHandle& handle : removal.descendants) {
      Node* const descendant = base::FindOrNull(nodes_, handle);
      const Node* const parent =
          descendant ? base::FindOrNull(nodes_, descendant->parent) : nullptr;
      if (parent) {
        descendant->closing_parent = parent->id;
      }
    }
  }
  if (!closes_branch && !node->closing_branch) {
    node->closing_children.clear();
    for (const tabs::TabInterface* child : GetChildren(tab)) {
      node->closing_children.push_back(FindNode(child)->id);
    }
  }
  removals_[tab->GetHandle()] = std::move(removal);

  SyncOpeners(tab);
}

void TabTreeModel::OnTabPinnedStateChanged(tabs::TabInterface* tab, int index) {
  MarkChangedWhileOff(tab);
  ScheduleNormalize();
}

void TabTreeModel::TabGroupedStateChanged(
    TabStripModel* tab_strip_model,
    std::optional<tab_groups::TabGroupId> old_group,
    std::optional<tab_groups::TabGroupId> new_group,
    tabs::TabInterface* tab,
    int index) {
  MarkChangedWhileOff(tab);
  ScheduleNormalize();
}

void TabTreeModel::OnSplitTabChanged(const SplitTabChange& change) {
  ScheduleNormalize();
}

void TabTreeModel::WillCloseAllTabs(TabStripModel* tab_strip_model) {
  closing_all_ = true;
}

void TabTreeModel::CloseAllTabsStopped(TabStripModel* tab_strip_model,
                                       CloseAllStoppedReason reason) {
  closing_all_ = false;
  ScheduleNormalize();
}

void TabTreeModel::OnTabStripModelDestroyed(TabStripModel* tab_strip_model) {
  Registry().erase(model_);
  model_ = nullptr;
  nodes_.clear();
  by_id_.clear();
  removals_.clear();
  pending_moves_.clear();
  pending_branch_closes_.clear();
}

void TabTreeModel::MarkChangedWhileOff(const tabs::TabInterface* tab) {
  if (Node* const node = FindNode(tab); node && !enabled_) {
    node->changed_while_off = true;
  }
}

TabTreeModel::Node* TabTreeModel::FindNode(const tabs::TabInterface* tab) {
  return tab ? base::FindOrNull(nodes_, tab->GetHandle()) : nullptr;
}

const TabTreeModel::Node* TabTreeModel::FindNode(
    const tabs::TabInterface* tab) const {
  return tab ? base::FindOrNull(nodes_, tab->GetHandle()) : nullptr;
}

tabs::TabInterface* TabTreeModel::Canonical(tabs::TabInterface* tab) const {
  if (!tab || !tab->IsSplit() || !model_) {
    return tab;
  }
  const split_tabs::SplitTabData* const split =
      model_->GetSplitData(tab->GetSplit().value());
  if (!split) {
    return tab;
  }
  const std::vector<tabs::TabInterface*> tabs = split->ListTabs();
  return tabs.empty() ? tab : tabs.front();
}

bool TabTreeModel::IsDescendantOf(const tabs::TabInterface* tab,
                                  const tabs::TabInterface* ancestor) const {
  int steps = 0;
  for (const tabs::TabInterface* parent = ParentOf(tab);
       parent && steps <= static_cast<int>(nodes_.size());
       parent = ParentOf(parent), ++steps) {
    if (parent == ancestor) {
      return true;
    }
  }
  return false;
}

int TabTreeModel::GetBranchEnd(const tabs::TabInterface* tab,
                               const tabs::TabInterface* ignore) const {
  const int index = model_->GetIndexOfTab(tab);
  CHECK_NE(index, TabStripModel::kNoTab);
  int end = index + 1;
  for (int i = index + 1; i < model_->count(); ++i) {
    tabs::TabInterface* const other = model_->GetTabAtIndex(i);
    if (other == ignore) {
      continue;
    }
    if (Canonical(other) != tab && !IsDescendantOf(other, tab)) {
      break;
    }
    end = i + 1;
  }
  return end;
}

std::vector<tabs::TabInterface*> TabTreeModel::GetChildren(
    const tabs::TabInterface* tab) const {
  std::vector<tabs::TabInterface*> children;
  const tabs::TabHandle handle = tab->GetHandle();
  for (tabs::TabInterface* other : *model_) {
    const Node* const node = FindNode(other);
    if (node && node->parent == handle) {
      children.push_back(other);
    }
  }
  return children;
}

void TabTreeModel::AdoptRestoredChildren(tabs::TabInterface* tab, Node& node) {
  const std::vector<base::Token> children = std::move(node.adopt_children);
  node.adopt_children.clear();
  const int index = tab ? model_->GetIndexOfTab(tab) : TabStripModel::kNoTab;
  if (index == TabStripModel::kNoTab || tab->IsPinned() || tab->IsSplit()) {
    return;
  }
  // When the tab closed, its first child took its place and its level, and
  // adopted its siblings. Walk the tabs below it while they are those
  // children, still where that left them, or tabs of their branches.
  std::set<tabs::TabHandle> adopted;
  const tabs::TabHandle handle = tab->GetHandle();
  for (int i = index + 1; i < model_->count(); ++i) {
    tabs::TabInterface* const below = model_->GetTabAtIndex(i);
    if (below->GetGroup() != tab->GetGroup()) {
      break;
    }
    if (Canonical(below) != below) {
      continue;
    }
    Node* const below_node = FindNode(below);
    if (!below_node) {
      break;
    }
    const bool is_child = std::ranges::contains(children, below_node->id);
    if (is_child && (below_node->parent == node.parent ||
                     adopted.contains(below_node->parent))) {
      below_node->parent = handle;
      below_node->pending_parent.reset();
      adopted.insert(below->GetHandle());
      continue;
    }
    if (std::ranges::any_of(adopted, [&](const tabs::TabHandle& child) {
          return IsDescendantOf(below, child.Get());
        })) {
      continue;
    }
    break;
  }
}

void TabTreeModel::OnTabInserted(tabs::TabInterface* tab, int index) {
  const tabs::TabHandle handle = tab->GetHandle();
  auto [it, is_new] = nodes_.try_emplace(handle);
  Node& node = it->second;
  content::WebContents* const contents = tab->GetContents();

  // A restored tab takes its place in the tree back, on or off.
  if (RestoredTreeState* const restored =
          RestoredTreeState::FromWebContents(contents)) {
    // Keep the saved id, unless another open tab already has it (the same
    // session restored twice).
    if (restored->id && !by_id_.contains(*restored->id)) {
      node.id = *restored->id;
      node.saved = true;
      node.saved_parent = restored->parent;
      node.saved_collapsed = restored->collapsed;
    }
    node.parent = tabs::TabHandle::Null();
    node.pending_parent = restored->parent;
    node.collapsed = restored->collapsed;
    node.adopt_children = std::move(restored->children);
    contents->RemoveUserData(RestoredTreeState::UserDataKey());
  } else if (!enabled_) {
    // A flat strip leaves the tab where Chromium put it, at the top level.
    // The next normalization fits it into the kept tree there.
    if (is_new) {
      node.parent = tabs::TabHandle::Null();
      node.changed_while_off = true;
    }
  } else if (const tabs::TabHandle* const dragged_parent =
                 base::FindOrNull(CurrentDragSession().parents, handle);
             is_new && !node.placed && !tab->IsPinned() && dragged_parent &&
             nodes_.contains(*dragged_parent)) {
    // A dragged branch moved here from another window keeps its shape.
    node.parent = *dragged_parent;
    node.collapsed = CurrentDragSession().collapsed.contains(handle);
  } else if (is_new && !node.placed && !tab->IsPinned()) {
    // Inserted without PlaceNewTab, e.g. duplicated, moved from another window
    // or created by an extension.
    node.collapsed = CurrentDragSession().collapsed.contains(handle);
    tabs::TabInterface* const prev =
        index > 0 ? model_->GetTabAtIndex(index - 1) : nullptr;
    tabs::TabInterface* const next = index + 1 < model_->count()
                                         ? model_->GetTabAtIndex(index + 1)
                                         : nullptr;
    tabs::TabInterface* const opener =
        static_cast<tabs::TabModel*>(tab)->opener();
    if (opener && opener == prev && !prev->IsPinned() && !tab->IsSplit()) {
      // A duplicate becomes a sibling after the branch of its original.
      tabs::TabInterface* const parent = ParentOf(Canonical(prev));
      node.parent = parent ? parent->GetHandle() : tabs::TabHandle::Null();
      pending_moves_.emplace_back(handle, Canonical(prev)->GetHandle());
    } else if (next && !next->IsPinned()) {
      tabs::TabInterface* const parent = ParentOf(next);
      node.parent = parent ? parent->GetHandle() : tabs::TabHandle::Null();
    }
  }

  node.placed = false;
  if (node.id.is_zero()) {
    node.id = base::Token::CreateRandom();
  }
  by_id_[node.id] = handle;
}

void TabTreeModel::OnTabRemoved(tabs::TabInterface* tab,
                                TabRemovedReason reason) {
  const tabs::TabHandle handle = tab->GetHandle();
  auto it = nodes_.find(handle);
  if (it == nodes_.end()) {
    return;
  }
  const Node node = it->second;
  nodes_.erase(it);
  if (tabs::TabHandle* owner = base::FindOrNull(by_id_, node.id);
      owner && *owner == handle) {
    by_id_.erase(node.id);
  }

  std::optional<Removal> removal;
  if (auto removal_it = removals_.find(handle); removal_it != removals_.end()) {
    removal = std::move(removal_it->second);
    removals_.erase(removal_it);
  }

  if (closing_all_ || !model_) {
    return;
  }

  // A flat strip: the tab leaves alone, and its children move up to its
  // parent, so the kept tree stays whole and no parent of it is gone.
  if (!enabled_) {
    const tabs::TabHandle parent =
        nodes_.contains(node.parent) ? node.parent : tabs::TabHandle::Null();
    for (const tabs::TabInterface* child : GetChildren(tab)) {
      FindNode(child)->parent = parent;
    }
    return;
  }

  // The branch stays open when its root only moved to another window. (A tab
  // inside a closing branch didn't mark the tabs below it.)
  if (removal && !TabRemoveReasonUtils::WillDeleteTab(reason) &&
      node.closing_branch == node.id) {
    for (const tabs::TabHandle& descendant : removal->descendants) {
      if (Node* const descendant_node = base::FindOrNull(nodes_, descendant)) {
        descendant_node->closing_parent.reset();
      }
    }
  }

  // A tab inside a branch that is closing closes with the tabs below it, which
  // keep their parents and folds for their history entries.
  if (node.closing_branch && *node.closing_branch != node.id &&
      TabRemoveReasonUtils::WillDeleteTab(reason)) {
    return;
  }

  // Closing a collapsed branch, or one asked to close with its root, closes
  // the whole branch.
  if (removal && removal->closes_branch && !removal->descendants.empty() &&
      TabRemoveReasonUtils::WillDeleteTab(reason)) {
    pending_branch_closes_.emplace_back(node.closing_branch.value_or(node.id),
                                        std::move(removal->descendants));
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&TabTreeModel::CloseBranches,
                                  weak_factory_.GetWeakPtr()));
    return;
  }

  // Otherwise the first child takes the removed tab's place and adopts its
  // siblings.
  const std::vector<tabs::TabInterface*> children = GetChildren(tab);
  if (children.empty()) {
    return;
  }
  Node* const first = FindNode(children.front());
  first->parent = node.parent;
  first->collapsed = first->collapsed || node.collapsed;
  for (size_t i = 1; i < children.size(); ++i) {
    FindNode(children[i])->parent = children.front()->GetHandle();
  }
}

void TabTreeModel::SyncOpeners(const tabs::TabInterface* removing_tab) {
  const Node* const removing_node = FindNode(removing_tab);
  const bool closes_branch =
      removing_node &&
      (removing_node->collapsed || removing_node->closes_with_branch);
  for (tabs::TabInterface* tab : *model_) {
    tabs::TabInterface* const parent = ParentOf(tab);
    if (!parent) {
      continue;
    }
    auto* const tab_model = static_cast<tabs::TabModel*>(tab);
    // Tabs in a collapsed branch that closes with its root shouldn't be picked
    // as the next active tab.
    if (closes_branch && IsDescendantOf(tab, removing_tab)) {
      tab_model->set_opener(nullptr);
    } else if (parent != tab) {
      tab_model->set_opener(parent);
    }
  }
}

bool TabTreeModel::UnfoldAncestors(const tabs::TabInterface* tab) {
  bool changed = false;
  int steps = 0;
  for (const tabs::TabInterface* parent = ParentOf(tab);
       parent && steps <= static_cast<int>(nodes_.size());
       parent = ParentOf(parent), ++steps) {
    Node* const node = FindNode(parent);
    if (node->collapsed) {
      node->collapsed = false;
      changed = true;
    }
  }
  return changed;
}

void TabTreeModel::ExpandAncestors(const tabs::TabInterface* tab) {
  if (UnfoldAncestors(tab)) {
    SaveToSession();
    NotifyChanged();
  }
}

void TabTreeModel::PlaceDraggedBranches() {
  if (!enabled_) {
    return;
  }
  // The dragged tabs, as one run of tabs after the drag has moved them.
  int first = model_->count();
  int last = -1;
  int count = 0;
  for (int i = 0; i < model_->count(); ++i) {
    if (drag_->tabs.contains(model_->GetTabAtIndex(i)->GetHandle())) {
      first = std::min(first, i);
      last = i;
      ++count;
    }
  }
  if (count == 0 || last - first + 1 != count || drag_->roots.empty() ||
      model_->GetTabAtIndex(first)->IsPinned()) {
    return;
  }
  const std::optional<tab_groups::TabGroupId> group =
      model_->GetTabAtIndex(first)->GetGroup();
  auto neighbor = [&](int index) -> tabs::TabInterface* {
    if (index < 0 || index >= model_->count()) {
      return nullptr;
    }
    tabs::TabInterface* const tab = model_->GetTabAtIndex(index);
    return tab->IsPinned() || tab->GetGroup() != group || !FindNode(tab)
               ? nullptr
               : tab;
  };
  tabs::TabInterface* const prev = neighbor(first - 1);
  tabs::TabInterface* const next = neighbor(last + 1);
  tabs::TabInterface* const above = Canonical(prev);

  // Below the tab below's level, its parent would end up in another branch.
  const int min_depth = next ? DepthOf(Canonical(next)) : 0;
  // A collapsed branch above stays closed: the tabs go after it, not into it.
  int max_depth = 0;
  int above_depth = 0;
  if (above) {
    const tabs::TabInterface* outermost_collapsed = nullptr;
    int steps = 0;
    for (const tabs::TabInterface* tab = above;
         tab && steps <= static_cast<int>(nodes_.size());
         tab = ParentOf(tab), ++steps) {
      if (IsFolded(tab)) {
        outermost_collapsed = tab;
      }
    }
    above_depth = DepthOf(above);
    max_depth =
        outermost_collapsed ? DepthOf(outermost_collapsed) : above_depth + 1;
  }
  // The dragged branches stay within the deepest level.
  max_depth = std::min(max_depth, kTabTreeMaxDepth - drag_->height);
  max_depth = std::max(max_depth, min_depth);

  auto handle_at = [&](int index) {
    return index >= 0 && index < model_->count()
               ? model_->GetTabAtIndex(index)->GetHandle()
               : tabs::TabHandle::Null();
  };
  const bool at_start =
      handle_at(first - 1) == drag_->prev && handle_at(last + 1) == drag_->next;
  // Moving sideways counts from the level the tabs would take otherwise.
  const int base_depth =
      at_start ? drag_->depth : std::clamp(above_depth, min_depth, max_depth);
  const int depth =
      std::clamp(base_depth + drag_->levels, min_depth, max_depth);

  // The new parent is the tab above, or its ancestor one level up from
  // `depth`.
  tabs::TabInterface* parent = depth > 0 ? above : nullptr;
  for (int level = above_depth; parent && level >= depth; --level) {
    parent = ParentOf(parent);
  }
  const tabs::TabHandle parent_handle =
      parent ? parent->GetHandle() : tabs::TabHandle::Null();

  bool changed = false;
  for (const auto& [root, original_parent] : drag_->roots) {
    Node* const node = FindNode(root.Get());
    if (node && node->parent != parent_handle) {
      node->parent = parent_handle;
      node->pending_parent.reset();
      changed = true;
    }
  }
  if (changed) {
    NotifyChanged();
  }
}

base::ScopedClosureRunner TabTreeModel::SuspendNormalize() {
  ++normalize_suspended_;
  return base::ScopedClosureRunner(base::BindOnce(
      [](base::WeakPtr<TabTreeModel> tree) {
        if (tree && --tree->normalize_suspended_ == 0) {
          tree->ScheduleNormalize();
        }
      },
      weak_factory_.GetWeakPtr()));
}

bool TabTreeModel::IsDragged(const tabs::TabInterface* tab) const {
  return enabled_ && drag_ && tab && drag_->tabs.contains(tab->GetHandle());
}

void TabTreeModel::ScheduleNormalize() {
  if (normalize_scheduled_) {
    return;
  }
  normalize_scheduled_ = true;
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(&TabTreeModel::Normalize, weak_factory_.GetWeakPtr()));
}

bool TabTreeModel::CanNormalize() const {
  // A drag moves tabs through places they don't stay in; EndDrag normalizes.
  // A branch waiting to close still has its tabs: normalizing them now would
  // lift and unfold them, and save that, right before they close.
  // CloseBranches normalizes when it is done.
  return model_ && !closing_all_ && !drag_ && !normalize_suspended_ &&
         pending_branch_closes_.empty();
}

void TabTreeModel::Normalize() {
  normalize_scheduled_ = false;
  if (!CanNormalize()) {
    return;
  }
  RestoreInvariants();
  SaveToSession();
  if (enabled_) {
    NotifyChanged();
  }
}

void TabTreeModel::RestoreInvariants() {
  // Move duplicates after the branch of their original. The moves notify
  // kMoved, which schedules another pass; this one already sees them.
  std::vector<std::pair<tabs::TabHandle, tabs::TabHandle>> moves;
  std::swap(moves, pending_moves_);
  for (const auto& [tab_handle, original_handle] : moves) {
    tabs::TabInterface* const tab = tab_handle.Get();
    tabs::TabInterface* const original = original_handle.Get();
    if (!FindNode(tab) || !FindNode(original)) {
      continue;
    }
    const int from = model_->GetIndexOfTab(tab);
    const int to = GetBranchEnd(original, tab) - 1;
    if (to > from) {
      model_->MoveWebContentsAt(from, to, /*select_after_move=*/false);
    }
  }

  // Resolve restored parents that are in the strip now.
  for (auto& [handle, node] : nodes_) {
    if (!node.pending_parent) {
      continue;
    }
    const tabs::TabHandle* const parent =
        base::FindOrNull(by_id_, *node.pending_parent);
    if (parent && *parent != handle) {
      node.parent = *parent;
      node.pending_parent.reset();
    }
  }

  // Restored tabs take back the children their first child adopted, outer
  // ones first.
  for (tabs::TabInterface* tab : *model_) {
    if (Node* const node = FindNode(tab);
        node && !node->adopt_children.empty()) {
      AdoptRestoredChildren(tab, *node);
    }
  }

  // The parents of the tabs changed while the tree was off, as they were
  // before this pass, for the children such a tab left behind.
  std::map<tabs::TabHandle, tabs::TabHandle> left_parents;
  for (const auto& [handle, node] : nodes_) {
    if (node.changed_while_off) {
      left_parents[handle] = node.parent;
    }
  }

  // Pinned tabs are outside the tree.
  const int first_unpinned = model_->IndexOfFirstNonPinnedTab();
  for (int i = 0; i < first_unpinned; ++i) {
    if (Node* const node = FindNode(model_->GetTabAtIndex(i))) {
      node->parent = tabs::TabHandle::Null();
      node->pending_parent.reset();
    }
  }

  // Walk the unpinned tabs keeping the path from the root to the previous tab.
  // A tab's parent has to be on that path; otherwise the tab was moved out of
  // its parent's branch and, with its own branch, takes the level of the tab
  // below that branch, so the tabs below keep their places.
  std::vector<tabs::TabInterface*> path;
  // Tabs at the deepest level whose children were lifted beside them, with the
  // parent the children got there. The path loses such a tab once its first
  // child takes its place, and its other children follow.
  std::map<const tabs::TabInterface*, tabs::TabInterface*> lifted_into;
  std::optional<tab_groups::TabGroupId> group;
  // zelium: a branch never spans two workspaces, and the tabs pinned in a
  // workspace stay outside the tree.
  const WorkspaceModel* const workspaces = WorkspaceModel::ForModel(model_);
  std::string workspace;
  for (int i = first_unpinned; i < model_->count(); ++i) {
    tabs::TabInterface* const tab = model_->GetTabAtIndex(i);
    Node* const node = FindNode(tab);
    if (!node) {
      continue;
    }

    const std::string tab_workspace =
        workspaces ? workspaces->GetWorkspaceOf(tab) : std::string();
    if (tab->GetGroup() != group || tab_workspace != workspace) {
      path.clear();
      lifted_into.clear();
      group = tab->GetGroup();
      workspace = tab_workspace;
    }
    if (workspaces && workspaces->IsPinned(tab)) {
      node->parent = tabs::TabHandle::Null();
      node->pending_parent.reset();
      node->collapsed = false;
      path.clear();
      lifted_into.clear();
      continue;
    }

    // The second tab of a split shares the first tab's place.
    if (tabs::TabInterface* const split_first = Canonical(tab);
        split_first != tab) {
      const Node* const first = FindNode(split_first);
      node->parent = first ? first->parent : tabs::TabHandle::Null();
      node->collapsed = false;
      continue;
    }

    tabs::TabInterface* parent = Canonical(ParentOf(tab));
    auto on_path = parent ? std::ranges::find(path, parent) : path.end();
    if (parent && on_path == path.end()) {
      if (tabs::TabInterface* const* const lifted =
              base::FindOrNull(lifted_into, parent)) {
        on_path = std::ranges::find(path, *lifted);
        parent = on_path == path.end() ? parent : *lifted;
      }
    }
    if (node->changed_while_off) {
      // A tab opened, moved, pinned or grouped while the tree was off fits in
      // where it stands: below its own parent if that is still above it, or
      // below the parent of the tab under its branch if that is deeper, so it
      // never cuts the branch it landed in two. With neither, at the top level.
      std::optional<ptrdiff_t> level;
      if (parent && on_path != path.end()) {
        level = on_path - path.begin();
      }
      if (const int after = GetBranchEnd(tab); after < model_->count()) {
        tabs::TabInterface* const next = model_->GetTabAtIndex(after);
        tabs::TabInterface* const next_parent = Canonical(ParentOf(next));
        const bool same_place =
            next->GetGroup() == group &&
            (!workspaces || (workspaces->GetWorkspaceOf(next) == workspace &&
                             !workspaces->IsPinned(next)));
        if (const auto below = next_parent && same_place
                                   ? std::ranges::find(path, next_parent)
                                   : path.end();
            below != path.end() && (!level || below - path.begin() > *level)) {
          level = below - path.begin();
        }
      }
      on_path = level ? path.begin() + *level : path.end();
      parent = level ? *on_path : nullptr;
      node->pending_parent.reset();
    } else if (parent && on_path == path.end()) {
      const tabs::TabInterface* const lost_parent = parent;
      parent = nullptr;
      node->pending_parent.reset();
      // A parent that moved away while the tree was off leaves its children
      // to the closest of its old ancestors still above them, as if it had
      // closed.
      if (left_parents.contains(lost_parent->GetHandle())) {
        const tabs::TabInterface* ancestor = lost_parent;
        for (size_t steps = 0; ancestor && steps <= nodes_.size(); ++steps) {
          const tabs::TabHandle* const left =
              base::FindOrNull(left_parents, ancestor->GetHandle());
          ancestor =
              Canonical(left ? (nodes_.contains(*left) ? left->Get() : nullptr)
                             : ParentOf(ancestor));
          if (const auto found =
                  ancestor ? std::ranges::find(path, ancestor) : path.end();
              found != path.end()) {
            parent = *found;
            on_path = found;
            break;
          }
        }
      }
      // Otherwise the tab keeps its own branch, so look below that.
      if (!parent) {
        if (const int after = GetBranchEnd(tab); after < model_->count()) {
          tabs::TabInterface* const next = model_->GetTabAtIndex(after);
          tabs::TabInterface* const next_parent = Canonical(ParentOf(next));
          if (next->GetGroup() == group && next_parent && next_parent != tab) {
            on_path = std::ranges::find(path, next_parent);
            if (on_path != path.end()) {
              parent = next_parent;
            }
          }
        }
      }
    }

    // Deeper than the deepest level, the tab becomes a sibling there.
    if (parent && on_path - path.begin() >= kTabTreeMaxDepth) {
      on_path = path.begin() + (kTabTreeMaxDepth - 1);
      lifted_into[parent] = *on_path;
      parent = *on_path;
    }
    if (parent) {
      path.erase(on_path + 1, path.end());
      node->parent = parent->GetHandle();
    } else {
      path.clear();
      node->parent = tabs::TabHandle::Null();
    }
    path.push_back(tab);
  }

  // A collapsed tab without children has nothing to hide.
  for (tabs::TabInterface* tab : *model_) {
    Node* const node = FindNode(tab);
    if (node && node->collapsed && CountDescendants(tab) == 0) {
      node->collapsed = false;
    }
  }

  // The active tab may have landed in a folded branch, e.g. a restored one.
  // Off, folds hide nothing and stay for later.
  if (tabs::TabInterface* const active = model_->GetActiveTab();
      enabled_ && active) {
    UnfoldAncestors(Canonical(active));
  }

  for (auto& [handle, node] : nodes_) {
    node.changed_while_off = false;
  }
}

void TabTreeModel::CloseBranches() {
  base::WeakPtr<TabTreeModel> self = weak_factory_.GetWeakPtr();
  while (self && !pending_branch_closes_.empty()) {
    auto [root_id, tabs] = std::move(pending_branch_closes_.front());
    pending_branch_closes_.erase(pending_branch_closes_.begin());
    CloseBranch(root_id, std::move(tabs));
  }
  if (self) {
    ScheduleNormalize();
  }
}

void TabTreeModel::CloseBranch(base::Token root_id,
                               std::vector<tabs::TabHandle> tabs) {
  base::WeakPtr<TabTreeModel> self = weak_factory_.GetWeakPtr();
  for (const tabs::TabHandle& handle : tabs) {
    if (!self || !model_ || closing_all_) {
      return;
    }
    tabs::TabInterface* const tab = handle.Get();
    Node* const node = FindNode(tab);
    if (!node) {
      continue;
    }
    const int index = model_->GetIndexOfTab(tab);
    if (index == TabStripModel::kNoTab) {
      continue;
    }
    node->closing_branch = root_id;
    model_->CloseWebContentsAt(index,
                               TabCloseTypes::CLOSE_USER_GESTURE |
                                   TabCloseTypes::CLOSE_CREATE_HISTORICAL_TAB);
  }
}

void TabTreeModel::SaveToSession() {
  if (!model_ || closing_all_) {
    return;
  }
  SessionService* const session_service =
      SessionServiceFactory::GetForProfile(model_->profile());
  if (!session_service) {
    return;
  }

  for (tabs::TabInterface* tab : *model_) {
    Node* const node = FindNode(tab);
    if (!node) {
      continue;
    }
    // Most nodes survive a normalization unchanged. Only format tokens
    // and allocate the session map for nodes we will actually write.
    const std::optional<base::Token> parent = SessionParent(*node);
    if (node->saved && node->saved_parent == parent &&
        node->saved_collapsed == node->collapsed) {
      continue;
    }

    content::WebContents* const contents = tab->GetContents();
    const SessionID window_id =
        sessions::SessionTabHelper::IdForWindowContainingTab(contents);
    const SessionID tab_id = sessions::SessionTabHelper::IdForTab(contents);
    if (!window_id.is_valid() || !tab_id.is_valid()) {
      continue;
    }
    for (const auto& [key, value] : GetExtraData(tab, /*for_history=*/false)) {
      session_service->AddTabExtraData(window_id, tab_id, key.c_str(), value);
    }
    node->saved = true;
    node->saved_parent = parent;
    node->saved_collapsed = node->collapsed;
  }
}

void TabTreeModel::OnEnabledChanged() {
  const bool enabled = pref_registrar_.prefs()->GetBoolean(kTreeTabsPref);
  if (enabled == enabled_) {
    return;
  }
  enabled_ = enabled;
  // The kept tree doesn't change: turned off, the strip only stops showing it
  // and acting on it. Duplicates still to move after their originals stay
  // where they are.
  pending_moves_.clear();
  if (enabled_ && model_) {
    // Turned on, it shows the tree as it was kept. Tabs changed since the last
    // pass fit in first (or after the drag or restore that holds it up).
    if (CanNormalize()) {
      RestoreInvariants();
    }
    // The tabs the user is on stay in sight: the folded branches holding them
    // unfold.
    for (const size_t index :
         model_->selection_model().GetListSelectionModel().selected_indices()) {
      UnfoldAncestors(
          Canonical(model_->GetTabAtIndex(static_cast<int>(index))));
    }
    if (tabs::TabInterface* const active = model_->GetActiveTab()) {
      UnfoldAncestors(Canonical(active));
    }
    SaveToSession();
  }
  NotifyChanged();
}

void TabTreeModel::NotifyChanged() {
  for (Observer& observer : observers_) {
    observer.OnTabTreeChanged();
  }
}

std::optional<base::Token> TabTreeModel::SessionParent(const Node& node) const {
  if (const Node* const parent = base::FindOrNull(nodes_, node.parent)) {
    return parent->id;
  }
  return node.pending_parent;
}

std::map<std::string, std::string> TabTreeModel::GetExtraData(
    const tabs::TabInterface* tab,
    bool for_history) const {
  const Node* const node = FindNode(tab);
  if (!node) {
    return {};
  }
  std::string parent;
  if (for_history && node->closing_parent) {
    parent = node->closing_parent->ToString();
  } else if (const auto id = SessionParent(*node)) {
    parent = id->ToString();
  }
  std::map<std::string, std::string> extra_data = {
      {kIdKey, node->id.ToString()},
      {kParentKey, parent},
      {kCollapsedKey, node->collapsed ? "1" : ""},
  };
  if (!for_history) {
    extra_data[kTabTreeClosedBranchKey] = "";
    extra_data[kChildrenKey] = "";
    return extra_data;
  }
  if (node->closing_branch) {
    extra_data[kTabTreeClosedBranchKey] = node->closing_branch->ToString();
  }
  if (!node->closing_children.empty()) {
    std::vector<std::string> children;
    for (const base::Token& child : node->closing_children) {
      children.push_back(child.ToString());
    }
    extra_data[kChildrenKey] = base::JoinString(children, ",");
  }
  return extra_data;
}

}  // namespace zelium
