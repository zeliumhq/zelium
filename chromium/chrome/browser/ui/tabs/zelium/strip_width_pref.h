// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_TABS_ZELIUM_STRIP_WIDTH_PREF_H_
#define CHROME_BROWSER_UI_TABS_ZELIUM_STRIP_WIDTH_PREF_H_

#include <algorithm>

#include "base/functional/bind.h"
#include "chrome/browser/ui/tabs/vertical_tab_strip_state.h"
#include "chrome/browser/ui/tabs/vertical_tab_strip_state_controller.h"
#include "chrome/common/pref_names.h"
#include "components/prefs/pref_change_registrar.h"
#include "components/prefs/pref_service.h"

namespace zelium {

// Makes `controller`, the state of one window's vertical tab strip, take the
// width prefs::kVerticalTabsUncollapsedWidth holds whenever that changes. So
// every window of the profile follows the settings page and a drag of the
// strip's edge in another window. `registrar` is `controller`'s own and
// already has its pref service. See docs/tab-rows.md.
inline void FollowStripWidthPref(
    PrefChangeRegistrar& registrar,
    tabs::VerticalTabStripStateController& controller) {
  registrar.Add(
      prefs::kVerticalTabsUncollapsedWidth,
      base::BindRepeating(
          [](PrefService* pref_service,
             tabs::VerticalTabStripStateController* controller) {
            controller->SetUncollapsedWidth(
                std::clamp(pref_service->GetInteger(
                               prefs::kVerticalTabsUncollapsedWidth),
                           tabs::kVerticalTabStripUncollapsedMinWidth,
                           tabs::kVerticalTabStripUncollapsedMaxWidth));
          },
          base::Unretained(registrar.prefs()), base::Unretained(&controller)));
}

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_TABS_ZELIUM_STRIP_WIDTH_PREF_H_
