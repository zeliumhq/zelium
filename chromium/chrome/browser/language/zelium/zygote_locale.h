// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_LANGUAGE_ZELIUM_ZYGOTE_LOCALE_H_
#define CHROME_BROWSER_LANGUAGE_ZELIUM_ZYGOTE_LOCALE_H_

// The browser language on Linux (docs/language-switch.md): the locale of the
// zygote. This header includes nothing, so chrome_content_browser_client.cc,
// which calls it, rebuilds only when its signature changes.

namespace base {
class CommandLine;
}  // namespace base

namespace zelium {

// Appends --lang=<browser language> to the command line of a zygote. The
// zygote loads its locale's resources and sets the ICU default locale before
// it forks, and every renderer and utility process it forks keeps them: their
// error pages, media controls, file inputs and Intl speak that language. The
// zygote starts before the browser has read Local State, so the language is
// the browser's own --lang if it has one (an empty one included, which leaves
// the locale to the environment), else intl.app_locale read from Local State
// in the user data directory. Appends nothing when neither names a language:
// the zygote then follows LANGUAGE, LC_ALL, LC_MESSAGES and LANG, as the
// browser does.
void AppendZygoteLocaleSwitch(const base::CommandLine& browser_command_line,
                              base::CommandLine* zygote_command_line);

}  // namespace zelium

#endif  // CHROME_BROWSER_LANGUAGE_ZELIUM_ZYGOTE_LOCALE_H_
