// Copyright 2026 The zelium Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/frame/zelium/powerbar_row_host.h"

#include <string>
#include <string_view>

#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace zelium {
namespace {

// The host a row shows for `url_text`, the address as the match shows it,
// and `url`, where the match goes.
std::u16string Host(std::u16string_view url_text, std::string_view url) {
  return GetPowerbarRowHost(url_text, GURL(url));
}

TEST(PowerbarRowHostTest, Host) {
  EXPECT_EQ(u"example.com", Host(u"example.com/a", "https://example.com/a"));
  EXPECT_EQ(u"example.com",
            Host(u"https://example.com/a", "https://example.com/a"));
  EXPECT_EQ(u"example.com", Host(u"example.com", "https://example.com/"));
  EXPECT_EQ(u"example.com",
            Host(u"www.example.com/a", "https://www.example.com/a"));
  EXPECT_EQ(u"docs.example.com",
            Host(u"docs.example.com/a", "http://docs.example.com/a"));
  // A match without the address in its texts.
  EXPECT_EQ(u"example.com", Host(u"", "https://www.example.com/a"));
}

// The bug of the first version, which took the text after the last "://"
// it found anywhere in the text for the scheme's end.
TEST(PowerbarRowHostTest, NeverAHostInThePathQueryOrRef) {
  EXPECT_EQ(u"a.com",
            Host(u"a.com/?u=https://b.com", "https://a.com/?u=https://b.com"));
  EXPECT_EQ(u"evil.com", Host(u"evil.com/r?u=https://bank.com",
                              "https://evil.com/r?u=https://bank.com"));
  EXPECT_EQ(u"evil.com", Host(u"https://evil.com/r?u=https://bank.com",
                              "https://evil.com/r?u=https://bank.com"));
  EXPECT_EQ(u"evil.com", Host(u"evil.com?u=https://bank.com",
                              "https://evil.com/?u=https://bank.com"));
  EXPECT_EQ(u"evil.com", Host(u"evil.com/#https://bank.com",
                              "https://evil.com/#https://bank.com"));
  EXPECT_EQ(u"evil.com", Host(u"evil.com/https://bank.com",
                              "https://evil.com/https://bank.com"));
}

TEST(PowerbarRowHostTest, NeverAHostTheAddressDoesNotGoTo) {
  EXPECT_EQ(u"evil.com", Host(u"bank.com/login", "https://evil.com/login"));
  EXPECT_EQ(u"evil.com",
            Host(u"user@evil.com/path", "http://user@evil.com/path"));
  EXPECT_EQ(u"evil.com",
            Host(u"bank.com@evil.com/", "https://bank.com@evil.com/"));
  EXPECT_EQ(u"evil.com",
            Host(u"https://bank.com@evil.com/", "https://bank.com@evil.com/"));
}

TEST(PowerbarRowHostTest, Port) {
  EXPECT_EQ(u"localhost:3000",
            Host(u"localhost:3000/p", "http://localhost:3000/p"));
  EXPECT_EQ(u"[::1]:80", Host(u"[::1]:80/foo", "https://[::1]:80/foo"));
  // The port is the address's: the default one, which the address drops, is
  // not shown, whatever the text says.
  EXPECT_EQ(u"[::1]", Host(u"[::1]/foo", "http://[::1]/foo"));
  EXPECT_EQ(u"[::1]", Host(u"[::1]:80/foo", "http://[::1]:80/foo"));
  EXPECT_EQ(u"example.com",
            Host(u"example.com:443/", "https://example.com:443/"));
  EXPECT_EQ(u"example.com:8443",
            Host(u"www.example.com:8443/", "https://www.example.com:8443/"));
}

// chrome is a standard scheme in the browser and in its unit tests
// (ChromeUnitTestSuite registers ChromeContentClient's schemes).
TEST(PowerbarRowHostTest, SchemeOtherThanTheWebs) {
  EXPECT_EQ(u"chrome://settings",
            Host(u"chrome://settings/", "chrome://settings/"));
  EXPECT_EQ(u"chrome://settings",
            Host(u"chrome://settings/privacy?q=https://bank.com",
                 "chrome://settings/privacy?q=https://bank.com"));
  EXPECT_EQ(u"ftp://example.com",
            Host(u"ftp://example.com/a", "ftp://example.com/a"));
  // No host, and none made up.
  EXPECT_EQ(u"", Host(u"file:///x", "file:///x"));
  EXPECT_EQ(u"", Host(u"file:///evil.com/x", "file:///evil.com/x"));
  EXPECT_EQ(u"file://server",
            Host(u"file://server/share", "file://server/share"));
}

TEST(PowerbarRowHostTest, InternationalisedHost) {
  // In its own letters, as the match shows it.
  EXPECT_EQ(u"bücher.de", Host(u"bücher.de/a", "https://xn--bcher-kva.de/a"));
  EXPECT_EQ(u"bücher.de",
            Host(u"www.bücher.de/a", "https://www.xn--bcher-kva.de/a"));
  // In punycode where the match shows it so (url_formatter's spoof checks),
  // and where the match has no address to show.
  EXPECT_EQ(u"xn--bcher-kva.de",
            Host(u"xn--bcher-kva.de/a", "https://xn--bcher-kva.de/a"));
  EXPECT_EQ(u"xn--bcher-kva.de", Host(u"", "https://xn--bcher-kva.de/a"));
  // Letters of another host are not taken.
  EXPECT_EQ(u"xn--bcher-kva.de",
            Host(u"bucher.de/a", "https://xn--bcher-kva.de/a"));
}

TEST(PowerbarRowHostTest, NoAddress) {
  EXPECT_EQ(u"", Host(u"example.com", "about:blank"));
  EXPECT_EQ(u"", Host(u"example.com", "javascript:alert(1)"));
  EXPECT_EQ(u"", Host(u"example.com", ""));
}

}  // namespace
}  // namespace zelium
