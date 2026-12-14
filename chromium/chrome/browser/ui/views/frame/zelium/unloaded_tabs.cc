// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/frame/zelium/unloaded_tabs.h"

#include <memory>

#include "base/functional/bind.h"
#include "base/memory/raw_ref.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/tabs/zelium/unloaded_tabs_prefs.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/tabs/essentials/essentials_tab_icon.h"
#include "components/prefs/pref_change_registrar.h"
#include "components/prefs/pref_service.h"
#include "ui/base/class_property.h"

namespace zelium {

class UnloadedTabsWatcher;

}  // namespace zelium

DEFINE_UI_CLASS_PROPERTY_TYPE(zelium::UnloadedTabsWatcher*)

namespace zelium {

// Owned by the browser view, so it goes before the profile does.
class UnloadedTabsWatcher {
 public:
  explicit UnloadedTabsWatcher(BrowserView& browser_view)
      : browser_view_(browser_view) {
    pref_registrar_.Init(browser_view.GetProfile()->GetPrefs());
    for (const char* const pref :
         {kDimUnloadedTabsPref, kDimUnloadedEssentialsPref}) {
      pref_registrar_.Add(pref,
                          base::BindRepeating(&UnloadedTabsWatcher::Update,
                                              base::Unretained(this)));
    }
    Update();
  }
  UnloadedTabsWatcher(const UnloadedTabsWatcher&) = delete;
  UnloadedTabsWatcher& operator=(const UnloadedTabsWatcher&) = delete;
  ~UnloadedTabsWatcher() = default;

 private:
  void Update() {
    const PrefService* const prefs = pref_registrar_.prefs();
    SetUnloadedIconDimming(*browser_view_,
                           prefs->GetBoolean(kDimUnloadedTabsPref),
                           prefs->GetBoolean(kDimUnloadedEssentialsPref));
  }

  const raw_ref<BrowserView> browser_view_;
  PrefChangeRegistrar pref_registrar_;
};

namespace {

DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(UnloadedTabsWatcher,
                                   kUnloadedTabsWatcherKey)

}  // namespace

void WatchUnloadedTabDimming(BrowserView& browser_view) {
  if (!browser_view.GetProperty(kUnloadedTabsWatcherKey)) {
    browser_view.SetProperty(
        kUnloadedTabsWatcherKey,
        std::make_unique<UnloadedTabsWatcher>(browser_view));
  }
}

}  // namespace zelium
