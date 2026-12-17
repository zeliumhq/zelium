// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/frame/zelium/powerbar_row_host.h"

#include <string>
#include <string_view>

#include "base/strings/strcat.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "url/gurl.h"

namespace zelium {

namespace {

// The host in `text`, an address as a match shows it: with or without a
// scheme, a user's name, a port or the rest of the address.
std::u16string_view FindHost(std::u16string_view text) {
  // The first of these ends the part with the host: a "://" after it is in
  // the path, the query or the ref, and ends no scheme.
  if (const size_t scheme_end = text.find(u"://");
      scheme_end != std::u16string_view::npos &&
      scheme_end < text.find_first_of(u"/?#")) {
    text.remove_prefix(scheme_end + 3);
  }
  text = text.substr(0, text.find_first_of(u"/?#"));
  if (const size_t user_end = text.rfind(u'@');
      user_end != std::u16string_view::npos) {
    text.remove_prefix(user_end + 1);
  }
  // The port: after the "]" of an IPv6 address, else after the first ":".
  if (text.starts_with(u'[')) {
    const size_t address_end = text.find(u']');
    return address_end == std::u16string_view::npos
               ? text
               : text.substr(0, address_end + 1);
  }
  return text.substr(0, text.find(u':'));
}

}  // namespace

std::u16string GetPowerbarRowHost(std::u16string_view url_text,
                                  const GURL& url) {
  if (!url.is_valid() || !url.has_host()) {
    return std::u16string();
  }
  const std::u16string scheme = base::UTF8ToUTF16(url.scheme());
  std::u16string host = base::UTF8ToUTF16(url.host());
  if (const std::u16string_view text_host = FindHost(url_text);
      !text_host.empty() && text_host != host) {
    const GURL text_url(base::StrCat({scheme, u"://", text_host}));
    if (text_url.is_valid() && text_url.host() == url.host()) {
      host = std::u16string(text_host);
    }
  }
  if (base::StartsWith(host, u"www.", base::CompareCase::INSENSITIVE_ASCII)) {
    host.erase(0, 4);
  }
  if (url.has_port()) {
    base::StrAppend(&host, {u":", base::UTF8ToUTF16(url.port())});
  }
  if (!url.SchemeIsHTTPOrHTTPS()) {
    host = base::StrCat({scheme, u"://", host});
  }
  return host;
}

}  // namespace zelium
