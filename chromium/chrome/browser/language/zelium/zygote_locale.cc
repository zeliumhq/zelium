// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/language/zelium/zygote_locale.h"

#include <optional>
#include <string>

#include "base/command_line.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/i18n/language_tag.h"
#include "base/i18n/tag_converters.h"
#include "base/json/json_reader.h"
#include "base/no_destructor.h"
#include "base/path_service.h"
#include "base/values.h"
#include "chrome/common/chrome_paths.h"
#include "components/language/core/browser/pref_names.h"
#include "ui/base/ui_base_switches.h"

namespace zelium {
namespace {

// Local State holds a few hundred KB at most. A file much bigger than that is
// not one to parse while the browser starts.
constexpr size_t kMaxLocalStateSize = 16 * 1024 * 1024;

// intl.app_locale in Local State, as the browser will read it a moment later,
// or "" when it is unset or the file can't be read. The zygote is launched
// from the browser's main thread before any other thread exists, where
// blocking is still allowed.
std::string ReadLocalStateLocale() {
  base::FilePath path;
  if (!base::PathService::Get(chrome::FILE_LOCAL_STATE, &path)) {
    return std::string();
  }
  std::string contents;
  if (!base::ReadFileToStringWithMaxSize(path, &contents, kMaxLocalStateSize)) {
    return std::string();
  }
  // JsonPrefStore reads the file as RFC JSON too.
  std::optional<base::DictValue> local_state =
      base::JSONReader::ReadDict(contents, base::JSON_PARSE_RFC);
  if (!local_state) {
    return std::string();
  }
  const std::string* locale =
      local_state->FindStringByDottedPath(language::prefs::kApplicationLocale);
  return locale ? *locale : std::string();
}

// The language the browser will run in, as its --lang or Local State name it,
// in canonical form. "" leaves it to the environment.
std::string GetBrowserLanguage(const base::CommandLine& browser_command_line) {
  // --lang becomes intl.app_locale through the command-line pref store and
  // outranks Local State there, an empty value as well.
  const std::string locale =
      browser_command_line.HasSwitch(switches::kLang)
          ? browser_command_line.GetSwitchValueASCII(switches::kLang)
          : ReadLocalStateLocale();
  // Whatever is not a language tag is left out: the browser falls back to the
  // environment for it as well.
  std::optional<base::i18n::LanguageTag> tag =
      base::i18n::GetLanguageTagFromString(locale);
  return tag ? std::string(tag->tag_string()) : std::string();
}

}  // namespace

void AppendZygoteLocaleSwitch(const base::CommandLine& browser_command_line,
                              base::CommandLine* zygote_command_line) {
  // There are two zygotes, the sandboxed one and the unsandboxed one, and
  // both must load the same locale: read once.
  static const base::NoDestructor<std::string> locale(
      GetBrowserLanguage(browser_command_line));
  if (!locale->empty() && !zygote_command_line->HasSwitch(switches::kLang)) {
    zygote_command_line->AppendSwitchASCII(switches::kLang, *locale);
  }
}

}  // namespace zelium
