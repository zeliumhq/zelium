// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_WEBUI_SETTINGS_ZELIUM_BROWSER_LANGUAGE_HANDLER_H_
#define CHROME_BROWSER_UI_WEBUI_SETTINGS_ZELIUM_BROWSER_LANGUAGE_HANDLER_H_

#include <string>

#include "base/memory/weak_ptr.h"
#include "base/values.h"
#include "chrome/browser/ui/webui/settings/settings_page_ui_handler.h"

namespace settings {

// zelium: the browser language on the Languages page on Linux
// (docs/language-switch.md). It is the language of the browser's own
// interface, intl.app_locale in Local State, and takes effect at the next
// start. The preferred languages, which websites get, stay apart from it.
//
// Messages:
//   getBrowserLanguageState() resolves with the state of the menu (below).
//   setBrowserLanguage(locale) sets the language, "" for the system's, and
//     resolves with the new state. It rejects a locale that is no language of
//     the interface, and any change while --lang or a policy holds the pref.
//
// The state:
//   runningLocale: the locale the browser runs in.
//   prefLocale: the locale the pref names, "" for the system's.
//   targetLocale: the locale the browser will run in after a restart, the
//       pref's resolved to one the browser has strings for, or the system's.
//   systemLocale, systemLocaleName: the locale LANGUAGE, LC_ALL, LC_MESSAGES
//       and LANG give, and its name in itself.
//   isManaged: whether --lang or a policy holds the pref.
//   languages: [{code, nativeName, displayName}], the locales the browser has
//       strings of its own for, with their names in themselves and in the
//       running locale, and the pref's locale if it is none of them.
class ZeliumBrowserLanguageHandler : public SettingsPageUIHandler {
 public:
  ZeliumBrowserLanguageHandler();

  ZeliumBrowserLanguageHandler(const ZeliumBrowserLanguageHandler&) = delete;
  ZeliumBrowserLanguageHandler& operator=(const ZeliumBrowserLanguageHandler&) =
      delete;

  ~ZeliumBrowserLanguageHandler() override;

  // SettingsPageUIHandler:
  void RegisterMessages() override;
  void OnJavascriptAllowed() override {}
  void OnJavascriptDisallowed() override;

 private:
  // The locales resolved off the UI thread, as looking for their resources
  // may block.
  struct ResolvedLocales;

  // Resolves the system's locale, the one `pref_locale` leads to and those
  // the browser has strings for. Runs on a thread that may block. Changes no
  // state: the ICU default locale stays as it is.
  static ResolvedLocales ResolveLocales(const std::string& pref_locale);

  void HandleGetBrowserLanguageState(const base::ListValue& args);
  void HandleSetBrowserLanguage(const base::ListValue& args);

  // Resolves `callback_id` with the state, once ResolveLocales() is done.
  void SendState(base::Value callback_id);
  void OnLocalesResolved(base::Value callback_id, ResolvedLocales resolved);

  base::WeakPtrFactory<ZeliumBrowserLanguageHandler> weak_factory_{this};
};

}  // namespace settings

#endif  // CHROME_BROWSER_UI_WEBUI_SETTINGS_ZELIUM_BROWSER_LANGUAGE_HANDLER_H_
