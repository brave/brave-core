/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_shields/content/common/content_hash_body_handler.h"

#include <string>
#include <string_view>

#include "base/functional/callback_helpers.h"
#include "brave/components/body_sniffer/body_sniffer_throttle.h"
#include "services/network/public/mojom/url_response_head.mojom.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace brave_shields {
namespace {

class ContentHashBodyHandlerTest : public testing::Test {
 protected:
  using Action = ContentHashBodyHandler::Action;
  ContentHashBodyHandler handler_{{},
                                  base::DoNothing(),
                                  4,
                                  [](uint64_t size) { return size == 4; },
                                  "Brave.Shields.ContentHash.Test"};
};

TEST_F(ContentHashBodyHandlerTest, OnlyCompleteDecodedLengthCounts) {
  auto head = network::mojom::URLResponseHead::New();
  head->content_length = 20;
  bool defer = false;
  ASSERT_TRUE(
      handler_.ShouldProcess(GURL("https://a.test/s.js"), head.get(), &defer));
  EXPECT_TRUE(defer);
  EXPECT_EQ(Action::kContinue, handler_.OnBodyUpdated("ab", false));
  EXPECT_EQ(Action::kContinue, handler_.OnBodyUpdated("abcd", false));
  EXPECT_EQ(Action::kComplete, handler_.OnBodyUpdated("abcd", true));
  EXPECT_TRUE(handler_.IsTransformer());
}

TEST_F(ContentHashBodyHandlerTest, CompleteMismatchBypassesTransform) {
  EXPECT_EQ(Action::kContinue, handler_.OnBodyUpdated("abc", false));
  EXPECT_EQ(Action::kComplete, handler_.OnBodyUpdated("abc", true));
  EXPECT_FALSE(handler_.IsTransformer());
}

TEST_F(ContentHashBodyHandlerTest, OversizeStillReleasesBeforeCompletion) {
  EXPECT_EQ(Action::kComplete, handler_.OnBodyUpdated("abcde", false));
  EXPECT_FALSE(handler_.IsTransformer());
}

TEST_F(ContentHashBodyHandlerTest, EmptyBypassesTransform) {
  EXPECT_EQ(Action::kComplete, handler_.OnBodyUpdated("", true));
  EXPECT_FALSE(handler_.IsTransformer());
}

TEST_F(ContentHashBodyHandlerTest, PipeUpgradeBudgetOnlyChargesLargeResponses) {
  body_sniffer::PipeUpgradeBudget budget;
  using Result = body_sniffer::PipeUpgradeBudget::Result;
  for (int i = 0; i < 16; ++i) {
    EXPECT_EQ(Result::kSmallOrUnknown, budget.Request(0));
    EXPECT_EQ(Result::kSmallOrUnknown, budget.Request(65536));
    EXPECT_EQ(Result::kUpgrade, budget.Request(65537));
  }
  EXPECT_EQ(Result::kExhausted, budget.Request(1000000));
  EXPECT_EQ(Result::kSmallOrUnknown, budget.Request(42));
  EXPECT_EQ(Result::kExhausted, budget.Request(65537));
}

TEST_F(ContentHashBodyHandlerTest, SplitPrefixMissStopsHoldingAt64) {
  ContentHashBodyHandler handler(
      {}, base::DoNothing(), 128, [](uint64_t) { return true; }, "Test",
      [](std::string_view body) {
        EXPECT_EQ(64u, body.size());
        return false;
      });
  std::string bytes(63, '\0');
  EXPECT_EQ(Action::kContinue, handler.OnBodyUpdated(bytes, false));
  EXPECT_TRUE(handler.IsTransformer());
  bytes.push_back('x');
  EXPECT_EQ(Action::kComplete, handler.OnBodyUpdated(bytes, false));
  EXPECT_FALSE(handler.IsTransformer());
}

TEST_F(ContentHashBodyHandlerTest, SharedPrefixStillNeedsFullCheck) {
  ContentHashBodyHandler handler(
      {}, base::DoNothing(), 128, [](uint64_t size) { return size == 128; },
      "Test",
      [](std::string_view body) {
        EXPECT_EQ(64u, body.size());
        return true;
      });
  EXPECT_EQ(Action::kContinue,
            handler.OnBodyUpdated(std::string(64, 'a'), false));
  EXPECT_EQ(Action::kContinue,
            handler.OnBodyUpdated(std::string(128, 'a'), false));
  EXPECT_EQ(Action::kComplete,
            handler.OnBodyUpdated(std::string(128, 'a'), true));
  EXPECT_TRUE(handler.IsTransformer());
}

TEST_F(ContentHashBodyHandlerTest, ShortHitNeverUsesPrefix) {
  ContentHashBodyHandler handler(
      {}, base::DoNothing(), 128, [](uint64_t) { return true; }, "Test",
      [](std::string_view) {
        ADD_FAILURE();
        return false;
      });
  EXPECT_EQ(Action::kContinue, handler.OnBodyUpdated("short", false));
  EXPECT_EQ(Action::kComplete, handler.OnBodyUpdated("short", true));
  EXPECT_TRUE(handler.IsTransformer());
}

}  // namespace
}  // namespace brave_shields
