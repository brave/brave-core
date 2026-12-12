/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include <map>
#include <string>
#include <tuple>
#include <vector>

#include "content/public/browser/global_routing_id.h"
#include "content/public/common/child_process_id.h"
#include "content/public/test/mock_navigation_handle.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"
#include "url/origin.h"

// clang-format off
// npm run test -- brave_unit_tests --filter="*RewardsProtocolNavigationThrottle*"
// clang-format on

using ::testing::TestWithParam;
using ::testing::Values;

namespace brave_rewards {

GURL TransformUrl(const GURL& url);

bool IsInitiatedByMainFrame(
    content::NavigationHandle& navigation_handle,
    const content::GlobalRenderFrameHostToken& main_frame_token,
    const GURL& current_url);

bool IsValidWalletProviderRedirect(
    const GURL& referrer_url,
    const GURL& redirect_url,
    const std::map<std::string, std::vector<GURL>>& allowed_referrer_urls);

namespace {

content::GlobalRenderFrameHostToken MakeFrameToken(int child_id) {
  content::GlobalRenderFrameHostToken token;
  token.child_id = child_id;
  return token;
}

void ConfigureValidInitiator(
    content::MockNavigationHandle& handle,
    const content::GlobalRenderFrameHostToken& main_frame_token,
    const GURL& current_url) {
  handle.set_is_renderer_initiated(true);
  handle.set_initiator_frame_token(&main_frame_token.frame_token);
  handle.set_initiator_process_id(
      content::ChildProcessId::FromUnsafeValue(main_frame_token.child_id));
  handle.set_initiator_origin(url::Origin::Create(current_url));
}

}  // namespace

// clang-format off
using RewardsProtocolNavigationThrottleTestParamType = std::tuple<
    std::string,  // test name suffix
    std::string,  // referrer URL
    std::string,  // redirect URL
    bool          // expected result
>;
// clang-format on

class RewardsProtocolNavigationThrottleTest
    : public TestWithParam<RewardsProtocolNavigationThrottleTestParamType> {};

TEST(TransformUrl, RewardsProtocolNavigationThrottleTest) {
  EXPECT_EQ(TransformUrl(GURL("rewards://uphold/"
                              "authorization")),
            GURL("chrome://rewards/uphold/authorization"));

  EXPECT_EQ(
      TransformUrl(GURL(
          "rewards://bitflyer/"
          "authorization?error=access_denied&state="
          "2B57A19DD21010147403EC0FFDD4C4F0634DAA6094A98AB5A0F2D9A67C3E16F6&"
          "error_description=User+does+not+meet+minimum+requirements")),
      GURL("chrome://rewards/bitflyer/authorization?error=access_denied&state="
           "2B57A19DD21010147403EC0FFDD4C4F0634DAA6094A98AB5A0F2D9A67C3E16F6&"
           "error_description=User+does+not+meet+minimum+requirements"));
}

TEST_P(RewardsProtocolNavigationThrottleTest, Paths) {
  const auto& [ignore, referrer_url, redirect_url, result] = GetParam();

  const std::map<std::string, std::vector<GURL>> allowed_referrer_urls{
      {"bitflyer", {GURL("https://bitflyer.com")}},
      {"uphold", {GURL("https://uphold.com")}}};

  const auto transformed_url = TransformUrl(GURL(redirect_url));

  EXPECT_EQ(IsValidWalletProviderRedirect(GURL(referrer_url), transformed_url,
                                          allowed_referrer_urls),
            result);
}

// clang-format off
INSTANTIATE_TEST_SUITE_P(
  IsValidWalletProviderRedirect,
  RewardsProtocolNavigationThrottleTest,
  Values(
    RewardsProtocolNavigationThrottleTestParamType{
      "no_redirect_to_enable",
      "https://bitflyer.com",
      "rewards://enable",
      false
    },
    RewardsProtocolNavigationThrottleTestParamType{
      "no_redirect_for_unknown_wallet_providers",
      "https://unknown.com",
      "rewards://unknown/authorization",
      false
    },
    RewardsProtocolNavigationThrottleTestParamType{
      "no_redirect_to_each_others_redirect_url",
      "https://bitflyer.com",
      "rewards://uphold/authorization",
      false
    },
    RewardsProtocolNavigationThrottleTestParamType{
      "no_redirect_to_non_authorization_path",
      "https://uphold.com",
      "rewards://uphold/settings",
      false
    },
    RewardsProtocolNavigationThrottleTestParamType{
      "no_redirect_to_provider_root",
      "https://uphold.com",
      "rewards://uphold",
      false
    },
    RewardsProtocolNavigationThrottleTestParamType{
      "no_redirect_to_nested_authorization_path",
      "https://uphold.com",
      "rewards://uphold/authorization/extra",
      false
    },
    RewardsProtocolNavigationThrottleTestParamType{
      "no_redirect_via_path_traversal",
      "https://uphold.com",
      "rewards://uphold/../settings",
      false
    },
    RewardsProtocolNavigationThrottleTestParamType{
      "no_redirect_from_http",
      "http://uphold.com",
      "rewards://uphold/authorization",
      false
    },
    RewardsProtocolNavigationThrottleTestParamType{
      "success",
      "https://uphold.com",
      "rewards://uphold/authorization",
      true
    },
    RewardsProtocolNavigationThrottleTestParamType{
      "success_with_trailing_slash_and_query",
      "https://uphold.com",
      "rewards://uphold/authorization/?code=123&state=abc",
      true
    }),
  [](const auto& info) {
    return std::get<0>(info.param);
  }
);
// clang-format on

TEST(RewardsProtocolNavigationThrottleInitiatorTest,
     AllowsMatchingMainFrameAndOrigin) {
  const auto main_frame_token = MakeFrameToken(1);
  const GURL current_url("https://wallet.uphold.com/authorize");

  content::MockNavigationHandle handle;
  ConfigureValidInitiator(handle, main_frame_token, current_url);

  EXPECT_TRUE(IsInitiatedByMainFrame(handle, main_frame_token, current_url));
}

TEST(RewardsProtocolNavigationThrottleInitiatorTest,
     RejectsCrossOriginInitiator) {
  const auto main_frame_token = MakeFrameToken(1);
  const GURL current_url("https://wallet.uphold.com/authorize");

  content::MockNavigationHandle handle;
  ConfigureValidInitiator(handle, main_frame_token, current_url);
  handle.set_initiator_origin(url::Origin::Create(GURL("https://evil.com")));

  EXPECT_FALSE(IsInitiatedByMainFrame(handle, main_frame_token, current_url));
}

TEST(RewardsProtocolNavigationThrottleInitiatorTest,
     RejectsDifferentFrameToken) {
  const auto main_frame_token = MakeFrameToken(1);
  const auto other_frame_token = MakeFrameToken(1);
  const GURL current_url("https://wallet.uphold.com/authorize");

  content::MockNavigationHandle handle;
  ConfigureValidInitiator(handle, main_frame_token, current_url);
  handle.set_initiator_frame_token(&other_frame_token.frame_token);

  EXPECT_FALSE(IsInitiatedByMainFrame(handle, main_frame_token, current_url));
}

TEST(RewardsProtocolNavigationThrottleInitiatorTest,
     RejectsDifferentProcessId) {
  const auto main_frame_token = MakeFrameToken(1);
  const GURL current_url("https://wallet.uphold.com/authorize");

  content::MockNavigationHandle handle;
  ConfigureValidInitiator(handle, main_frame_token, current_url);
  handle.set_initiator_process_id(content::ChildProcessId::FromUnsafeValue(2));

  EXPECT_FALSE(IsInitiatedByMainFrame(handle, main_frame_token, current_url));
}

TEST(RewardsProtocolNavigationThrottleInitiatorTest, RejectsMissingFrameToken) {
  const auto main_frame_token = MakeFrameToken(1);
  const GURL current_url("https://wallet.uphold.com/authorize");

  content::MockNavigationHandle handle;
  ConfigureValidInitiator(handle, main_frame_token, current_url);
  handle.set_initiator_frame_token(nullptr);

  EXPECT_FALSE(IsInitiatedByMainFrame(handle, main_frame_token, current_url));
}

TEST(RewardsProtocolNavigationThrottleInitiatorTest,
     RejectsBrowserInitiatedNavigation) {
  const auto main_frame_token = MakeFrameToken(1);
  const GURL current_url("https://wallet.uphold.com/authorize");

  content::MockNavigationHandle handle;
  ConfigureValidInitiator(handle, main_frame_token, current_url);
  handle.set_is_renderer_initiated(false);

  EXPECT_FALSE(IsInitiatedByMainFrame(handle, main_frame_token, current_url));
}

TEST(RewardsProtocolNavigationThrottleInitiatorTest,
     RejectsOpaqueInitiatorOrigin) {
  const auto main_frame_token = MakeFrameToken(1);
  const GURL current_url("https://wallet.uphold.com/authorize");

  content::MockNavigationHandle handle;
  ConfigureValidInitiator(handle, main_frame_token, current_url);
  handle.set_initiator_origin(url::Origin());

  EXPECT_FALSE(IsInitiatedByMainFrame(handle, main_frame_token, current_url));
}

}  // namespace brave_rewards
