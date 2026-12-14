// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_ZELIUM_MENU_LABELS_H_
#define CHROME_BROWSER_UI_ZELIUM_MENU_LABELS_H_

#include <optional>
#include <string>

#include "base/i18n/rtl.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/menus/simple_menu_model.h"

namespace zelium {

// Whether menus take zelium's short labels (IDS_ZELIUM_MENU_*) in place of
// Chromium's long ones, which is only while the browser speaks English. The
// short labels have no translations yet, and a translated menu keeps
// Chromium's wording rather than turn English. See docs/menus.md.
inline bool UsesShortMenuLabels() {
  const std::string locale = base::i18n::GetConfiguredLocale();
  return locale == "en" || locale.starts_with("en-") ||
         locale.starts_with("en_");
}

// Gives the item of `model` that runs `command_id`, if it has one, the label
// `message_id` when UsesShortMenuLabels().
inline void SetShortMenuLabel(ui::SimpleMenuModel& model,
                              int command_id,
                              int message_id) {
  if (!UsesShortMenuLabels()) {
    return;
  }
  if (const std::optional<size_t> index =
          model.GetIndexOfCommandId(command_id)) {
    model.SetLabel(*index, l10n_util::GetStringUTF16(message_id));
  }
}

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_ZELIUM_MENU_LABELS_H_
