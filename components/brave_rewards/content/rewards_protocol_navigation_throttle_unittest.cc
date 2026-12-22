/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_rewards/content/rewards_protocol_navigation_throttle.h"

#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#include "base/location.h"
#include "base/run_loop.h"
#include "base/task/sequenced_task_runner.h"
#include "brave/components/brave_rewards/core/buildflags/endpoint_buildflags.h"
#include "brave/components/brave_rewards/core/pref_names.h"
#include "chrome/test/base/chrome_render_view_host_test_harness.h"
#include "components/prefs/pref_service.h"
#include "components/user_prefs/user_prefs.h"
#include "content/public/browser/global_routing_id.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/navigation_throttle.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/common/child_process_id.h"
#include "content/public/test/mock_navigation_handle.h"
#include "content/public/test/mock_navigation_throttle_registry.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace brave_rewards {

namespace {

GURL UpholdUrl(std::string_view path = "/") {
  return GURL(BUILDFLAG(UPHOLD_PRODUCTION_OAUTH_URL)).Resolve(path);
}

GURL BitflyerUrl(std::string_view path = "/") {
  return GURL(BUILDFLAG(BITFLYER_PRODUCTION_URL)).Resolve(path);
}

GURL MakeHttpUrl(const GURL& url) {
  GURL::Replacements replacements;
  replacements.SetSchemeStr("http");
  return url.ReplaceComponents(replacements);
}

}  // namespace

// Tests `RewardsProtocolNavigationThrottle` registration and redirect behavior.
class RewardsProtocolNavigationThrottleTest
    : public ChromeRenderViewHostTestHarness {
 protected:
  void SetUp() override {
    ChromeRenderViewHostTestHarness::SetUp();
    SetRewardsEnabled(true);
    NavigateAndCommit(UpholdUrl("/authorize"));
  }

  void SetRewardsEnabled(bool enabled) {
    user_prefs::UserPrefs::Get(browser_context())
        ->SetBoolean(prefs::kEnabled, enabled);
  }

  void ConfigureValidInitiator(content::MockNavigationHandle& handle) {
    const auto main_frame_token = main_rfh()->GetGlobalFrameToken();
    handle.set_is_renderer_initiated(true);
    handle.set_initiator_frame_token(&main_frame_token.frame_token);
    handle.set_initiator_process_id(
        content::ChildProcessId::FromUnsafeValue(main_frame_token.child_id));
    handle.set_initiator_origin(main_rfh()->GetLastCommittedOrigin());
  }

  bool RegistersThrottle(content::MockNavigationHandle& handle) {
    content::MockNavigationThrottleRegistry registry(
        &handle,
        content::MockNavigationThrottleRegistry::RegistrationMode::kHold);
    RewardsProtocolNavigationThrottle::MaybeCreateAndAdd(registry);
    return !registry.throttles().empty();
  }

  content::NavigationThrottle::ThrottleAction RunWillStart(
      content::MockNavigationHandle& handle) {
    content::MockNavigationThrottleRegistry registry(
        &handle,
        content::MockNavigationThrottleRegistry::RegistrationMode::kHold);
    RewardsProtocolNavigationThrottle::MaybeCreateAndAdd(registry);
    EXPECT_EQ(1u, registry.throttles().size());
    if (registry.throttles().empty()) {
      return content::NavigationThrottle::PROCEED;
    }
    auto action = registry.throttles().back()->WillStartRequest().action();
    FlushPostedTasks();
    return action;
  }

  content::NavigationThrottle::ThrottleAction RunWillRedirect(
      content::MockNavigationHandle& handle) {
    content::MockNavigationThrottleRegistry registry(
        &handle,
        content::MockNavigationThrottleRegistry::RegistrationMode::kHold);
    RewardsProtocolNavigationThrottle::MaybeCreateAndAdd(registry);
    EXPECT_EQ(1u, registry.throttles().size());
    if (registry.throttles().empty()) {
      return content::NavigationThrottle::PROCEED;
    }
    auto action = registry.throttles().back()->WillRedirectRequest().action();
    FlushPostedTasks();
    return action;
  }

  void FlushPostedTasks() {
    base::RunLoop run_loop;
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, run_loop.QuitClosure());
    run_loop.Run();
  }
};

using InvalidRedirectParam = std::tuple<std::string, GURL, std::string>;

// Tests disallowed `rewards://` redirect URLs and referrers.
class RewardsProtocolNavigationThrottleInvalidRedirectTest
    : public RewardsProtocolNavigationThrottleTest,
      public ::testing::WithParamInterface<InvalidRedirectParam> {};

TEST_F(RewardsProtocolNavigationThrottleTest,
       RegistersThrottleForValidMainFrameInitiator) {
  content::MockNavigationHandle handle(GURL("rewards://uphold/authorization"),
                                       main_rfh());
  ConfigureValidInitiator(handle);

  EXPECT_TRUE(RegistersThrottle(handle));
}

TEST_F(RewardsProtocolNavigationThrottleTest,
       DoesNotRegisterWhenRewardsDisabled) {
  SetRewardsEnabled(false);

  content::MockNavigationHandle handle(GURL("rewards://uphold/authorization"),
                                       main_rfh());
  ConfigureValidInitiator(handle);

  EXPECT_FALSE(RegistersThrottle(handle));
}

TEST_F(RewardsProtocolNavigationThrottleTest,
       DoesNotRegisterOutsidePrimaryMainFrame) {
  content::MockNavigationHandle handle(GURL("rewards://uphold/authorization"),
                                       main_rfh());
  ConfigureValidInitiator(handle);
  handle.set_is_in_primary_main_frame(false);

  EXPECT_FALSE(RegistersThrottle(handle));
}

TEST_F(RewardsProtocolNavigationThrottleTest,
       DoesNotRegisterForUnallowedCommittedUrl) {
  NavigateAndCommit(GURL("https://unknown.com/authorize"));

  content::MockNavigationHandle handle(GURL("rewards://uphold/authorization"),
                                       main_rfh());
  ConfigureValidInitiator(handle);

  EXPECT_FALSE(RegistersThrottle(handle));
}

TEST_F(RewardsProtocolNavigationThrottleTest,
       DoesNotRegisterForHttpCommittedUrl) {
  NavigateAndCommit(MakeHttpUrl(UpholdUrl("/authorize")));

  content::MockNavigationHandle handle(GURL("rewards://uphold/authorization"),
                                       main_rfh());
  ConfigureValidInitiator(handle);

  EXPECT_FALSE(RegistersThrottle(handle));
}

TEST_F(RewardsProtocolNavigationThrottleTest,
       DoesNotRegisterForBrowserInitiatedNavigation) {
  content::MockNavigationHandle handle(GURL("rewards://uphold/authorization"),
                                       main_rfh());
  ConfigureValidInitiator(handle);
  handle.set_is_renderer_initiated(false);

  EXPECT_FALSE(RegistersThrottle(handle));
}

TEST_F(RewardsProtocolNavigationThrottleTest,
       DoesNotRegisterForMissingFrameToken) {
  content::MockNavigationHandle handle(GURL("rewards://uphold/authorization"),
                                       main_rfh());
  ConfigureValidInitiator(handle);
  handle.set_initiator_frame_token(nullptr);

  EXPECT_FALSE(RegistersThrottle(handle));
}

TEST_F(RewardsProtocolNavigationThrottleTest,
       DoesNotRegisterForDifferentFrameToken) {
  content::MockNavigationHandle handle(GURL("rewards://uphold/authorization"),
                                       main_rfh());
  ConfigureValidInitiator(handle);
  const content::GlobalRenderFrameHostToken other_frame_token;
  handle.set_initiator_frame_token(&other_frame_token.frame_token);

  EXPECT_FALSE(RegistersThrottle(handle));
}

TEST_F(RewardsProtocolNavigationThrottleTest,
       DoesNotRegisterForDifferentProcessId) {
  content::MockNavigationHandle handle(GURL("rewards://uphold/authorization"),
                                       main_rfh());
  ConfigureValidInitiator(handle);
  handle.set_initiator_process_id(content::ChildProcessId::FromUnsafeValue(
      main_rfh()->GetGlobalFrameToken().child_id + 1));

  EXPECT_FALSE(RegistersThrottle(handle));
}

TEST_F(RewardsProtocolNavigationThrottleTest,
       DoesNotRegisterForCrossOriginInitiator) {
  content::MockNavigationHandle handle(GURL("rewards://uphold/authorization"),
                                       main_rfh());
  ConfigureValidInitiator(handle);
  handle.set_initiator_origin(url::Origin::Create(GURL("https://evil.com")));

  EXPECT_FALSE(RegistersThrottle(handle));
}

TEST_F(RewardsProtocolNavigationThrottleTest,
       DoesNotRegisterForOpaqueInitiatorOrigin) {
  content::MockNavigationHandle handle(GURL("rewards://uphold/authorization"),
                                       main_rfh());
  ConfigureValidInitiator(handle);
  handle.set_initiator_origin(url::Origin());

  EXPECT_FALSE(RegistersThrottle(handle));
}

TEST_F(RewardsProtocolNavigationThrottleTest, ProceedsForNonRewardsScheme) {
  content::MockNavigationHandle handle(UpholdUrl("/next"), main_rfh());
  ConfigureValidInitiator(handle);

  EXPECT_EQ(content::NavigationThrottle::PROCEED, RunWillStart(handle));
  EXPECT_FALSE(web_contents()->GetController().GetPendingEntry());
}

TEST_F(RewardsProtocolNavigationThrottleTest, RedirectsValidRewardsUrl) {
  content::MockNavigationHandle handle(GURL("rewards://uphold/authorization"),
                                       main_rfh());
  ConfigureValidInitiator(handle);

  EXPECT_EQ(content::NavigationThrottle::CANCEL, RunWillStart(handle));
  ASSERT_TRUE(web_contents()->GetController().GetPendingEntry());
  EXPECT_EQ(web_contents()->GetController().GetPendingEntry()->GetURL(),
            GURL("chrome://rewards/uphold/authorization"));
}

TEST_F(RewardsProtocolNavigationThrottleTest,
       RedirectsValidRewardsUrlWithTrailingSlashAndQuery) {
  content::MockNavigationHandle handle(
      GURL("rewards://uphold/authorization/?code=123&state=abc"), main_rfh());
  ConfigureValidInitiator(handle);

  EXPECT_EQ(content::NavigationThrottle::CANCEL, RunWillStart(handle));
  ASSERT_TRUE(web_contents()->GetController().GetPendingEntry());
  EXPECT_EQ(web_contents()->GetController().GetPendingEntry()->GetURL(),
            GURL("chrome://rewards/uphold/authorization/?code=123&state=abc"));
}

TEST_F(RewardsProtocolNavigationThrottleTest,
       PreservesQueryParametersForBitflyerRedirect) {
  NavigateAndCommit(BitflyerUrl("/authorize"));

  content::MockNavigationHandle handle(
      GURL("rewards://bitflyer/"
           "authorization?error=access_denied&state="
           "2B57A19DD21010147403EC0FFDD4C4F0634DAA6094A98AB5A0F2D9A67C3E16F6&"
           "error_description=User+does+not+meet+minimum+requirements"),
      main_rfh());
  ConfigureValidInitiator(handle);

  EXPECT_EQ(content::NavigationThrottle::CANCEL, RunWillStart(handle));
  ASSERT_TRUE(web_contents()->GetController().GetPendingEntry());
  EXPECT_EQ(
      web_contents()->GetController().GetPendingEntry()->GetURL(),
      GURL("chrome://rewards/bitflyer/authorization?error=access_denied&state="
           "2B57A19DD21010147403EC0FFDD4C4F0634DAA6094A98AB5A0F2D9A67C3E16F6&"
           "error_description=User+does+not+meet+minimum+requirements"));
}

TEST_P(RewardsProtocolNavigationThrottleInvalidRedirectTest,
       DoesNotLoadRewardsUrl) {
  const auto& [name, committed_url, redirect_url] = GetParam();
  NavigateAndCommit(committed_url);

  content::MockNavigationHandle handle(GURL(redirect_url), main_rfh());
  ConfigureValidInitiator(handle);

  EXPECT_EQ(content::NavigationThrottle::CANCEL, RunWillStart(handle));
  EXPECT_FALSE(web_contents()->GetController().GetPendingEntry());
}

INSTANTIATE_TEST_SUITE_P(
    InvalidRedirects,
    RewardsProtocolNavigationThrottleInvalidRedirectTest,
    ::testing::Values(
        InvalidRedirectParam{"no_redirect_to_enable", BitflyerUrl(),
                             "rewards://enable"},
        InvalidRedirectParam{"no_redirect_for_unknown_wallet_providers",
                             UpholdUrl(), "rewards://unknown/authorization"},
        InvalidRedirectParam{"no_redirect_to_each_others_redirect_url",
                             BitflyerUrl(), "rewards://uphold/authorization"},
        InvalidRedirectParam{"no_redirect_to_non_authorization_path",
                             UpholdUrl(), "rewards://uphold/settings"},
        InvalidRedirectParam{"no_redirect_to_provider_root", UpholdUrl(),
                             "rewards://uphold"},
        InvalidRedirectParam{"no_redirect_to_nested_authorization_path",
                             UpholdUrl(),
                             "rewards://uphold/authorization/extra"},
        InvalidRedirectParam{"no_redirect_via_path_traversal", UpholdUrl(),
                             "rewards://uphold/../settings"}),
    [](const auto& info) { return std::get<0>(info.param); });

TEST_F(RewardsProtocolNavigationThrottleTest,
       AllowsServerRedirectChainWithinAllowedProvider) {
  const GURL rewards_url("rewards://uphold/authorization?code=123");
  content::MockNavigationHandle handle(rewards_url, main_rfh());
  ConfigureValidInitiator(handle);
  handle.set_redirect_chain({UpholdUrl("/step2"), rewards_url});

  EXPECT_EQ(content::NavigationThrottle::CANCEL, RunWillRedirect(handle));
  ASSERT_TRUE(web_contents()->GetController().GetPendingEntry());
  EXPECT_EQ(web_contents()->GetController().GetPendingEntry()->GetURL(),
            GURL("chrome://rewards/uphold/authorization?code=123"));
}

TEST_F(RewardsProtocolNavigationThrottleTest,
       RejectsServerRedirectThroughUntrustedIntermediateHost) {
  const GURL rewards_url("rewards://uphold/authorization?code=123");
  content::MockNavigationHandle handle(rewards_url, main_rfh());
  ConfigureValidInitiator(handle);
  handle.set_redirect_chain({GURL("https://evil.com/bounce"), rewards_url});

  EXPECT_EQ(content::NavigationThrottle::CANCEL, RunWillRedirect(handle));
  EXPECT_FALSE(web_contents()->GetController().GetPendingEntry());
}

TEST_F(RewardsProtocolNavigationThrottleTest,
       RejectsServerRedirectThroughHttpIntermediateHop) {
  const GURL rewards_url("rewards://uphold/authorization?code=123");
  content::MockNavigationHandle handle(rewards_url, main_rfh());
  ConfigureValidInitiator(handle);
  handle.set_redirect_chain({MakeHttpUrl(UpholdUrl("/step2")), rewards_url});

  EXPECT_EQ(content::NavigationThrottle::CANCEL, RunWillRedirect(handle));
  EXPECT_FALSE(web_contents()->GetController().GetPendingEntry());
}

TEST_F(RewardsProtocolNavigationThrottleTest,
       RejectsServerRedirectThroughDifferentProvider) {
  const GURL rewards_url("rewards://uphold/authorization?code=123");
  content::MockNavigationHandle handle(rewards_url, main_rfh());
  ConfigureValidInitiator(handle);
  handle.set_redirect_chain({BitflyerUrl("/bounce"), rewards_url});

  EXPECT_EQ(content::NavigationThrottle::CANCEL, RunWillRedirect(handle));
  EXPECT_FALSE(web_contents()->GetController().GetPendingEntry());
}

}  // namespace brave_rewards
