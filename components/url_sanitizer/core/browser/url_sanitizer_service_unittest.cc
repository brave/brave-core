/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/url_sanitizer/core/browser/url_sanitizer_service.h"

#include "brave/components/query_filter/browser/test_support/query_filter_test_helper.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace brave {

namespace {
constexpr char kTestPatterns[] = R"(
[
  {
    "include": [
      "*://*.twitter.com/*",
      "*://twitter.com/*"
    ],
    "exclude": [
    ],
    "params": [
      "t"
    ]
  },
  {
    "include": [
      "*://*/*"
    ],
    "exclude": [
    ],
    "params": [
      "utm_content",
      "utm_affiliate"
    ]
  },
  {
    "include": [
      "https://dev-pages.bravesoftware.com/clean-urls/*"
    ],
    "exclude": [
      "https://dev-pages.bravesoftware.com/clean-urls/exempted/*"
    ],
    "params": [
      "brave_testing1",
      "brave_testing2"
    ]
  }
])";

}  // namespace

class URLSanitizerServiceUnitTest : public testing::Test {
 protected:
  void SetRules(std::string_view json) {
    ASSERT_TRUE(rules_.UpdateRules(json));
  }

  URLSanitizerService service_;

 private:
  query_filter::test::ScopedTestingQueryFilterRules rules_;
};

TEST_F(URLSanitizerServiceUnitTest, ClearURLS) {
  SetRules(kTestPatterns);

  EXPECT_EQ(
      service_.SanitizeURL(
          GURL("https://dev-pages.bravesoftware.com/clean-urls/"
               "exempted/"
               "?brave_testing1=foo&brave_testing2=bar&brave_testing3=keep&&;b&"
               "d&utm_content=removethis&e=&f=g&=end")),
      GURL("https://dev-pages.bravesoftware.com/clean-urls/"
           "exempted/?brave_testing1=foo&brave_testing2=bar&brave_"
           "testing3=keep&&;b&d&e=&f=g&=end"));
  EXPECT_EQ(
      service_.SanitizeURL(GURL(
          "https://dev-pages.bravesoftware.com/clean-urls/"
          "?brave_testing1=foo&brave_testing2=bar&brave_testing3=keep&&;b&d&"
          "utm_content=removethis&e=&f=g&=end")),
      GURL("https://dev-pages.bravesoftware.com/clean-urls/"
           "?brave_testing3=keep&&;b&d&e=&f=g&=end"));

  SetRules(R"([
    { "include": [ "*://*/*"], "exclude": [], "params": ["query"] }
  ])");

  EXPECT_EQ(service_.SanitizeURL(GURL("https://brave.com/?query=removethis")),
            GURL("https://brave.com/"));

  EXPECT_EQ(service_.SanitizeURL(
                GURL("http://twitter.com/post/?query=removethis#ref=1")),
            GURL("http://twitter.com/post/#ref=1"));

  EXPECT_EQ(
      service_.SanitizeURL(GURL("chrome://settings/?query=donotremovethis")),
      GURL("chrome://settings/?query=donotremovethis"));

  SetRules(R"([
    { "include": [ "*://*.twitter.com/*", "*://twitter.com/*"],
      "exclude": [], "params": ["t"] }
  ])");

  EXPECT_EQ(
      service_.SanitizeURL(
          GURL("https://twitter.com/post/?utm_content=removethis&e=&t=g&=end")),
      GURL("https://twitter.com/post/?utm_content=removethis&e=&=end"));

  EXPECT_EQ(
      service_.SanitizeURL(GURL("https://subpage.twitter.com/post/"
                                "?utm_content=removethis&e=&t=g&=end")),
      GURL("https://subpage.twitter.com/post/?utm_content=removethis&e=&=end"));

  EXPECT_EQ(
      service_.SanitizeURL(GURL("http://subpage.twitter.com/post/"
                                "?utm_content=removethis&e=&t=g&=end")),
      GURL("http://subpage.twitter.com/post/?utm_content=removethis&e=&=end"));

  EXPECT_EQ(service_.SanitizeURL(
                GURL("file:///home/copy-clean-link.html?utm_source=web")),
            GURL("file:///home/copy-clean-link.html?utm_source=web"));

  EXPECT_EQ(service_.SanitizeURL(GURL("data:text/html,foo?utm_source=web")),
            GURL("data:text/html,foo?utm_source=web"));

  EXPECT_EQ(service_.SanitizeURL(GURL("ws://localhost:8080/?utm_source=web")),
            GURL("ws://localhost:8080/?utm_source=web"));
}

}  // namespace brave
