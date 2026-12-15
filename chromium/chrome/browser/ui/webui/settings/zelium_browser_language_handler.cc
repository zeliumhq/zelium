// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/webui/settings/zelium_browser_language_handler.h"

#include <array>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/check_op.h"
#include "base/containers/contains.h"
#include "base/functional/bind.h"
#include "base/task/thread_pool.h"
#include "chrome/browser/browser_process.h"
#include "components/language/core/browser/pref_names.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/web_ui.h"
#include "ui/base/l10n/l10n_util.h"

namespace settings {

struct ZeliumBrowserLanguageHandler::ResolvedLocales {
  // The pref's value when it was read.
  std::string pref;
  // The locale the environment gives.
  std::string system;
  // The locale the browser will run in after a restart.
  std::string target;
  // The locales with strings of their own, in the order of the accept
  // languages.
  std::vector<std::string> codes;
};

namespace {

// The pseudolocales of translation testing, which the list leaves out unless
// they are in use.
constexpr auto kPseudolocales = std::to_array<std::string_view>({
    "en-XA",
    "ar-XB",
});

PrefService* LocalState() {
  return g_browser_process->local_state();
}

}  // namespace

ZeliumBrowserLanguageHandler::ZeliumBrowserLanguageHandler() = default;

ZeliumBrowserLanguageHandler::~ZeliumBrowserLanguageHandler() = default;

void ZeliumBrowserLanguageHandler::RegisterMessages() {
  web_ui()->RegisterMessageCallback(
      "getBrowserLanguageState",
      base::BindRepeating(
          &ZeliumBrowserLanguageHandler::HandleGetBrowserLanguageState,
          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "setBrowserLanguage",
      base::BindRepeating(
          &ZeliumBrowserLanguageHandler::HandleSetBrowserLanguage,
          base::Unretained(this)));
}

void ZeliumBrowserLanguageHandler::OnJavascriptDisallowed() {
  weak_factory_.InvalidateWeakPtrs();
}

// static
ZeliumBrowserLanguageHandler::ResolvedLocales
ZeliumBrowserLanguageHandler::ResolveLocales(const std::string& pref_locale) {
  ResolvedLocales resolved;
  resolved.pref = pref_locale;
  // Without set_icu_locale, GetApplicationLocale() only reads the environment
  // and looks for .pak files. An empty pref is the system's locale, and one
  // the browser has no strings for falls back to it there, as it does at the
  // start.
  resolved.system =
      l10n_util::GetApplicationLocale(std::string(), /*set_icu_locale=*/false);
  resolved.target = pref_locale.empty() ? resolved.system
                                        : l10n_util::GetApplicationLocale(
                                              pref_locale,
                                              /*set_icu_locale=*/false);
  // Only the locales that have strings of their own. The others, as en-AU or
  // de-AT, load the strings of one of those and would only repeat it.
  for (const std::string& code : l10n_util::GetUserFacingUILocaleList()) {
    if (l10n_util::CheckAndResolveLocale(code) == code) {
      resolved.codes.push_back(code);
    }
  }
  return resolved;
}

void ZeliumBrowserLanguageHandler::HandleGetBrowserLanguageState(
    const base::ListValue& args) {
  CHECK_EQ(1U, args.size());
  AllowJavascript();
  SendState(args[0].Clone());
}

void ZeliumBrowserLanguageHandler::HandleSetBrowserLanguage(
    const base::ListValue& args) {
  CHECK_EQ(2U, args.size());
  AllowJavascript();
  base::Value callback_id = args[0].Clone();
  const std::string* locale = args[1].GetIfString();
  const PrefService::Preference* pref =
      LocalState()->FindPreference(language::prefs::kApplicationLocale);
  // A locale the browser cannot show its interface in is refused, and so is
  // any change while --lang or a policy holds the pref: the pref store would
  // keep the value, but the browser would not start in it.
  if (!locale || !pref || !pref->IsUserModifiable() ||
      (!locale->empty() && !l10n_util::IsUserFacingUILocale(*locale))) {
    RejectJavascriptCallback(callback_id, base::Value());
    return;
  }

  // Only intl.app_locale changes. intl.accept_languages, the preferred
  // languages websites get, stays as it is.
  if (locale->empty()) {
    LocalState()->ClearPref(language::prefs::kApplicationLocale);
  } else {
    LocalState()->SetString(language::prefs::kApplicationLocale, *locale);
  }
  // The next start reads it from the file, the zygote's launch first, however
  // this run ends.
  LocalState()->CommitPendingWrite();
  SendState(std::move(callback_id));
}

void ZeliumBrowserLanguageHandler::SendState(base::Value callback_id) {
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(
          &ZeliumBrowserLanguageHandler::ResolveLocales,
          LocalState()->GetString(language::prefs::kApplicationLocale)),
      base::BindOnce(&ZeliumBrowserLanguageHandler::OnLocalesResolved,
                     weak_factory_.GetWeakPtr(), std::move(callback_id)));
}

void ZeliumBrowserLanguageHandler::OnLocalesResolved(base::Value callback_id,
                                                     ResolvedLocales resolved) {
  const std::string& running = g_browser_process->GetApplicationLocale();
  const PrefService::Preference* pref =
      LocalState()->FindPreference(language::prefs::kApplicationLocale);

  base::ListValue languages;
  auto add = [&](const std::string& code) {
    languages.Append(base::DictValue()
                         .Set("code", code)
                         .Set("nativeName", l10n_util::GetDisplayNameForLocale(
                                                code, code,
                                                /*is_for_ui=*/true))
                         .Set("displayName", l10n_util::GetDisplayNameForLocale(
                                                 code, running,
                                                 /*is_for_ui=*/true)));
  };
  for (const std::string& code : resolved.codes) {
    if (base::Contains(kPseudolocales, std::string_view(code)) &&
        code != running && code != resolved.pref) {
      continue;
    }
    add(code);
  }
  // A pref that names none of them, as --lang=de-AT does, still shows.
  if (!resolved.pref.empty() &&
      !base::Contains(resolved.codes, resolved.pref)) {
    add(resolved.pref);
  }

  base::DictValue state;
  state.Set("runningLocale", running);
  state.Set("prefLocale", resolved.pref);
  state.Set("targetLocale", resolved.target);
  state.Set("systemLocale", resolved.system);
  state.Set("systemLocaleName",
            l10n_util::GetDisplayNameForLocale(resolved.system, resolved.system,
                                               /*is_for_ui=*/true));
  state.Set("isManaged", pref && !pref->IsUserModifiable());
  state.Set("languages", std::move(languages));
  ResolveJavascriptCallback(callback_id, state);
}

}  // namespace settings
