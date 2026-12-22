// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/url_filtering/stripper.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "brave/components/url_filtering/schema.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace url_filtering {

namespace {

std::vector<schema::Rule> MakeRules(std::vector<std::string> params) {
  schema::Rule rule;
  rule.include = {"*://*/*"};
  rule.params = std::move(params);
  std::vector<schema::Rule> rules;
  rules.push_back(std::move(rule));
  return rules;
}

// Returns the stripped query, or std::nullopt if nothing was stripped.
std::optional<std::string> Strip(std::string_view query,
                                 const std::vector<schema::Rule>& rules) {
  const auto result = StripQueryParameter(
      GURL("https://example.com/path?" + std::string(query) + "#ref"), rules,
      UrlStrippingClient::kUrlSanitizer);
  if (!result) {
    return std::nullopt;
  }
  EXPECT_EQ(result->path(), "/path");
  EXPECT_EQ(result->ref(), "ref");
  return std::string(result->query());
}

}  // namespace

TEST(StripperTest, StripsBlockedParams) {
  const auto rules = MakeRules({"fbclid", "second"});

  EXPECT_EQ(Strip("fbclid=11&param1=1&second=2", rules), "param1=1");
  EXPECT_EQ(Strip("fbclid=11&fbclid2=ok&&param1=1&foo;bar=yes&second=2", rules),
            "fbclid2=ok&&param1=1&foo;bar=yes");
  EXPECT_EQ(
      Strip("fbclid=11&fbclid=11&fbclid=22&param1=1&second=2&second=2&second=2",
            rules),
      "param1=1");
  // The query is cleared if every param is stripped.
  EXPECT_EQ(StripQueryParameter(GURL("https://example.com/?fbclid=11&second=2"),
                                rules, UrlStrippingClient::kUrlSanitizer),
            GURL("https://example.com/"));
}

TEST(StripperTest, ReturnsNulloptIfNothingStripped) {
  const auto rules = MakeRules({"fbclid"});

  EXPECT_EQ(Strip("param1=1", rules), std::nullopt);
  // Empty param or value is never stripped.
  EXPECT_EQ(Strip("fbclid=&=fbclid&=fbclid=1", rules), std::nullopt);
  EXPECT_EQ(StripQueryParameter(GURL("https://example.com/"), rules,
                                UrlStrippingClient::kUrlSanitizer),
            std::nullopt);
  EXPECT_EQ(StripQueryParameter(GURL("https://example.com/?fbclid=1"), {},
                                UrlStrippingClient::kUrlSanitizer),
            std::nullopt);
}

TEST(StripperTest, ConditionalTrackers) {
  const auto rules = MakeRules({"fbclid"});
  const GURL url("https://example.com/?fbclid=1&mkt_tok=2&keep=3");

  EXPECT_EQ(StripQueryParameter(url, rules, UrlStrippingClient::kQueryFilter),
            GURL("https://example.com/?keep=3"));
  EXPECT_EQ(StripQueryParameter(url, {}, UrlStrippingClient::kQueryFilter),
            GURL("https://example.com/?fbclid=1&keep=3"));
  EXPECT_EQ(StripQueryParameter(url, rules, UrlStrippingClient::kUrlSanitizer),
            GURL("https://example.com/?mkt_tok=2&keep=3"));
  EXPECT_EQ(StripQueryParameter(url, {}, UrlStrippingClient::kUrlSanitizer),
            std::nullopt);

  // Kept when the URL matches the tracker's pattern.
  EXPECT_EQ(StripQueryParameter(
                GURL("https://example.com/unsubscribe?mkt_tok=2&keep=3"), {},
                UrlStrippingClient::kQueryFilter),
            std::nullopt);
}

}  // namespace url_filtering
