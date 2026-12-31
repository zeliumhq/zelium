// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_TABS_WORKSPACES_WORKSPACE_MODEL_H_
#define CHROME_BROWSER_UI_TABS_WORKSPACES_WORKSPACE_MODEL_H_

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "base/callback_list.h"
#include "base/functional/callback.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/observer_list.h"
#include "base/observer_list_types.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "components/prefs/pref_change_registrar.h"
#include "components/sessions/core/session_id.h"
#include "components/tab_groups/tab_group_id.h"
#include "components/tabs/public/tab_interface.h"
#include "url/gurl.h"

class PrefService;
class TabStripModel;

namespace content {
class WebContents;
}  // namespace content

namespace zelium {

// One workspace of the profile, as kWorkspacesPref keeps it.
struct Workspace {
  std::string id;
  std::string name;
  // An emoji, or empty: the switcher then shows a dot.
  std::string icon;
  // Zen's collapsed pinned tabs: the strip shows none of the workspace's
  // pinned tabs but the one it last showed.
  bool pins_collapsed = false;

  friend bool operator==(const Workspace&, const Workspace&) = default;
};

// The workspaces of the profile with `prefs`, never empty: a profile without
// any has one with the default name, which is written to the pref the first
// time it changes.
std::vector<Workspace> GetWorkspaces(const PrefService& prefs);

// Adds a workspace after `after_id` (at the end when it is empty or unknown)
// and returns its id.
std::string AddWorkspace(PrefService& prefs,
                         const std::string& name,
                         const std::string& icon,
                         const std::string& after_id = std::string());
void RenameWorkspace(PrefService& prefs,
                     const std::string& id,
                     const std::string& name);
void SetWorkspaceIcon(PrefService& prefs,
                      const std::string& id,
                      const std::string& icon);
void SetWorkspacePinsCollapsed(PrefService& prefs,
                               const std::string& id,
                               bool collapsed);
// Moves the workspace `id` to `index` in the list.
void MoveWorkspace(PrefService& prefs, const std::string& id, int index);
// Removes the workspace `id` from the list, unless it is the last one.
// Windows close its tabs when they see it gone.
void RemoveWorkspace(PrefService& prefs, const std::string& id);

// Alt+1 to Alt+9 select tabs as in Chromium and Ctrl+1 to Ctrl+9 show the
// workspaces, though both run the numbered tab commands. The browser view marks
// the command of an Alt accelerator with this while the command runs.
base::ScopedClosureRunner SelectTabsWithNumberKeys(bool select_tabs);
// Whether the numbered tab command running now selects a tab rather than a
// workspace.
bool NumberKeysSelectTabs();

// Whether the tab at `index` of `model` belongs to another workspace than the
// one its window shows, or is the window's empty tab. Tab cycling and the
// choice of the tab that follows a closed one skip such tabs.
bool IsHiddenByWorkspace(const TabStripModel& model, int index);

// The workspaces of one window, over its TabStripModel: which workspace each
// unpinned tab belongs to, which one the window shows, and the tabs pinned in
// a workspace. Chromium's pinned tabs are zelium's Essentials and belong to
// none: they show in every workspace.
//
// The tabs of a workspace are one contiguous range of the strip, its pinned
// tabs first. New tabs are placed into the range of the workspace shown, and a
// pass posted after other changes moves stray tabs back into their range, so
// the tree's branches and tab groups never span two workspaces. Activating a
// tab of another workspace, by any means, shows that workspace.
//
// A tab pinned in a workspace is an unpinned tab for Chromium, with a home URL
// it can be reset to and an optional title of the user's. It stays outside
// the tab tree.
class WorkspaceModel : public TabStripModelObserver {
 public:
  class Observer : public base::CheckedObserver {
   public:
    // The profile's list of workspaces changed: one was added, removed,
    // renamed, given another icon or moved.
    virtual void OnWorkspacesChanged() {}
    // The window shows `to` instead of `from`. `direction` is 1 when `to`
    // comes after `from` in the list, -1 when before.
    virtual void OnActiveWorkspaceChanged(const std::string& from,
                                          const std::string& to,
                                          int direction) {}
    // Some tabs changed their workspace, their pinned state in it, or their
    // title of the user's.
    virtual void OnWorkspaceTabsChanged() {}
    // The user asked to give `tab` a title of their own: the strip puts a
    // field over its title.
    virtual void OnTabRenameRequested(tabs::TabInterface* tab) {}
  };

  explicit WorkspaceModel(TabStripModel* model);
  WorkspaceModel(const WorkspaceModel&) = delete;
  WorkspaceModel& operator=(const WorkspaceModel&) = delete;
  ~WorkspaceModel() override;

  // The workspaces of `model`, or of the strip holding `tab`, or nullptr.
  static WorkspaceModel* ForModel(const TabStripModel* model);
  static WorkspaceModel* ForTab(const tabs::TabInterface* tab);

  // Runs `callback` with every model created from now on. Models are created
  // with the first tab of a strip, usually after the strip's views.
  using CreatedCallbackList =
      base::RepeatingCallbackList<void(WorkspaceModel*)>;
  static base::CallbackListSubscription RegisterCreatedCallback(
      CreatedCallbackList::CallbackType callback);

  // Session restore. A restored tab carries its workspace state in session
  // `extra_data` until it is inserted into a strip; a restored window carries
  // the workspace it showed until its first tab arrives.
  static void StashRestoredState(
      content::WebContents* contents,
      const std::map<std::string, std::string>& extra_data);
  static void StashRestoredWindowState(
      SessionID window_id,
      const std::map<std::string, std::string>& extra_data);
  static std::map<std::string, std::string> GetSessionExtraData(
      content::WebContents* contents);
  // The window extra data of the window whose strip is `model`.
  static std::map<std::string, std::string> GetWindowExtraData(
      const TabStripModel* model);

  // Called by TabStripModel::AddTab before `tab` is inserted, after the tab
  // tree placed it: keeps `index` inside the range of the tab's workspace.
  void PlaceNewTab(const tabs::TabInterface* tab,
                   bool pinned,
                   int& index,
                   std::optional<tab_groups::TabGroupId>& group);

  const std::vector<Workspace>& workspaces() const { return workspaces_; }
  const std::string& active_id() const { return active_id_; }
  int GetIndexOf(const std::string& id) const;
  int active_index() const { return GetIndexOf(active_id_); }
  const Workspace* Find(const std::string& id) const;

  // The workspace of `tab`, empty for an Essential.
  std::string GetWorkspaceOf(const tabs::TabInterface* tab) const;
  // Whether the strip shows `tab` while the window shows workspace `id`.
  bool IsTabIn(const tabs::TabInterface* tab, const std::string& id) const;
  // Whether `tab` belongs to another workspace than the one the window shows,
  // or is the empty tab, which the strip never shows.
  bool IsHidden(const tabs::TabInterface* tab) const;

  bool IsPinned(const tabs::TabInterface* tab) const;
  // Whether workspace `id` has tabs pinned in it.
  bool HasPinnedTabs(const std::string& id) const;
  // The tab workspace `id` showed last, or null.
  tabs::TabInterface* GetLastActiveTab(const std::string& id) const;
  // Pins `tab` in its workspace, at the end of the pinned tabs, with its
  // current URL as its home, or unpins it to the start of the other tabs.
  // With `move` false the tab keeps its index, which a drag chose.
  void SetPinned(tabs::TabInterface* tab, bool pinned, bool move = true);

  // The title the user gave `tab`, shown instead of the page's, or empty.
  // Zen's "Change Label…", "Rename…" here. An empty title shows the page's
  // again.
  std::u16string GetCustomTitle(const tabs::TabInterface* tab) const;
  void SetCustomTitle(tabs::TabInterface* tab, const std::u16string& title);
  // Asks the strip to let the user type a title for `tab`.
  void RequestRename(tabs::TabInterface* tab);

  GURL GetHomeUrl(const tabs::TabInterface* tab) const;
  // Whether the pinned `tab` shows another page than its home, ignoring the
  // fragment. Not while it is unloaded to come back at its home.
  bool IsAwayFromHome(const tabs::TabInterface* tab) const;
  // Loads the home URL of the pinned `tab`.
  void ResetToHome(tabs::TabInterface* tab);
  // Makes the page the pinned `tab` shows its home.
  void ReplaceHomeWithCurrent(tabs::TabInterface* tab);

  // Takes the user's close of loaded pinned tabs out of `tab_handles` and
  // unloads them instead, back at their home URL for the next time they
  // show, as Zen's default "reset-unload-switch" does. An unloaded pinned tab
  // closes. An active pinned tab first gives way to another tab of its
  // workspace. Returns the tabs that still close.
  std::vector<tabs::TabHandle> InterceptClosingPins(
      std::vector<tabs::TabHandle> tab_handles);

  // Shows the workspace `id`: its last active tab becomes active, or its first
  // tab, or with none an Essential that is active stays so; otherwise the
  // window shows its empty tab (empty_tab.h).
  // With `open_tab` false, a workspace with nothing to show opens no tab: the
  // window keeps its active tab of another workspace for a while, as it does
  // while the creation form shows.
  // During a tab drag the window switches without activating another tab, and
  // the strip takes the dragged tabs along once the switch has slid in
  // (CarryDraggedTabs()). A drag that holds tabs of a tab group, or not the
  // active tab, keeps the window where it is.
  // `id` is taken by value: the settling may clear a string a caller passes.
  void Activate(std::string id, bool open_tab = true);
  void ActivateAt(int index);
  // Shows the workspace `delta` places away, if there is one.
  void ActivateRelative(int delta);

  // Moves `tabs` (and their splits and tab groups, which share their
  // workspace) to workspace `id`, unpinned, in the order they have. Essentials
  // stay where they are. The window keeps showing the workspace it shows:
  // another of its tabs takes the active one's place, else its empty tab.
  void MoveTabsToWorkspace(const std::vector<tabs::TabInterface*>& tabs,
                           const std::string& id);

  // Whether the workspace shown has unpinned tabs.
  bool HasUnpinnedTabs() const;

  void Rename(const std::string& id, const std::string& name);
  void SetIcon(const std::string& id, const std::string& icon);
  void SetPinsCollapsed(const std::string& id, bool collapsed);
  // Unloads the tabs of workspace `id` but the active one, to free memory.
  void Unload(const std::string& id);

  // Creates a workspace after the one shown and shows it.
  std::string CreateWorkspace(const std::string& name,
                              const std::string& icon,
                              bool open_tab = true);
  // Removes the workspace `id` with its tabs. Not the last workspace.
  void DeleteWorkspace(const std::string& id);
  // Cancelling creation must keep tabs that arrived in any window meanwhile.
  void DeleteWorkspaceIfEmpty(const std::string& id);

  // The tabs of a tab drag running in the window, or nullopt while there is
  // none. The strip's views know the drag and set this.
  using DraggedTabsCallback = base::RepeatingCallback<
      std::optional<std::vector<tabs::TabInterface*>>()>;
  void SetDraggedTabsCallback(DraggedTabsCallback callback);

  // Runs before every switch: the strip lands the tabs of a drag that is let
  // go or over and still waits for a slide, so the switch starts from them.
  void SetSettleDragCallback(base::RepeatingClosure callback);

  // Moves `tabs`, the tabs of a drag, and their splits to workspace `id`,
  // unpinned. Essentials stay where they are. The arrange pass puts them into
  // the range of `id` unless the drag moves them there first.
  void CarryDraggedTabs(const std::vector<tabs::TabInterface*>& tabs,
                        const std::string& id);

  void AddObserver(Observer* observer);
  void RemoveObserver(Observer* observer);

  TabStripModel* model() const { return model_; }
  base::WeakPtr<WorkspaceModel> GetWeakPtr() {
    return weak_factory_.GetWeakPtr();
  }

  // TabStripModelObserver:
  void OnTabStripModelChanged(
      TabStripModel* tab_strip_model,
      const TabStripModelChange& change,
      const TabStripSelectionChange& selection) override;
  void OnTabPinnedStateChanged(tabs::TabInterface* tab, int index) override;
  void OnTabStripModelDestroyed(TabStripModel* tab_strip_model) override;

 private:
  // Compare the values before building the session service's map of keys.
  struct SessionData {
    std::string workspace;
    bool pinned;
    std::string title;
    std::string home;

    bool operator==(const SessionData&) const = default;
    std::map<std::string, std::string> ToMap() const;
  };

  struct Record {
    Record();
    Record(const Record&);
    Record& operator=(const Record&);
    ~Record();

    std::string workspace;
    bool pinned = false;
    // The pinned tab was unloaded by a close: it loads its home URL when it
    // shows again.
    bool reset_on_activation = false;
    std::u16string title;
    GURL home;

    // What was last written to the session.
    std::optional<SessionData> saved_data;
    SessionData GetSessionData() const;
  };

  Record* FindRecord(const tabs::TabInterface* tab);
  const Record* FindRecord(const tabs::TabInterface* tab) const;
  const Record* FirstInWorkspace(const std::string& id) const;

  void OnTabInserted(tabs::TabInterface* tab);
  void OnActiveTabChanged(tabs::TabInterface* tab);
  void OnWorkspacesPrefChanged();
  // Whether a switch can take `tabs`, the tabs of a drag, along: the active
  // tab is among them and none is in a tab group.
  bool CanCarryDraggedTabs(const std::vector<tabs::TabInterface*>& tabs) const;
  // Sets the workspace shown and tells the observers, without activating a
  // tab.
  void SetActive(const std::string& id);

  // The range [first, end) of the strip that holds the tabs of workspace
  // `id`, and where its unpinned tabs start. An empty range is at the end.
  struct Range {
    int first = 0;
    int pinned_end = 0;
    int end = 0;
  };
  Range GetRange(const std::string& id) const;

  void ScheduleArrange();
  // Moves the tabs so that every workspace is one range with its pinned tabs
  // first, keeping their order otherwise.
  void Arrange();
  void SaveToSession();
  void SaveWindowToSession();
  void NotifyTabsChanged();

  raw_ptr<TabStripModel> model_;
  PrefChangeRegistrar pref_registrar_;
  std::vector<Workspace> workspaces_;
  std::string active_id_;
  std::map<tabs::TabHandle, Record> records_;
  // The tab each workspace showed last.
  std::map<std::string, tabs::TabHandle> last_active_;
  bool arrange_scheduled_ = false;
  bool arranging_ = false;
  bool closing_all_ = false;
  // Set while Activate() activates the tab of the workspace it shows.
  bool activating_ = false;
  DraggedTabsCallback dragged_tabs_callback_;
  base::RepeatingClosure settle_drag_callback_;

  base::ObserverList<Observer> observers_;
  base::WeakPtrFactory<WorkspaceModel> weak_factory_{this};
};

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_TABS_WORKSPACES_WORKSPACE_MODEL_H_
