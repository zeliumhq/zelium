// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/tabs/workspaces/empty_tab.h"

#include <algorithm>
#include <memory>
#include <set>
#include <utility>

#include "base/containers/map_util.h"
#include "base/no_destructor.h"
#include "build/build_config.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/tabs/helium_pins_util.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model_delegate.h"
#include "chrome/browser/ui/tabs/workspaces/workspace_model.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"
#include "ui/base/base_window.h"
#include "ui/color/color_provider.h"

namespace zelium {

namespace {

// Marks the WebContents of an empty tab for as long as it lives, and paints
// its blank document in the page background colour of the window's theme
// rather than white.
class EmptyTabMarker : public content::WebContentsUserData<EmptyTabMarker>,
                       public content::WebContentsObserver {
 public:
  ~EmptyTabMarker() override { --live_count_; }

  // The strip checks every row on each layout. Avoid searching each
  // WebContents' user data when no window has an empty tab. Like the
  // WebContents themselves, the markers live on the UI thread.
  static bool MayExist() { return live_count_ != 0; }

  void UpdateBackground() {
    web_contents()->SetPageBaseBackgroundColor(
        web_contents()->GetColorProvider().GetColor(
            kColorWebContentsBackground));
  }

  // content::WebContentsObserver:
  void OnColorProviderChanged() override { UpdateBackground(); }

 private:
  friend class content::WebContentsUserData<EmptyTabMarker>;

  explicit EmptyTabMarker(content::WebContents* contents)
      : content::WebContentsUserData<EmptyTabMarker>(*contents),
        content::WebContentsObserver(contents) {
    ++live_count_;
  }

  static inline int live_count_ = 0;

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

WEB_CONTENTS_USER_DATA_KEY_IMPL(EmptyTabMarker);

// The restored windows that showed their empty tab, until their tabs are
// restored.
std::set<SessionID>& RestoredEmptyTabWindows() {
  static base::NoDestructor<std::set<SessionID>> windows;
  return *windows;
}

}  // namespace

bool UsesEmptyTab(const Profile* profile) {
  return profile && !profile->IsOffTheRecord();
}

bool UsesEmptyTab(const TabStripModel& model) {
  return model.delegate() && model.delegate()->IsNormalWindow() &&
         UsesEmptyTab(model.profile());
}

bool IsEmptyTab(const content::WebContents* contents) {
  return contents && EmptyTabMarker::MayExist() &&
         EmptyTabMarker::FromWebContents(contents);
}

bool IsEmptyTab(const tabs::TabInterface* tab) {
  return tab && EmptyTabMarker::MayExist() && IsEmptyTab(tab->GetContents());
}

bool ShowEmptyTab(TabStripModel& model) {
  if (!UsesEmptyTab(model) || model.closing_all()) {
    return false;
  }
  for (int i = 0; i < model.count(); ++i) {
    if (IsEmptyTab(model.GetTabAtIndex(i))) {
      if (i != model.active_index()) {
        model.ActivateTabAt(i);
      }
      return true;
    }
  }

  content::WebContents::CreateParams params(model.profile());
#if defined(USE_AURA)
  if (BrowserWindowInterface* const browser =
          model.delegate()->GetBrowserWindowInterface();
      browser && browser->GetWindow() &&
      browser->GetWindow()->GetNativeWindow()) {
    params.context = browser->GetWindow()->GetNativeWindow();
  }
#endif
  std::unique_ptr<content::WebContents> contents =
      content::WebContents::Create(params);
  EmptyTabMarker::CreateForWebContents(contents.get());
  EmptyTabMarker* const marker = EmptyTabMarker::FromWebContents(contents.get());
  model.InsertWebContentsAt(model.count(), std::move(contents),
                            AddTabTypes::ADD_ACTIVE);
  // The window's colours reach the contents once it is in the strip.
  marker->UpdateBackground();
  return true;
}

void CloseInactiveEmptyTabs(TabStripModel& model) {
  if (model.closing_all()) {
    return;
  }
  for (int i = model.count() - 1; i >= 0; --i) {
    if (i != model.active_index() && IsEmptyTab(model.GetTabAtIndex(i))) {
      model.CloseWebContentsAt(i, TabCloseTypes::CLOSE_NONE);
    }
  }
}

bool PrepareUserClose(TabStripModel& model,
                      const std::vector<tabs::TabHandle>& tab_handles) {
  if (!UsesEmptyTab(model) || tab_handles.empty()) {
    return false;
  }
  tabs::TabInterface* const active = model.GetActiveTab();
  const auto closes = [&tab_handles](const tabs::TabInterface* tab) {
    return std::ranges::find(tab_handles, tab->GetHandle()) !=
           tab_handles.end();
  };
  if (!active || !closes(active)) {
    return false;
  }
  if (IsEmptyTab(active)) {
    return tab_handles.size() == 1;
  }

  // The same tabs TabStripModel::DetermineNewSelectedIndex() would take in
  // the workspace shown.
  for (int i = 0; i < model.count(); ++i) {
    tabs::TabInterface* const tab = model.GetTabAtIndex(i);
    if (!closes(tab) && !IsEmptyTab(tab) && !IsHiddenByWorkspace(model, i) &&
        !model.IsTabCollapsed(i) &&
        !helium_pins::WouldShowHibernatedPin(model, i)) {
      return false;
    }
  }
  ShowEmptyTab(model);
  return false;
}

void StashRestoredEmptyTab(
    SessionID window_id,
    const std::map<std::string, std::string>& extra_data) {
  const std::string* const value =
      base::FindOrNull(extra_data, kEmptyTabWindowKey);
  if (window_id.is_valid() && value && *value == "1") {
    RestoredEmptyTabWindows().insert(window_id);
  }
}

bool TakeRestoredEmptyTab(SessionID window_id) {
  return RestoredEmptyTabWindows().erase(window_id) > 0;
}

}  // namespace zelium
