// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_POWERBAR_ROW_HOST_H_
#define CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_POWERBAR_ROW_HOST_H_

#include <string>
#include <string_view>

class GURL;

namespace zelium {

// What a site's row of the powerbar's default look names at its far end, for
// a match that goes to `url`: the host without "www." and with the port, and
// the scheme too unless it is http's or https': chrome://settings is not a
// site on the web. Empty for an address without a host, as file:///x.
//
// The host is always the one `url` goes to. `url_text`, the address as the
// match shows it (url_formatter's, an internationalised host in its own
// letters where its spoof checks allow it), lends its spelling only of that
// same host: the text's host goes, canonicalised as `url`'s was, to `url`'s.
// A host the text names elsewhere, as in "evil.com/?u=https://bank.com", or
// a text that names another one, is never shown; `url`'s host is, in ASCII.
// The unit test (powerbar_row_host_unittest.cc) has the cases.
std::u16string GetPowerbarRowHost(std::u16string_view url_text,
                                  const GURL& url);

}  // namespace zelium

#endif  // CHROME_BROWSER_UI_VIEWS_FRAME_ZELIUM_POWERBAR_ROW_HOST_H_
