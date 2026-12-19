// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_ZELIUM_MENU_LABELS_H_
#define CHROME_BROWSER_UI_ZELIUM_MENU_LABELS_H_

#include <algorithm>
#include <array>
#include <optional>
#include <string>
#include <string_view>

#include "base/i18n/rtl.h"
#include "base/strings/string_util.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/menus/simple_menu_model.h"

namespace zelium {

// Whether menus and the address field take zelium's short labels
// (IDS_ZELIUM_MENU_*, the omnibox placeholder) in place of Chromium's long
// ones: in English and in the languages i18n/zelium translates them into. In
// any other language they keep Chromium's translated wording rather than turn
// English. See docs/menus.md.
inline bool UsesShortMenuLabels() {
  // Each language by its first subtag, which covers all of its UI locales:
  // es-419, fr-CA and zh-HK take the translations of es, fr and zh-TW (ALIASES
  // in scripts/apply_i18n.py). Portuguese is Brazil's alone, as pt-PT takes
  // none of pt-BR's. A language added to i18n/zelium goes here too.
  constexpr auto kLanguages = std::to_array<std::string_view>(
      {"cs", "de", "en", "es", "fr", "it", "ja", "ko", "nl", "pl", "ru", "tr",
       "uk", "vi", "zh"});
  // ICU writes "pt-BR"; "pt_BR", another case and a ".UTF-8" or "@variant"
  // after it name the same locale.
  std::string locale = base::ToLowerASCII(base::i18n::GetConfiguredLocale());
  std::ranges::replace(locale, '_', '-');
  const std::string_view tag =
      std::string_view(locale).substr(0, locale.find_first_of(".@"));
  const std::string_view language = tag.substr(0, tag.find('-'));
  return std::ranges::contains(kLanguages, language) ||
         (language == "pt" && tag.ends_with("-br"));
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
