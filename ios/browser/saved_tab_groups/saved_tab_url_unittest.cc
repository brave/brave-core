// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/ios/browser/saved_tab_groups/saved_tab_url.h"

#include "components/saved_tab_groups/public/utils.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "testing/platform_test.h"
#include "url/gurl.h"

namespace brave {
namespace {

using SavedTabURLTest = PlatformTest;

TEST_F(SavedTabURLTest, NormalizesSaveableURLs) {
  struct {
    const char* input_url;
    const char16_t* title;
    const char* expected_url;
  } const kCases[] = {
      {"https://example.com/a", u"Example", "https://example.com/a"},
      {"internal://local/reader-mode?url=https%3A%2F%2Fexample.com%2Fa",
       u"Article", "https://example.com/a"},
      {"internal://local/blocked?url=https%3A%2F%2Fexample.com%2Fb", u"Blocked",
       "https://example.com/b"},
      {"about://newtab", u"New Tab", "chrome://newtab/"},
      {"internal://local/about/home", u"Home", "chrome://newtab/"},
  };
  for (const auto& [input_url, title, expected_url] : kCases) {
    SCOPED_TRACE(input_url);
    const auto [url, saved_title] =
        NormalizeURLForSavedTabGroup(GURL(input_url), title);
    EXPECT_EQ(url, GURL(expected_url));
    EXPECT_EQ(saved_title, title);
  }
}

TEST_F(SavedTabURLTest, ReplacesAnUnsaveableURL) {
  const auto [default_url, default_title] = tab_groups::GetDefaultUrlAndTitle();
  const auto [url, title] =
      NormalizeURLForSavedTabGroup(GURL("brave://settings"), u"Settings");
  EXPECT_EQ(url, default_url);
  EXPECT_EQ(title, default_title);
}

TEST_F(SavedTabURLTest, ReplacesAMissingURL) {
  const auto [default_url, default_title] = tab_groups::GetDefaultUrlAndTitle();
  const auto [url, title] = NormalizeURLForSavedTabGroup(GURL(), u"Missing");
  EXPECT_EQ(url, default_url);
  EXPECT_EQ(title, default_title);
}

}  // namespace
}  // namespace brave
