// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/tabs/workspaces/workspace_model.h"

#include <algorithm>
#include <set>
#include <utility>

#include "base/auto_reset.h"
#include "base/logging.h"
#include "base/containers/map_util.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/no_destructor.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/single_thread_task_runner.h"
#include "base/token.h"
#include "base/values.h"
#include "chrome/browser/performance_manager/public/user_tuning/user_tuning_utils.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/resource_coordinator/lifecycle_unit_state.mojom.h"
#include "chrome/browser/sessions/session_service.h"
#include "chrome/browser/sessions/session_service_factory.h"
#include "chrome/browser/ui/tabs/tab_change_type.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model_delegate.h"
#include "chrome/browser/ui/tabs/workspaces/empty_tab.h"
#include "chrome/browser/ui/tabs/zelium/workspace_prefs.h"
#include "chrome/grit/zelium_strings.h"
#include "components/performance_manager/public/performance_manager.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "components/sessions/content/session_tab_helper.h"
#include "components/split_tabs/split_tab_id.h"
#include "components/tabs/public/tab_collection.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_user_data.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/page_transition_types.h"

namespace zelium {

namespace {

// Session extra data of a tab.
constexpr char kWorkspaceKey[] = "zelium.workspace";
constexpr char kPinnedKey[] = "zelium.workspace_pinned";
constexpr char kTitleKey[] = "zelium.workspace_title";
constexpr char kHomeKey[] = "zelium.workspace_home";
// Window extra data: the workspace the window shows.
constexpr char kActiveKey[] = "zelium.active_workspace";

constexpr char kIdField[] = "id";
constexpr char kNameField[] = "name";
constexpr char kIconField[] = "icon";
constexpr char kPinsCollapsedField[] = "pins_collapsed";

std::map<const TabStripModel*, WorkspaceModel*>& Registry() {
  static base::NoDestructor<std::map<const TabStripModel*, WorkspaceModel*>>
      registry;
  return *registry;
}

WorkspaceModel::CreatedCallbackList& CreatedCallbacks() {
  static base::NoDestructor<WorkspaceModel::CreatedCallbackList> callbacks;
  return *callbacks;
}

// The workspace restored windows showed, by window id, until their first tab
// arrives.
std::map<SessionID, std::string>& RestoredWindows() {
  static base::NoDestructor<std::map<SessionID, std::string>> windows;
  return *windows;
}

// Carries a restored tab's workspace state until the tab is inserted.
class RestoredWorkspaceState
    : public content::WebContentsUserData<RestoredWorkspaceState> {
 public:
  ~RestoredWorkspaceState() override = default;

  std::string workspace;
  bool pinned = false;
  std::u16string title;
  GURL home;

 private:
  friend class content::WebContentsUserData<RestoredWorkspaceState>;

  explicit RestoredWorkspaceState(content::WebContents* contents)
      : content::WebContentsUserData<RestoredWorkspaceState>(*contents) {}

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

WEB_CONTENTS_USER_DATA_KEY_IMPL(RestoredWorkspaceState);

std::string NewId() {
  return base::Token::CreateRandom().ToString();
}

Workspace DefaultWorkspace() {
  return {"default", l10n_util::GetStringUTF8(IDS_ZELIUM_WORKSPACE_DEFAULT_NAME),
          std::string()};
}

base::ListValue ToList(const std::vector<Workspace>& workspaces) {
  base::ListValue list;
  for (const Workspace& workspace : workspaces) {
    base::DictValue dict = base::DictValue()
                               .Set(kIdField, workspace.id)
                               .Set(kNameField, workspace.name)
                               .Set(kIconField, workspace.icon);
    if (workspace.pins_collapsed) {
      dict.Set(kPinsCollapsedField, true);
    }
    list.Append(std::move(dict));
  }
  return list;
}

void Write(PrefService& prefs, const std::vector<Workspace>& workspaces) {
  prefs.SetList(kWorkspacesPref, ToList(workspaces));
}

GURL WithoutRef(const GURL& url) {
  if (!url.has_ref()) {
    return url;
  }
  GURL::Replacements replacements;
  replacements.ClearRef();
  return url.ReplaceComponents(replacements);
}

GURL CurrentUrl(const tabs::TabInterface* tab) {
  content::WebContents* const contents = tab ? tab->GetContents() : nullptr;
  if (!contents) {
    return GURL();
  }
  const content::NavigationEntry* const entry =
      contents->GetController().GetLastCommittedEntry();
  if (entry && !entry->IsInitialEntry()) {
    return entry->GetURL();
  }
  // A restored tab that hasn't loaded yet has a pending entry only.
  const content::NavigationEntry* const visible =
      contents->GetController().GetVisibleEntry();
  return visible ? visible->GetURL() : contents->GetVisibleURL();
}

// Whether the tab's page is not in memory: discarded, or restored and never
// shown since.
bool IsUnloaded(content::WebContents* contents) {
  return contents->WasDiscarded() || contents->GetController().NeedsReload();
}

}  // namespace

std::vector<Workspace> GetWorkspaces(const PrefService& prefs) {
  std::vector<Workspace> workspaces;
  std::set<std::string> ids;
  for (const base::Value& value : prefs.GetList(kWorkspacesPref)) {
    const base::DictValue* const dict = value.GetIfDict();
    if (!dict) {
      continue;
    }
    const std::string* const id = dict->FindString(kIdField);
    if (!id || id->empty() || !ids.insert(*id).second) {
      continue;
    }
    const std::string* const name = dict->FindString(kNameField);
    const std::string* const icon = dict->FindString(kIconField);
    workspaces.push_back(
        {*id, name ? *name : std::string(), icon ? *icon : std::string(),
         dict->FindBool(kPinsCollapsedField).value_or(false)});
  }
  if (workspaces.empty()) {
    workspaces.push_back(DefaultWorkspace());
  }
  return workspaces;
}

std::string AddWorkspace(PrefService& prefs,
                         const std::string& name,
                         const std::string& icon,
                         const std::string& after_id) {
  std::vector<Workspace> workspaces = GetWorkspaces(prefs);
  auto after = std::ranges::find(workspaces, after_id, &Workspace::id);
  const std::string id = NewId();
  workspaces.insert(after == workspaces.end() ? after : after + 1,
                    {id, name, icon});
  Write(prefs, workspaces);
  return id;
}

void RenameWorkspace(PrefService& prefs,
                     const std::string& id,
                     const std::string& name) {
  std::vector<Workspace> workspaces = GetWorkspaces(prefs);
  auto it = std::ranges::find(workspaces, id, &Workspace::id);
  if (it == workspaces.end() || it->name == name) {
    return;
  }
  it->name = name;
  Write(prefs, workspaces);
}

void SetWorkspaceIcon(PrefService& prefs,
                      const std::string& id,
                      const std::string& icon) {
  std::vector<Workspace> workspaces = GetWorkspaces(prefs);
  auto it = std::ranges::find(workspaces, id, &Workspace::id);
  if (it == workspaces.end() || it->icon == icon) {
    return;
  }
  it->icon = icon;
  Write(prefs, workspaces);
}

void SetWorkspacePinsCollapsed(PrefService& prefs,
                               const std::string& id,
                               bool collapsed) {
  std::vector<Workspace> workspaces = GetWorkspaces(prefs);
  auto it = std::ranges::find(workspaces, id, &Workspace::id);
  if (it == workspaces.end() || it->pins_collapsed == collapsed) {
    return;
  }
  it->pins_collapsed = collapsed;
  Write(prefs, workspaces);
}

void MoveWorkspace(PrefService& prefs, const std::string& id, int index) {
  std::vector<Workspace> workspaces = GetWorkspaces(prefs);
  auto it = std::ranges::find(workspaces, id, &Workspace::id);
  if (it == workspaces.end()) {
    return;
  }
  Workspace workspace = std::move(*it);
  workspaces.erase(it);
  index = std::clamp(index, 0, static_cast<int>(workspaces.size()));
  workspaces.insert(workspaces.begin() + index, std::move(workspace));
  Write(prefs, workspaces);
}

void RemoveWorkspace(PrefService& prefs, const std::string& id) {
  std::vector<Workspace> workspaces = GetWorkspaces(prefs);
  if (workspaces.size() < 2) {
    return;
  }
  if (std::erase_if(workspaces, [&id](const Workspace& workspace) {
        return workspace.id == id;
      })) {
    Write(prefs, workspaces);
  }
}

namespace {
bool g_number_keys_select_tabs = false;
}  // namespace

base::ScopedClosureRunner SelectTabsWithNumberKeys(bool select_tabs) {
  g_number_keys_select_tabs = select_tabs;
  return base::ScopedClosureRunner(
      base::BindOnce([] { g_number_keys_select_tabs = false; }));
}

bool NumberKeysSelectTabs() {
  return g_number_keys_select_tabs;
}

bool IsHiddenByWorkspace(const TabStripModel& model, int index) {
  const WorkspaceModel* const workspaces = WorkspaceModel::ForModel(&model);
  return workspaces && model.ContainsIndex(index) &&
         workspaces->IsHidden(model.GetTabAtIndex(index));
}

WorkspaceModel::Record::Record() = default;
WorkspaceModel::Record::Record(const Record&) = default;
WorkspaceModel::Record& WorkspaceModel::Record::operator=(const Record&) =
    default;
WorkspaceModel::Record::~Record() = default;

WorkspaceModel::WorkspaceModel(TabStripModel* model) : model_(model) {
  Registry()[model_] = this;
  PrefService* const prefs =
      model_->profile() ? model_->profile()->GetPrefs() : nullptr;
  if (prefs) {
    pref_registrar_.Init(prefs);
    pref_registrar_.Add(
        kWorkspacesPref,
        base::BindRepeating(&WorkspaceModel::OnWorkspacesPrefChanged,
                            base::Unretained(this)));
    workspaces_ = GetWorkspaces(*prefs);
  } else {
    workspaces_ = {DefaultWorkspace()};
  }
  active_id_ = workspaces_.front().id;
  model_->AddObserver(this);
  for (tabs::TabInterface* tab : *model_) {
    OnTabInserted(tab);
  }
  CreatedCallbacks().Notify(this);
}

WorkspaceModel::~WorkspaceModel() {
  if (model_) {
    model_->RemoveObserver(this);
    Registry().erase(model_);
  }
}

// static
WorkspaceModel* WorkspaceModel::ForModel(const TabStripModel* model) {
  WorkspaceModel* const* const found = base::FindOrNull(Registry(), model);
  return found ? *found : nullptr;
}

// static
WorkspaceModel* WorkspaceModel::ForTab(const tabs::TabInterface* tab) {
  if (!tab || Registry().empty()) {
    return nullptr;
  }
  // The reset buttons ask once per row. Walk up from the tab, including
  // through splits and groups, instead of searching each strip for its index.
  const tabs::TabCollection* root = tab->GetParentCollection();
  if (!root) {
    return nullptr;
  }
  while (const auto* parent = root->GetParentCollection()) {
    root = parent;
  }
  for (const auto& [model, workspaces] : Registry()) {
    if (model->Root() == root) {
      return workspaces;
    }
  }
  return nullptr;
}

// static
base::CallbackListSubscription WorkspaceModel::RegisterCreatedCallback(
    CreatedCallbackList::CallbackType callback) {
  return CreatedCallbacks().Add(std::move(callback));
}

// static
void WorkspaceModel::StashRestoredState(
    content::WebContents* contents,
    const std::map<std::string, std::string>& extra_data) {
  const std::string* const workspace =
      base::FindOrNull(extra_data, kWorkspaceKey);
  if (!contents || !workspace || workspace->empty()) {
    return;
  }
  RestoredWorkspaceState::CreateForWebContents(contents);
  RestoredWorkspaceState* const state =
      RestoredWorkspaceState::FromWebContents(contents);
  state->workspace = *workspace;
  const std::string* const pinned = base::FindOrNull(extra_data, kPinnedKey);
  state->pinned = pinned && *pinned == "1";
  if (const std::string* const title = base::FindOrNull(extra_data, kTitleKey)) {
    state->title = base::UTF8ToUTF16(*title);
  }
  if (const std::string* const home = base::FindOrNull(extra_data, kHomeKey)) {
    state->home = GURL(*home);
  }
}

// static
void WorkspaceModel::StashRestoredWindowState(
    SessionID window_id,
    const std::map<std::string, std::string>& extra_data) {
  const std::string* const active = base::FindOrNull(extra_data, kActiveKey);
  if (window_id.is_valid() && active && !active->empty()) {
    RestoredWindows()[window_id] = *active;
  }
  StashRestoredEmptyTab(window_id, extra_data);
}

// static
std::map<std::string, std::string> WorkspaceModel::GetSessionExtraData(
    content::WebContents* contents) {
  tabs::TabInterface* const tab =
      contents ? tabs::TabInterface::MaybeGetFromContents(contents) : nullptr;
  const WorkspaceModel* const workspaces = ForTab(tab);
  const Record* const record = workspaces ? workspaces->FindRecord(tab) : nullptr;
  return record ? record->GetSessionData().ToMap()
                : std::map<std::string, std::string>();
}

// static
std::map<std::string, std::string> WorkspaceModel::GetWindowExtraData(
    const TabStripModel* model) {
  const WorkspaceModel* const workspaces = ForModel(model);
  if (!workspaces) {
    return {};
  }
  return {{kActiveKey, workspaces->active_id_},
          {kEmptyTabWindowKey,
           IsEmptyTab(model->GetActiveTab()) ? "1" : std::string()}};
}

WorkspaceModel::SessionData WorkspaceModel::Record::GetSessionData() const {
  return {workspace, pinned, base::UTF16ToUTF8(title),
          pinned ? home.spec() : std::string()};
}

std::map<std::string, std::string> WorkspaceModel::SessionData::ToMap() const {
  return {{kWorkspaceKey, workspace},
          {kPinnedKey, pinned ? "1" : ""},
          {kTitleKey, title},
          {kHomeKey, home}};
}

void WorkspaceModel::PlaceNewTab(const tabs::TabInterface* tab,
                                 bool pinned,
                                 int& index,
                                 std::optional<tab_groups::TabGroupId>& group) {
  if (pinned || !tab) {
    return;
  }
  std::string workspace = active_id_;
  bool workspace_pinned = false;
  if (content::WebContents* const contents = tab->GetContents()) {
    if (const RestoredWorkspaceState* const state =
            RestoredWorkspaceState::FromWebContents(contents)) {
      if (Find(state->workspace)) {
        workspace = state->workspace;
      }
      workspace_pinned = state->pinned;
    }
  }
  const Range range = GetRange(workspace);
  const int first = workspace_pinned ? range.first : range.pinned_end;
  const int end = workspace_pinned ? range.pinned_end : range.end;
  if (index < first || index > end) {
    index = end;
    group.reset();
  }
  // A tab group at the border belongs to the workspace on its other side.
  if (group && (index == first || index == end)) {
    const auto in_group = [&](int i) {
      return model_->ContainsIndex(i) && model_->GetTabAtIndex(i)->GetGroup() &&
             *model_->GetTabAtIndex(i)->GetGroup() == *group;
    };
    if (!in_group(index - 1) || !in_group(index)) {
      if ((index == first && !in_group(index)) ||
          (index == end && !in_group(index - 1))) {
        group.reset();
      }
    }
  }
  if (workspace_pinned) {
    group.reset();
  }
}

int WorkspaceModel::GetIndexOf(const std::string& id) const {
  auto it = std::ranges::find(workspaces_, id, &Workspace::id);
  return it == workspaces_.end() ? -1
                                 : static_cast<int>(it - workspaces_.begin());
}

const Workspace* WorkspaceModel::Find(const std::string& id) const {
  auto it = std::ranges::find(workspaces_, id, &Workspace::id);
  return it == workspaces_.end() ? nullptr : &*it;
}

std::string WorkspaceModel::GetWorkspaceOf(const tabs::TabInterface* tab) const {
  const Record* const record = FindRecord(tab);
  return record ? record->workspace : std::string();
}

bool WorkspaceModel::IsTabIn(const tabs::TabInterface* tab,
                             const std::string& id) const {
  if (!tab) {
    return false;
  }
  if (tab->IsPinned()) {
    return true;
  }
  const Record* const record = FindRecord(tab);
  return !record || record->workspace == id;
}

bool WorkspaceModel::IsHidden(const tabs::TabInterface* tab) const {
  return tab && (IsEmptyTab(tab) || !IsTabIn(tab, active_id_));
}

bool WorkspaceModel::IsPinned(const tabs::TabInterface* tab) const {
  const Record* const record = FindRecord(tab);
  return record && record->pinned && tab && !tab->IsPinned();
}

bool WorkspaceModel::HasPinnedTabs(const std::string& id) const {
  // GetRange() counts only the pinned prefix. Its first record answers
  // this question even while a rearrangement is pending. Layout asks on
  // every pass, including hover changes in a single workspace.
  const Record* const head = FirstInWorkspace(id);
  return head && head->pinned;
}

const WorkspaceModel::Record* WorkspaceModel::FirstInWorkspace(
    const std::string& id) const {
  // The iterator allocates a traversal stack. Avoid it when the first tab
  // already answers the question, as it usually does in one workspace.
  const int first = model_->IndexOfFirstNonPinnedTab();
  if (first >= model_->count()) {
    return nullptr;
  }
  const Record* const head = FindRecord(model_->GetTabAtIndex(first));
  if (head && head->workspace == id) {
    return head;
  }
  int next = 0;
  for (const auto* tab : *model_) {
    if (next++ <= first) {
      continue;
    }
    const Record* const record = FindRecord(tab);
    if (record && record->workspace == id) {
      return record;
    }
  }
  return nullptr;
}

tabs::TabInterface* WorkspaceModel::GetLastActiveTab(
    const std::string& id) const {
  const tabs::TabHandle* const last = base::FindOrNull(last_active_, id);
  return last ? last->Get() : nullptr;
}

void WorkspaceModel::SetPinned(tabs::TabInterface* tab,
                               bool pinned,
                               bool move) {
  Record* const record = FindRecord(tab);
  if (!record || tab->IsPinned() || record->pinned == pinned) {
    return;
  }
  const int index = model_->GetIndexOfTab(tab);
  if (index == TabStripModel::kNoTab) {
    return;
  }
  // A pinned tab stands alone: out of its tab group, and a split moves as
  // one, which the arrange pass keeps together.
  const Range range = GetRange(record->workspace);
  record->pinned = pinned;
  record->home = pinned ? CurrentUrl(tab) : GURL();
  // A tab pinned into collapsed pinned tabs would vanish: they open.
  if (pinned) {
    SetPinsCollapsed(record->workspace, false);
  }
  if (move && !tab->IsSplit()) {
    const int to = pinned ? range.pinned_end : range.pinned_end - 1;
    model_->MoveWebContentsAt(index, std::clamp(to, 0, model_->count() - 1),
                              /*select_after_move=*/false, std::nullopt);
  }
  ScheduleArrange();
  SaveToSession();
  NotifyTabsChanged();
}

std::u16string WorkspaceModel::GetCustomTitle(
    const tabs::TabInterface* tab) const {
  const Record* const record = FindRecord(tab);
  return record ? record->title : std::u16string();
}

void WorkspaceModel::SetCustomTitle(tabs::TabInterface* tab,
                                    const std::u16string& title) {
  Record* const record = FindRecord(tab);
  if (!record || record->title == title) {
    return;
  }
  record->title = title;
  SaveToSession();
  // The row and the window's title show it.
  model_->NotifyTabChanged(tab, TabChangeType::kAll);
  NotifyTabsChanged();
}

void WorkspaceModel::RequestRename(tabs::TabInterface* tab) {
  if (!FindRecord(tab)) {
    return;
  }
  for (Observer& observer : observers_) {
    observer.OnTabRenameRequested(tab);
  }
}

GURL WorkspaceModel::GetHomeUrl(const tabs::TabInterface* tab) const {
  const Record* const record = FindRecord(tab);
  return record && record->pinned ? record->home : GURL();
}

bool WorkspaceModel::IsAwayFromHome(const tabs::TabInterface* tab) const {
  const GURL home = GetHomeUrl(tab);
  // A tab unloaded by a close comes back at its home anyway.
  const Record* const record = FindRecord(tab);
  if (!home.is_valid() || (record && record->reset_on_activation)) {
    return false;
  }
  const GURL current = CurrentUrl(tab);
  return current.is_valid() && WithoutRef(current) != WithoutRef(home);
}

void WorkspaceModel::ResetToHome(tabs::TabInterface* tab) {
  const GURL home = GetHomeUrl(tab);
  if (!home.is_valid() || !tab->GetContents()) {
    return;
  }
  tab->GetContents()->GetController().LoadURL(
      home, content::Referrer(), ui::PAGE_TRANSITION_AUTO_BOOKMARK,
      std::string());
}

void WorkspaceModel::ReplaceHomeWithCurrent(tabs::TabInterface* tab) {
  Record* const record = FindRecord(tab);
  if (!record || !record->pinned) {
    return;
  }
  const GURL current = CurrentUrl(tab);
  if (!current.is_valid() || current == record->home) {
    return;
  }
  record->home = current;
  SaveToSession();
  NotifyTabsChanged();
}

std::vector<tabs::TabHandle> WorkspaceModel::InterceptClosingPins(
    std::vector<tabs::TabHandle> tab_handles) {
  std::vector<tabs::TabInterface*> unloading;
  std::erase_if(tab_handles, [&](tabs::TabHandle handle) {
    tabs::TabInterface* const tab = handle.Get();
    if (!tab || !IsPinned(tab) || !tab->GetContents()) {
      return false;
    }
    content::WebContents* const contents = tab->GetContents();
    if (IsUnloaded(contents) || contents->IsCrashed()) {
      // An unloaded pinned tab closes, as a middle click closes it in Zen.
      return false;
    }
    unloading.push_back(tab);
    return true;
  });
  if (unloading.empty()) {
    return tab_handles;
  }

  // The active tab gives way first, to the workspace's first unpinned tab or
  // a loaded tab of it that stays, else to the empty tab.
  tabs::TabInterface* const active = model_->GetActiveTab();
  if (active && std::ranges::find(unloading, active) != unloading.end()) {
    const auto stays = [&](tabs::TabInterface* tab) {
      return std::ranges::find(unloading, tab) == unloading.end() &&
             std::ranges::find(tab_handles, tab->GetHandle()) ==
                 tab_handles.end();
    };
    const Range range = GetRange(active_id_);
    tabs::TabInterface* replacement = nullptr;
    for (int i = range.pinned_end; !replacement && i < range.end; ++i) {
      if (stays(model_->GetTabAtIndex(i))) {
        replacement = model_->GetTabAtIndex(i);
      }
    }
    for (int i = range.first; !replacement && i < range.pinned_end; ++i) {
      content::WebContents* const contents = model_->GetWebContentsAt(i);
      if (stays(model_->GetTabAtIndex(i)) && !IsUnloaded(contents)) {
        replacement = model_->GetTabAtIndex(i);
      }
    }
    base::AutoReset<bool> activating(&activating_, true);
    if (replacement) {
      model_->ActivateTabAt(model_->GetIndexOfTab(replacement));
    } else if (!ShowEmptyTab(*model_)) {
      model_->delegate()->AddTabAt(GURL(), -1, /*foreground=*/true);
    }
  }

  for (tabs::TabInterface* tab : unloading) {
    Record* const record = FindRecord(tab);
    content::WebContents* const contents = tab->GetContents();
    if (!record || !contents || tab == model_->GetActiveTab()) {
      continue;
    }
    record->reset_on_activation = IsAwayFromHome(tab);
    if (base::WeakPtr<performance_manager::PageNode> page_node =
            performance_manager::PerformanceManager::
                GetPrimaryPageNodeForWebContents(contents)) {
      performance_manager::user_tuning::DiscardPage(
          page_node.get(), ::mojom::LifecycleUnitDiscardReason::EXTERNAL,
          /*ignore_minimum_time_in_background=*/true);
    }
  }
  return tab_handles;
}

void WorkspaceModel::Activate(std::string id, bool open_tab) {
  if (settle_drag_callback_) {
    base::WeakPtr<WorkspaceModel> self = GetWeakPtr();
    settle_drag_callback_.Run();
    if (!self) {
      return;
    }
  }
  if (!Find(id)) {
    return;
  }
  const bool changed = id != active_id_;
  tabs::TabInterface* const active = model_->GetActiveTab();

  // A drag moves the tabs it holds by their selection, so the active tab
  // stays the dragged one.
  if (changed && dragged_tabs_callback_) {
    if (const std::optional<std::vector<tabs::TabInterface*>> dragged =
            dragged_tabs_callback_.Run()) {
      if (!CanCarryDraggedTabs(*dragged)) {
        return;
      }
      SetActive(id);
      return;
    }
  }

  SetActive(id);
  if (!changed && active && IsTabIn(active, id)) {
    return;
  }

  // The tab the workspace showed last, else its first unpinned tab, else the
  // first of its pinned tabs that is loaded, as Zen picks. An unloaded pinned
  // tab is never woken for this, not even the one shown last: a pinned tab
  // closed while it showed is unloaded and stays the last one.
  int target = TabStripModel::kNoTab;
  if (const tabs::TabHandle* const last = base::FindOrNull(last_active_, id)) {
    tabs::TabInterface* const tab = last->Get();
    const int index = tab ? model_->GetIndexOfTab(tab) : TabStripModel::kNoTab;
    if (index != TabStripModel::kNoTab && GetWorkspaceOf(tab) == id &&
        !(IsPinned(tab) && tab->GetContents() &&
          IsUnloaded(tab->GetContents()))) {
      target = index;
    }
  }
  if (target == TabStripModel::kNoTab) {
    const Range range = GetRange(id);
    if (range.pinned_end < range.end) {
      target = range.pinned_end;
    } else if (range.first < range.pinned_end) {
      int next = 0;
      for (auto* tab : *model_) {
        const int i = next++;
        if (i < range.first) {
          continue;
        }
        if (i >= range.pinned_end) {
          break;
        }
        content::WebContents* const contents = tab->GetContents();
        if (contents && !IsUnloaded(contents)) {
          target = i;
          break;
        }
      }
    }
  }

  base::AutoReset<bool> activating(&activating_, true);
  if (target != TabStripModel::kNoTab) {
    model_->ActivateTabAt(target);
  } else if (open_tab && (!active || !active->IsPinned()) &&
             !IsEmptyTab(active) && !ShowEmptyTab(*model_)) {
    // A workspace with nothing to show shows the empty tab, unless an
    // Essential shows: it stays. Without an empty tab it gets a new tab.
    model_->delegate()->AddTabAt(GURL(), -1, /*foreground=*/true);
  }
}

void WorkspaceModel::ActivateAt(int index) {
  if (index >= 0 && index < static_cast<int>(workspaces_.size())) {
    Activate(workspaces_[index].id);
  }
}

void WorkspaceModel::ActivateRelative(int delta) {
  ActivateAt(active_index() + delta);
}

void WorkspaceModel::MoveTabsToWorkspace(
    const std::vector<tabs::TabInterface*>& tabs,
    const std::string& id) {
  if (!Find(id)) {
    return;
  }
  // The tabs that move, with the rest of their tab groups and splits, in the
  // order of the strip.
  const auto moves = [&tabs](const tabs::TabInterface* other) {
    return std::ranges::any_of(tabs, [other](const tabs::TabInterface* tab) {
      return tab && !tab->IsPinned() &&
             (other == tab ||
              (tab->GetGroup() && other->GetGroup() == tab->GetGroup()) ||
              (tab->GetSplit() && other->GetSplit() == tab->GetSplit()));
    });
  };
  std::vector<tabs::TabInterface*> unit;
  for (tabs::TabInterface* const other : *model_) {
    const Record* const record = FindRecord(other);
    if (record && record->workspace != id && !IsEmptyTab(other) &&
        moves(other)) {
      unit.push_back(other);
    }
  }
  if (unit.empty()) {
    return;
  }
  tabs::TabInterface* const active = model_->GetActiveTab();
  if (id != active_id_ && std::ranges::find(unit, active) != unit.end()) {
    // The window keeps the workspace it shows: an unpinned tab that stays
    // takes the active one's place, else a loaded pinned tab, else the empty
    // tab, as when the active tab closes.
    const Range range = GetRange(active_id_);
    const auto stays = [&unit](tabs::TabInterface* tab) {
      return std::ranges::find(unit, tab) == unit.end();
    };
    tabs::TabInterface* replacement = nullptr;
    for (int i = range.pinned_end; !replacement && i < range.end; ++i) {
      if (stays(model_->GetTabAtIndex(i))) {
        replacement = model_->GetTabAtIndex(i);
      }
    }
    for (int i = range.first; !replacement && i < range.pinned_end; ++i) {
      content::WebContents* const contents = model_->GetWebContentsAt(i);
      if (stays(model_->GetTabAtIndex(i)) && contents &&
          !IsUnloaded(contents)) {
        replacement = model_->GetTabAtIndex(i);
      }
    }
    base::AutoReset<bool> activating(&activating_, true);
    if (replacement) {
      model_->ActivateTabAt(model_->GetIndexOfTab(replacement));
    } else if (!ShowEmptyTab(*model_)) {
      model_->delegate()->AddTabAt(GURL(), -1, /*foreground=*/true);
    }
  } else if (id != active_id_ && active &&
             std::ranges::any_of(unit, [this](tabs::TabInterface* tab) {
               return model_->IsTabSelected(model_->GetIndexOfTab(tab));
             })) {
    // An Essential or the empty tab stays active: the selection shrinks to
    // it, so that no command acts on the tabs that went out of sight.
    base::AutoReset<bool> activating(&activating_, true);
    model_->ActivateTabAt(model_->GetIndexOfTab(active));
  }
  for (tabs::TabInterface* const tab : unit) {
    if (Record* const record = FindRecord(tab)) {
      record->workspace = id;
      record->pinned = false;
      record->home = GURL();
      record->reset_on_activation = false;
    }
  }
  // The arrange pass gathers them into the range of `id`.
  ScheduleArrange();
  SaveToSession();
  NotifyTabsChanged();
}

bool WorkspaceModel::CanCarryDraggedTabs(
    const std::vector<tabs::TabInterface*>& tabs) const {
  tabs::TabInterface* const active = model_->GetActiveTab();
  return active && std::ranges::find(tabs, active) != tabs.end() &&
         std::ranges::none_of(tabs, [](const tabs::TabInterface* tab) {
           return tab && !tab->IsPinned() && tab->GetGroup();
         });
}

void WorkspaceModel::CarryDraggedTabs(
    const std::vector<tabs::TabInterface*>& tabs,
    const std::string& id) {
  if (!Find(id)) {
    return;
  }
  std::vector<tabs::TabInterface*> unit;
  for (tabs::TabInterface* const tab : tabs) {
    if (!tab || model_->GetIndexOfTab(tab) == TabStripModel::kNoTab ||
        tab->IsPinned() || tab->GetGroup()) {
      continue;
    }
    unit.push_back(tab);
    if (tab->GetSplit()) {
      for (tabs::TabInterface* const other : *model_) {
        if (other != tab && other->GetSplit() == tab->GetSplit()) {
          unit.push_back(other);
        }
      }
    }
  }
  bool moved = false;
  for (tabs::TabInterface* const tab : unit) {
    Record* const record = FindRecord(tab);
    if (!record || record->workspace == id) {
      continue;
    }
    VLOG(1) << "workspaces: a drag carries a tab from " << record->workspace
            << " to " << id;
    record->workspace = id;
    record->pinned = false;
    record->home = GURL();
    record->reset_on_activation = false;
    moved = true;
  }
  // The workspace shows the active tab once it lands there.
  if (tabs::TabInterface* const active = model_->GetActiveTab();
      active && std::ranges::find(unit, active) != unit.end()) {
    last_active_[id] = active->GetHandle();
  }
  if (moved) {
    ScheduleArrange();
    SaveToSession();
    NotifyTabsChanged();
  }
}

void WorkspaceModel::SetDraggedTabsCallback(DraggedTabsCallback callback) {
  dragged_tabs_callback_ = std::move(callback);
}

void WorkspaceModel::SetSettleDragCallback(base::RepeatingClosure callback) {
  settle_drag_callback_ = std::move(callback);
}

bool WorkspaceModel::HasUnpinnedTabs() const {
  const Range range = GetRange(active_id_);
  return range.pinned_end < range.end;
}

void WorkspaceModel::Rename(const std::string& id, const std::string& name) {
  if (PrefService* const prefs = pref_registrar_.prefs()) {
    RenameWorkspace(*prefs, id, name);
  }
}

void WorkspaceModel::SetIcon(const std::string& id, const std::string& icon) {
  if (PrefService* const prefs = pref_registrar_.prefs()) {
    SetWorkspaceIcon(*prefs, id, icon);
  }
}

void WorkspaceModel::SetPinsCollapsed(const std::string& id, bool collapsed) {
  if (PrefService* const prefs = pref_registrar_.prefs()) {
    SetWorkspacePinsCollapsed(*prefs, id, collapsed);
  }
}

void WorkspaceModel::Unload(const std::string& id) {
  const Range range = GetRange(id);
  for (int i = range.first; i < range.end; ++i) {
    if (i == model_->active_index()) {
      continue;
    }
    content::WebContents* const contents = model_->GetWebContentsAt(i);
    if (!contents || contents->WasDiscarded() || contents->IsCrashed()) {
      continue;
    }
    if (base::WeakPtr<performance_manager::PageNode> page_node =
            performance_manager::PerformanceManager::
                GetPrimaryPageNodeForWebContents(contents)) {
      performance_manager::user_tuning::DiscardPage(
          page_node.get(), ::mojom::LifecycleUnitDiscardReason::EXTERNAL,
          /*ignore_minimum_time_in_background=*/true);
    }
  }
}

std::string WorkspaceModel::CreateWorkspace(const std::string& name,
                                            const std::string& icon,
                                            bool open_tab) {
  PrefService* const prefs = pref_registrar_.prefs();
  if (!prefs) {
    return std::string();
  }
  const std::string id = AddWorkspace(*prefs, name, icon, active_id_);
  // The pref observer has added it by now.
  Activate(id, open_tab);
  return id;
}

void WorkspaceModel::DeleteWorkspace(const std::string& id) {
  PrefService* const prefs = pref_registrar_.prefs();
  if (!prefs || workspaces_.size() < 2 || !Find(id)) {
    return;
  }
  RemoveWorkspace(*prefs, id);
}

void WorkspaceModel::DeleteWorkspaceIfEmpty(const std::string& id) {
  for (const auto& [strip, window] : Registry()) {
    if (window->pref_registrar_.prefs() == pref_registrar_.prefs() &&
        window->FirstInWorkspace(id)) {
      return;
    }
  }
  DeleteWorkspace(id);
}

void WorkspaceModel::AddObserver(Observer* observer) {
  observers_.AddObserver(observer);
}

void WorkspaceModel::RemoveObserver(Observer* observer) {
  observers_.RemoveObserver(observer);
}

void WorkspaceModel::OnTabStripModelChanged(
    TabStripModel* tab_strip_model,
    const TabStripModelChange& change,
    const TabStripSelectionChange& selection) {
  bool changed = false;
  switch (change.type()) {
    case TabStripModelChange::kInserted:
      for (const auto& contents : change.GetInsert()->contents) {
        OnTabInserted(contents.tab);
      }
      changed = true;
      break;
    case TabStripModelChange::kRemoved:
      for (const auto& contents : change.GetRemove()->contents) {
        if (contents.remove_reason != TabRemovedReason::kInsertedIntoOtherTabStrip) {
          // The record goes with the tab; a tab dragged to another window
          // keeps its workspace if that window has it.
        }
        records_.erase(contents.tab->GetHandle());
      }
      changed = true;
      break;
    case TabStripModelChange::kMoved:
      if (!arranging_) {
        ScheduleArrange();
      }
      break;
    default:
      break;
  }
  if (selection.active_tab_changed() && !tab_strip_model->empty() &&
      (IsEmptyTab(selection.old_contents) ||
       IsEmptyTab(selection.new_contents))) {
    // The empty tab closes once another tab takes its place. The session
    // keeps whether the window shows it.
    if (!IsEmptyTab(selection.new_contents) &&
        !tab_strip_model->closing_all()) {
      base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE, base::BindOnce(
                         [](base::WeakPtr<WorkspaceModel> self) {
                           if (self && self->model_) {
                             CloseInactiveEmptyTabs(*self->model_);
                           }
                         },
                         GetWeakPtr()));
    }
    SaveWindowToSession();
  }
  if (selection.active_tab_changed() && !tab_strip_model->empty()) {
    tabs::TabInterface* const tab = selection.new_tab;
    if (change.type() == TabStripModelChange::kRemoved && tab &&
        !tab->IsPinned() && !IsEmptyTab(tab) &&
        !activating_ && GetWorkspaceOf(tab) != active_id_ &&
        !FirstInWorkspace(active_id_)) {
      // The workspace's last tab closed: it shows the empty tab instead of
      // the window switching away, or a new tab without one.
      last_active_[GetWorkspaceOf(tab)] = tab->GetHandle();
      base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE, base::BindOnce(
                         [](base::WeakPtr<WorkspaceModel> self,
                            std::string workspace) {
                           if (self && self->model_ &&
                               self->active_id_ == workspace) {
                             base::AutoReset<bool> activating(
                                 &self->activating_, true);
                             if (!ShowEmptyTab(*self->model_)) {
                               self->model_->delegate()->AddTabAt(
                                   GURL(), -1, /*foreground=*/true);
                             }
                           }
                         },
                         GetWeakPtr(), active_id_));
    } else {
      OnActiveTabChanged(tab);
    }
  }
  if (changed) {
    ScheduleArrange();
    SaveToSession();
    NotifyTabsChanged();
  }
}

void WorkspaceModel::OnTabPinnedStateChanged(tabs::TabInterface* tab,
                                             int index) {
  Record* const record = FindRecord(tab);
  if (!record) {
    return;
  }
  // An Essential that is removed from the Essentials joins the workspace
  // shown, at the top of its unpinned tabs.
  if (!tab->IsPinned()) {
    record->workspace = active_id_;
    record->pinned = false;
  }
  ScheduleArrange();
  SaveToSession();
  NotifyTabsChanged();
}

void WorkspaceModel::OnTabStripModelDestroyed(TabStripModel* tab_strip_model) {
  Registry().erase(model_);
  model_ = nullptr;
}

WorkspaceModel::Record* WorkspaceModel::FindRecord(
    const tabs::TabInterface* tab) {
  return tab ? base::FindOrNull(records_, tab->GetHandle()) : nullptr;
}

const WorkspaceModel::Record* WorkspaceModel::FindRecord(
    const tabs::TabInterface* tab) const {
  return tab ? base::FindOrNull(records_, tab->GetHandle()) : nullptr;
}

void WorkspaceModel::OnTabInserted(tabs::TabInterface* tab) {
  // The empty tab belongs to no workspace and shows in all of them.
  if (!tab || IsEmptyTab(tab)) {
    return;
  }
  Record& record = records_[tab->GetHandle()];
  record.workspace = active_id_;
  VLOG(1) << "workspaces: tab inserted into " << active_id_;
  if (content::WebContents* const contents = tab->GetContents()) {
    if (const RestoredWorkspaceState* const state =
            RestoredWorkspaceState::FromWebContents(contents)) {
      if (Find(state->workspace)) {
        record.workspace = state->workspace;
        record.pinned = state->pinned;
        record.title = state->title;
        record.home = state->home;
      }
      contents->RemoveUserData(RestoredWorkspaceState::UserDataKey());
    }
  }
  // A restored window shows the workspace it showed; its first tab brings it.
  if (records_.size() == 1) {
    const SessionID window_id =
        tab->GetContents()
            ? sessions::SessionTabHelper::IdForWindowContainingTab(
                  tab->GetContents())
            : SessionID::InvalidValue();
    if (auto it = RestoredWindows().find(window_id);
        it != RestoredWindows().end()) {
      if (Find(it->second)) {
        SetActive(it->second);
      }
      RestoredWindows().erase(it);
    }
  }
}

void WorkspaceModel::OnActiveTabChanged(tabs::TabInterface* tab) {
  if (!tab || tab->IsPinned()) {
    return;
  }
  const std::string workspace = GetWorkspaceOf(tab);
  if (workspace.empty()) {
    return;
  }
  const tabs::TabHandle previous =
      std::exchange(last_active_[workspace], tab->GetHandle());
  // Collapsed pinned tabs show the one the workspace shows.
  if (const Workspace* const space = Find(workspace);
      space && space->pins_collapsed && previous != tab->GetHandle()) {
    NotifyTabsChanged();
  }
  // A pinned tab unloaded by a close comes back at its home.
  if (Record* const record = FindRecord(tab);
      record && record->reset_on_activation) {
    record->reset_on_activation = false;
    ResetToHome(tab);
  }
  if (workspace != active_id_ && !activating_) {
    SetActive(workspace);
  }
}

void WorkspaceModel::OnWorkspacesPrefChanged() {
  PrefService* const prefs = pref_registrar_.prefs();
  std::vector<Workspace> workspaces = GetWorkspaces(*prefs);
  if (workspaces == workspaces_) {
    return;
  }
  const std::vector<Workspace> old = std::move(workspaces_);
  workspaces_ = std::move(workspaces);

  // The tabs of a workspace that is gone close; a window that showed it shows
  // its neighbour.
  if (!Find(active_id_)) {
    auto it = std::ranges::find(old, active_id_, &Workspace::id);
    const int old_index = static_cast<int>(it - old.begin());
    const int index = std::clamp(old_index - 1, 0,
                                 static_cast<int>(workspaces_.size()) - 1);
    Activate(workspaces_[index].id);
  }
  std::vector<content::WebContents*> orphans;
  for (tabs::TabInterface* tab : *model_) {
    const Record* const record = FindRecord(tab);
    if (record && !tab->IsPinned() && !Find(record->workspace)) {
      orphans.push_back(tab->GetContents());
    }
  }
  for (content::WebContents* contents : orphans) {
    const int index = model_->GetIndexOfWebContents(contents);
    if (index != TabStripModel::kNoTab) {
      model_->CloseWebContentsAt(index,
                                 TabCloseTypes::CLOSE_CREATE_HISTORICAL_TAB);
    }
  }
  for (Observer& observer : observers_) {
    observer.OnWorkspacesChanged();
  }
}

void WorkspaceModel::SetActive(const std::string& id) {
  if (id == active_id_ || !Find(id)) {
    return;
  }
  const std::string from = active_id_;
  active_id_ = id;
  const int direction = GetIndexOf(id) >= GetIndexOf(from) ? 1 : -1;
  SaveWindowToSession();
  for (Observer& observer : observers_) {
    observer.OnActiveWorkspaceChanged(from, id, direction);
  }
}

WorkspaceModel::Range WorkspaceModel::GetRange(const std::string& id) const {
  Range range;
  range.first = -1;
  // Indexed lookups start over at the root of the collection for each tab.
  const int first = model_->IndexOfFirstNonPinnedTab();
  int next = 0;
  for (const auto* tab : *model_) {
    const int i = next++;
    if (i < first) {
      continue;
    }
    const Record* const record = FindRecord(tab);
    if (!record || record->workspace != id) {
      if (range.first >= 0) {
        break;
      }
      continue;
    }
    if (range.first < 0) {
      range.first = i;
      range.pinned_end = i;
    }
    if (record->pinned && range.pinned_end == i) {
      range.pinned_end = i + 1;
    }
    range.end = i + 1;
  }
  if (range.first < 0) {
    range.first = range.pinned_end = range.end = model_->count();
  }
  return range;
}

void WorkspaceModel::ScheduleArrange() {
  if (arrange_scheduled_ || closing_all_) {
    return;
  }
  arrange_scheduled_ = true;
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(
                     [](base::WeakPtr<WorkspaceModel> self) {
                       if (self) {
                         self->arrange_scheduled_ = false;
                         self->Arrange();
                       }
                     },
                     GetWeakPtr()));
}

void WorkspaceModel::Arrange() {
  if (!model_ || model_->empty()) {
    return;
  }
  // The units of the strip that move as one: a tab, a split, a tab group.
  struct Unit {
    int first = 0;
    int size = 1;
    std::string workspace;
    bool pinned = false;
    // The empty tab, which stays after every workspace.
    bool empty = false;
    std::optional<tab_groups::TabGroupId> group;
    std::optional<split_tabs::SplitTabId> split;
  };
  const auto collect = [this]() {
    std::vector<Unit> units;
    for (int i = model_->IndexOfFirstNonPinnedTab(); i < model_->count();) {
      tabs::TabInterface* const tab = model_->GetTabAtIndex(i);
      Unit unit;
      unit.first = i;
      unit.group = tab->GetGroup();
      unit.split = unit.group ? std::nullopt : tab->GetSplit();
      const Record* const record = FindRecord(tab);
      unit.workspace = record ? record->workspace : active_id_;
      unit.pinned = record && record->pinned && !unit.group;
      unit.empty = IsEmptyTab(tab);
      int j = i + 1;
      while (j < model_->count() &&
             ((unit.group && model_->GetTabAtIndex(j)->GetGroup() == unit.group) ||
              (unit.split && model_->GetTabAtIndex(j)->GetSplit() == unit.split))) {
        ++j;
      }
      unit.size = j - i;
      units.push_back(std::move(unit));
      i = j;
    }
    return units;
  };

  std::vector<Unit> units = collect();
  // Workspaces in the order their first tab appears, pinned tabs first in
  // each, the order kept otherwise.
  std::vector<std::string> order;
  for (const Unit& unit : units) {
    if (!unit.empty &&
        std::ranges::find(order, unit.workspace) == order.end()) {
      order.push_back(unit.workspace);
    }
  }
  std::vector<Unit> wanted = units;
  std::ranges::stable_sort(wanted, [&order](const Unit& a, const Unit& b) {
    const auto rank = [&order](const Unit& unit) {
      return std::pair(unit.empty ? std::ssize(order)
                                  : std::ranges::find(order, unit.workspace) -
                                        order.begin(),
                       unit.pinned ? 0 : 1);
    };
    return rank(a) < rank(b);
  });
  bool sorted = true;
  for (size_t i = 0; i < units.size(); ++i) {
    if (units[i].first != wanted[i].first) {
      sorted = false;
      break;
    }
  }
  if (sorted) {
    return;
  }

  base::AutoReset<bool> arranging(&arranging_, true);
  // Each wanted unit, by its first tab, goes to the next place in turn. Units
  // already placed are before it, so every move goes to the left.
  std::vector<content::WebContents*> firsts;
  for (const Unit& unit : wanted) {
    firsts.push_back(model_->GetWebContentsAt(unit.first));
  }
  int to = model_->IndexOfFirstNonPinnedTab();
  for (size_t n = 0; n < wanted.size(); ++n) {
    const int from = model_->GetIndexOfWebContents(firsts[n]);
    if (from == TabStripModel::kNoTab) {
      continue;
    }
    const Unit& unit = wanted[n];
    if (from != to) {
      if (unit.group) {
        model_->MoveGroupTo(*unit.group, to);
      } else if (unit.split) {
        model_->MoveSplitTo(*unit.split, to, /*pinned=*/false, std::nullopt);
      } else {
        model_->MoveWebContentsAt(from, to, /*select_after_move=*/false,
                                  std::nullopt);
      }
    }
    to += unit.size;
  }
}

void WorkspaceModel::SaveToSession() {
  if (!model_ || closing_all_ || !model_->profile()) {
    return;
  }
  SessionService* const session_service =
      SessionServiceFactory::GetForProfile(model_->profile());
  if (!session_service) {
    return;
  }
  for (tabs::TabInterface* tab : *model_) {
    Record* const record = FindRecord(tab);
    if (!record) {
      continue;
    }
    SessionData data = record->GetSessionData();
    if (record->saved_data == data) {
      continue;
    }
    content::WebContents* const contents = tab->GetContents();
    const SessionID window_id =
        sessions::SessionTabHelper::IdForWindowContainingTab(contents);
    const SessionID tab_id = sessions::SessionTabHelper::IdForTab(contents);
    if (!window_id.is_valid() || !tab_id.is_valid()) {
      continue;
    }
    for (const auto& [key, value] : data.ToMap()) {
      session_service->AddTabExtraData(window_id, tab_id, key.c_str(), value);
    }
    record->saved_data = std::move(data);
  }
}

void WorkspaceModel::SaveWindowToSession() {
  if (!model_ || model_->empty() || !model_->profile()) {
    return;
  }
  SessionService* const session_service =
      SessionServiceFactory::GetForProfile(model_->profile());
  const SessionID window_id =
      sessions::SessionTabHelper::IdForWindowContainingTab(
          model_->GetWebContentsAt(0));
  if (session_service && window_id.is_valid()) {
    session_service->AddWindowExtraData(window_id, kActiveKey, active_id_);
    session_service->AddWindowExtraData(
        window_id, kEmptyTabWindowKey,
        IsEmptyTab(model_->GetActiveTab()) ? "1" : std::string());
  }
}

void WorkspaceModel::NotifyTabsChanged() {
  for (Observer& observer : observers_) {
    observer.OnWorkspaceTabsChanged();
  }
}

}  // namespace zelium
