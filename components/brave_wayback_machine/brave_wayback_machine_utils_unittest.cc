/* Copyright (c) 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_wayback_machine/brave_wayback_machine_utils.h"

#include <string>

#include "brave/components/brave_wayback_machine/url_constants.h"
#include "net/base/url_util.h"
#include "net/http/http_status_code.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

TEST(BraveWaybackMachineUtilsTest, DisabledURLTest) {
  EXPECT_FALSE(
      IsWaybackMachineEnabledFor(GURL("https://web.archive.org/foobar.html")));
  EXPECT_FALSE(
      IsWaybackMachineEnabledFor(GURL("https://web.archive.org./foobar.html")));
  EXPECT_FALSE(IsWaybackMachineEnabledFor(GURL("http://localhost/index.html")));
  EXPECT_FALSE(IsWaybackMachineEnabledFor(GURL("http://abcd.local")));
  EXPECT_FALSE(IsWaybackMachineEnabledFor(GURL("http://abcd.local.")));
  EXPECT_FALSE(IsWaybackMachineEnabledFor(GURL("http://abcd.internal")));
  EXPECT_FALSE(
      IsWaybackMachineEnabledFor(GURL("http://home.arpa/private-path")));
  EXPECT_FALSE(IsWaybackMachineEnabledFor(GURL("http://home.arpa.")));
  EXPECT_FALSE(IsWaybackMachineEnabledFor(GURL("http://nas.home.arpa")));
  EXPECT_FALSE(IsWaybackMachineEnabledFor(GURL("http://abcd.onion")));
  EXPECT_FALSE(IsWaybackMachineEnabledFor(GURL("http://nas.lan")));
  EXPECT_FALSE(IsWaybackMachineEnabledFor(GURL("http://nas.lan.")));
  EXPECT_FALSE(IsWaybackMachineEnabledFor(GURL("http://wiki.corp")));
  EXPECT_FALSE(IsWaybackMachineEnabledFor(GURL("http://router.home")));
  EXPECT_FALSE(
      IsWaybackMachineEnabledFor(GURL("http://server.localdomain/index.html")));
  EXPECT_FALSE(
      IsWaybackMachineEnabledFor(GURL("http://portal.intranet/index.html")));
  EXPECT_FALSE(IsWaybackMachineEnabledFor(GURL("http://app.test")));
  EXPECT_FALSE(IsWaybackMachineEnabledFor(GURL("http://host.invalid")));
  EXPECT_FALSE(IsWaybackMachineEnabledFor(GURL("http://site.example")));
  EXPECT_FALSE(IsWaybackMachineEnabledFor(GURL("http://service.i2p")));
  EXPECT_FALSE(IsWaybackMachineEnabledFor(GURL("http://intranet/index.html")));
  EXPECT_FALSE(IsWaybackMachineEnabledFor(GURL("http://127.0.0.1")));
  EXPECT_FALSE(IsWaybackMachineEnabledFor(GURL("http://[::1]")));
  EXPECT_FALSE(
      IsWaybackMachineEnabledFor(GURL("http://127.0045.1.2:8080/index.html")));
  EXPECT_FALSE(IsWaybackMachineEnabledFor(GURL("http://10.0.0.1/index.html")));
  EXPECT_FALSE(
      IsWaybackMachineEnabledFor(GURL("http://172.16.0.1/index.html")));
  EXPECT_FALSE(
      IsWaybackMachineEnabledFor(GURL("http://192.168.1.1/index.html")));
  EXPECT_FALSE(
      IsWaybackMachineEnabledFor(GURL("http://169.254.169.254/latest/")));
  EXPECT_FALSE(
      IsWaybackMachineEnabledFor(GURL("http://100.64.0.1/index.html")));
  EXPECT_FALSE(IsWaybackMachineEnabledFor(GURL("http://[fc00::1]/")));
  EXPECT_FALSE(IsWaybackMachineEnabledFor(GURL("http://[fe80::1]/")));
  EXPECT_FALSE(
      IsWaybackMachineEnabledFor(GURL("view-source:https://www.brave.com")));
  EXPECT_FALSE(IsWaybackMachineEnabledFor(GURL("about:blank")));
  EXPECT_FALSE(IsWaybackMachineEnabledFor(GURL("file:///etc/hosts")));
  EXPECT_FALSE(IsWaybackMachineEnabledFor(GURL("chrome://settings")));
  EXPECT_FALSE(IsWaybackMachineEnabledFor(GURL("data:text/html,hi")));
  EXPECT_TRUE(IsWaybackMachineEnabledFor(GURL("http://www.local-news.com")));
  EXPECT_TRUE(IsWaybackMachineEnabledFor(GURL("http://www.onion-news.com")));
  EXPECT_TRUE(IsWaybackMachineEnabledFor(GURL("http://www.brave.com")));
  EXPECT_TRUE(
      IsWaybackMachineEnabledFor(GURL("https://archive.org/foobar.html")));
  EXPECT_TRUE(IsWaybackMachineEnabledFor(GURL("https://1.1.1.1/")));
  EXPECT_TRUE(
      IsWaybackMachineEnabledFor(GURL("https://[2606:4700:4700::1111]/")));
}

TEST(BraveWaybackMachineUtilsTest, ShouldCheckWaybackMachineTest) {
  EXPECT_FALSE(ShouldCheckWaybackMachine(net::HTTP_OK));
  EXPECT_TRUE(ShouldCheckWaybackMachine(net::HTTP_NOT_FOUND));
  EXPECT_TRUE(ShouldCheckWaybackMachine(net::HTTP_GONE));
  EXPECT_TRUE(ShouldCheckWaybackMachine(451));
  EXPECT_TRUE(ShouldCheckWaybackMachine(net::HTTP_INTERNAL_SERVER_ERROR));
}

TEST(BraveWaybackMachineUtilsTest, ShouldAutoCheckWaybackMachineTest) {
  EXPECT_TRUE(ShouldAutoCheckWaybackMachine(net::HTTP_NOT_FOUND));
  EXPECT_TRUE(ShouldAutoCheckWaybackMachine(net::HTTP_GONE));
  EXPECT_FALSE(ShouldAutoCheckWaybackMachine(net::HTTP_OK));
  EXPECT_FALSE(ShouldAutoCheckWaybackMachine(net::HTTP_REQUEST_TIMEOUT));
  EXPECT_FALSE(ShouldAutoCheckWaybackMachine(451));
  EXPECT_FALSE(ShouldAutoCheckWaybackMachine(net::HTTP_INTERNAL_SERVER_ERROR));
  EXPECT_FALSE(ShouldAutoCheckWaybackMachine(net::HTTP_BAD_GATEWAY));
  EXPECT_FALSE(ShouldAutoCheckWaybackMachine(net::HTTP_SERVICE_UNAVAILABLE));
  EXPECT_FALSE(ShouldAutoCheckWaybackMachine(net::HTTP_GATEWAY_TIMEOUT));
  EXPECT_FALSE(ShouldAutoCheckWaybackMachine(509));
  EXPECT_FALSE(ShouldAutoCheckWaybackMachine(520));
}

TEST(BraveWaybackMachineUtilsTest, FixupQueryURLTest) {
  constexpr char kTestURL[] =
      R"(https://www.example.com?&query1=abcd&timestamp=20160101&query2=&callback={"archived_snapshots":{"closest":{"url":"https://example.com/favicon.ico"}}}//)";  // NOLINT
  constexpr char kCallbackParameter[] =
      R"({"archived_snapshots":{"closest":{"url":"https://example.com/favicon.ico"}}}//)";  // NOLINT
  constexpr char kCallbackKey[] = "callback";
  constexpr char kTimestampKey[] = "timestamp";
  constexpr char kQuery1Key[] = "query1";
  constexpr char kQuery2Key[] = "query2";
  GURL wayback_fetch_url(std::string(kWaybackQueryURL) + kTestURL);
  std::string timestamp_value;
  EXPECT_TRUE(net::GetValueForKeyInQuery(wayback_fetch_url, kTimestampKey,
                                         &timestamp_value));
  std::string callback_value;
  EXPECT_TRUE(net::GetValueForKeyInQuery(wayback_fetch_url, kCallbackKey,
                                         &callback_value));
  std::string query1_value;
  std::string query2_value;
  EXPECT_TRUE(
      net::GetValueForKeyInQuery(wayback_fetch_url, kQuery1Key, &query1_value));
  EXPECT_TRUE(
      net::GetValueForKeyInQuery(wayback_fetch_url, kQuery2Key, &query2_value));
  EXPECT_EQ("20160101", timestamp_value);
  EXPECT_EQ(kCallbackParameter, callback_value);
  EXPECT_EQ("abcd", query1_value);
  EXPECT_EQ("", query2_value);

  wayback_fetch_url = FixupWaybackQueryURL(wayback_fetch_url);
  EXPECT_FALSE(net::GetValueForKeyInQuery(wayback_fetch_url, kTimestampKey,
                                          &timestamp_value));
  EXPECT_FALSE(net::GetValueForKeyInQuery(wayback_fetch_url, kCallbackKey,
                                          &callback_value));
  // Check unrelated query is not touched.
  EXPECT_TRUE(
      net::GetValueForKeyInQuery(wayback_fetch_url, kQuery1Key, &query1_value));
  EXPECT_EQ("abcd", query1_value);
  EXPECT_TRUE(
      net::GetValueForKeyInQuery(wayback_fetch_url, kQuery2Key, &query2_value));
  EXPECT_EQ("", query2_value);

  // Uses encoded callback key(%63allback) in queries.
  constexpr char kTestURL2[] =
      R"(https://www.example.com?&timestamp=20160101&%63allback={"archived_snapshots":{"closest":{"url":"https://example.com/favicon.ico"}}}//)";  // NOLINT
  constexpr char kEncodedCallbackKey[] = R"(%63allback)";
  GURL wayback_fetch_url2(std::string(kWaybackQueryURL) + kTestURL2);
  EXPECT_TRUE(net::GetValueForKeyInQuery(wayback_fetch_url2,
                                         kEncodedCallbackKey, &callback_value));
  EXPECT_EQ(kCallbackParameter, callback_value);

  // Check key is not found.
  wayback_fetch_url2 = FixupWaybackQueryURL(wayback_fetch_url2);
  EXPECT_FALSE(net::GetValueForKeyInQuery(
      wayback_fetch_url2, kEncodedCallbackKey, &callback_value));
  EXPECT_FALSE(net::GetValueForKeyInQuery(wayback_fetch_url2, kCallbackKey,
                                          &callback_value));
}
