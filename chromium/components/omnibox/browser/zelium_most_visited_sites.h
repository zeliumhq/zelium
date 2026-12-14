// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef COMPONENTS_OMNIBOX_BROWSER_ZELIUM_MOST_VISITED_SITES_H_
#define COMPONENTS_OMNIBOX_BROWSER_ZELIUM_MOST_VISITED_SITES_H_

#include "components/omnibox/browser/autocomplete_input.h"
#include "components/omnibox/browser/autocomplete_provider_client.h"
#include "components/omnibox/browser/page_classification_functions.h"
#include "components/prefs/pref_service.h"
#include "third_party/metrics_proto/omnibox_input_type.pb.h"

namespace zelium {

// Whether `input` is one that zelium lists the most visited sites for, past
// the checks for a zero suggest input outside incognito that
// MostVisitedSitesProvider::AllowMostVisitedSitesSuggestions() makes first.
// They are for the powerbar, which opens empty (docs/powerbar.md), and for a
// field the user emptied, over any page, the browser's own (chrome://) too. A
// field that shows the page's address lists nothing when it gets the focus,
// and neither does a powerbar set to be compact.
inline bool ListsMostVisitedSites(const AutocompleteInput& input,
                                  const AutocompleteProviderClient* client) {
  // zelium::kPowerbarCompactPref of
  // chrome/browser/ui/omnibox/zelium/powerbar_state.h, which this layer can't
  // include.
  static constexpr char kPowerbarCompactPref[] = "zelium.powerbar_compact";
  if (input.type() != metrics::OmniboxInputType::EMPTY ||
      !omnibox::SupportsMostVisitedSites(input.current_page_classification())) {
    return false;
  }
  const PrefService* const prefs = client->GetPrefs();
  return !prefs || !prefs->FindPreference(kPowerbarCompactPref) ||
         !prefs->GetBoolean(kPowerbarCompactPref);
}

}  // namespace zelium

#endif  // COMPONENTS_OMNIBOX_BROWSER_ZELIUM_MOST_VISITED_SITES_H_
