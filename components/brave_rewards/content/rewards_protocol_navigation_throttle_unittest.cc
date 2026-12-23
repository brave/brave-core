/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_rewards/content/rewards_protocol_navigation_throttle.h"

#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#include "base/location.h"
#include "base/task/sequenced_task_runner.h"
#include "base/test/test_future.h"
#include "brave/components/brave_ads/browser/test/fake_rewards_service.h"
#include "brave/components/brave_domains/urls.h"
#include "brave/components/brave_rewards/core/buildflags/endpoint_buildflags.h"
#include "brave/components/brave_rewards/core/pref_names.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/testing_pref_service.h"
#include "components/user_prefs/user_prefs.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/global_routing_id.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/navigation_throttle.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_controller.h"
#include "content/public/browser/web_ui_controller_factory.h"
#include "content/public/common/child_process_id.h"
#include "content/public/test/mock_navigation_handle.h"
#include "content/public/test/mock_navigation_throttle_registry.h"
#include "content/public/test/scoped_web_ui_controller_factory_registration.h"
#include "content/public/test/test_renderer_host.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"
#include "url/origin.h"

// clang-format off
// npm run test -- brave_components_unittests --filter="*RewardsProtocolNavigationThrottle*"
// clang-format on

using ::testing::TestWithParam;
using ::testing::Values;

namespace brave_rewards {

GURL TransformUrl(const GURL& url);

bool IsValidWalletProviderRedirect(
    const GURL& referrer_url,
    const GURL& redirect_url,
    const std::map<std::string, std::vector<GURL>>& allowed_referrer_urls);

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

  // The callback's host and path are canonicalized before the Rewards URL is
  // built, so the callback path cannot remove or replace the provider.
  EXPECT_EQ(TransformUrl(GURL("rewards://Uphold/authorization")),
            GURL("chrome://rewards/uphold/authorization"));
  EXPECT_EQ(TransformUrl(GURL("rewards://uphold/../settings")),
            GURL("chrome://rewards/uphold/settings"));
  // `\` is not a path separator for `rewards:` URLs, but it is for the
  // chrome://rewards URL. It must be resolved within the callback path.
  EXPECT_EQ(
      TransformUrl(GURL("rewards://uphold/authorization\\..\\..\\settings")),
      GURL("chrome://rewards/uphold/settings"));
  EXPECT_EQ(TransformUrl(GURL("rewards://uphold/authorization/?code=123")),
            GURL("chrome://rewards/uphold/authorization?code=123"));
  EXPECT_EQ(TransformUrl(GURL("rewards://uphold/authorization//?code=123")),
            GURL("chrome://rewards/uphold/authorization/?code=123"));
  EXPECT_FALSE(TransformUrl(GURL("rewards:///authorization")).is_valid());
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
      "no_redirect_to_provider_root",
      "https://uphold.com",
      "rewards://uphold",
      false
    },
    RewardsProtocolNavigationThrottleTestParamType{
      "no_redirect_to_non_authorization_path",
      "https://uphold.com",
      "rewards://uphold/settings",
      false
    },
    RewardsProtocolNavigationThrottleTestParamType{
      "no_redirect_to_nested_authorization_path",
      "https://uphold.com",
      "rewards://uphold/authorization/extra",
      false
    },
    RewardsProtocolNavigationThrottleTestParamType{
      "no_redirect_with_two_trailing_slashes",
      "https://uphold.com",
      "rewards://uphold/authorization//",
      false
    },
    RewardsProtocolNavigationThrottleTestParamType{
      "no_redirect_with_empty_path_segments",
      "https://uphold.com",
      "rewards://uphold//authorization",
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
      "success_with_trailing_slash",
      "https://uphold.com",
      "rewards://uphold/authorization/",
      true
    }),
  [](const auto& info) {
    return std::get<0>(info.param);
  }
);
// clang-format on

// Serves a plain `WebUIController` for chrome://rewards so that the throttle
// can load the Rewards page without a browser-layer WebUI factory.
class TestRewardsWebUIControllerFactory
    : public content::WebUIControllerFactory {
 public:
  std::unique_ptr<content::WebUIController> CreateWebUIControllerForURL(
      content::WebUI* web_ui,
      const GURL& url) override {
    return IsRewardsUrl(url)
               ? std::make_unique<content::WebUIController>(web_ui)
               : nullptr;
  }

  content::WebUI::TypeID GetWebUIType(content::BrowserContext* browser_context,
                                      const GURL& url) override {
    return IsRewardsUrl(url) ? &kWebUITypeId : content::WebUI::kNoWebUI;
  }

  bool UseWebUIForURL(content::BrowserContext* browser_context,
                      const GURL& url) override {
    return IsRewardsUrl(url);
  }

 private:
  static bool IsRewardsUrl(const GURL& url) {
    return url.SchemeIs("chrome") && url.host() == "rewards";
  }

  static constexpr int kWebUITypeId = 0;
};

class RewardsProtocolNavigationThrottleNavigationTest
    : public content::RenderViewHostTestHarness {
 protected:
  void SetUp() override {
    content::RenderViewHostTestHarness::SetUp();
    prefs_.registry()->RegisterBooleanPref(prefs::kEnabled, true);
    user_prefs::UserPrefs::Set(browser_context(), &prefs_);
    NavigateAndCommit(ProviderUrl("/authorize"));
  }

  static GURL ProviderUrl(std::string_view path) {
    return GURL(BUILDFLAG(UPHOLD_PRODUCTION_OAUTH_URL)).Resolve(path);
  }

  static GURL HttpProviderUrl(std::string_view path) {
    GURL::Replacements replacements;
    replacements.SetSchemeStr(url::kHttpScheme);
    return ProviderUrl(path).ReplaceComponents(replacements);
  }

  // Marks `handle` as initiated by the current document in the primary main
  // frame.
  void SetMainFrameInitiator(content::MockNavigationHandle& handle) {
    const auto frame_token = main_rfh()->GetGlobalFrameToken();
    handle.set_is_renderer_initiated(true);
    handle.set_initiator_frame_token(&frame_token.frame_token);
    handle.set_initiator_process_id(
        content::ChildProcessId::FromUnsafeValue(frame_token.child_id));
    handle.set_initiator_origin(main_rfh()->GetLastCommittedOrigin());
  }

  content::NavigationThrottle::ThrottleAction RunThrottle(
      content::MockNavigationHandle& handle,
      bool is_redirect = false) {
    content::MockNavigationThrottleRegistry registry(
        &handle,
        content::MockNavigationThrottleRegistry::RegistrationMode::kHold);
    RewardsProtocolNavigationThrottle::MaybeCreateAndAdd(registry,
                                                         &rewards_service_);
    EXPECT_EQ(1u, registry.throttles().size());
    if (registry.throttles().empty()) {
      return content::NavigationThrottle::PROCEED;
    }
    auto& throttle = *registry.throttles().front();
    const auto action = is_redirect ? throttle.WillRedirectRequest().action()
                                    : throttle.WillStartRequest().action();
    // Wait behind the callback load posted by the throttle on this sequence.
    base::test::TestFuture<void> after_callback;
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, after_callback.GetCallback());
    EXPECT_TRUE(after_callback.Wait());
    return action;
  }

  const content::NavigationEntry* GetPendingEntry() {
    return web_contents()->GetController().GetPendingEntry();
  }

 private:
  TestingPrefServiceSimple prefs_;
  brave_ads::test::FakeRewardsService rewards_service_;
  TestRewardsWebUIControllerFactory web_ui_controller_factory_;
  content::ScopedWebUIControllerFactoryRegistration
      web_ui_controller_factory_registration_{&web_ui_controller_factory_};
};

TEST_F(RewardsProtocolNavigationThrottleNavigationTest,
       DoesNotRegisterWithoutRewardsService) {
  content::MockNavigationHandle handle(GURL("rewards://uphold/authorization"),
                                       main_rfh());
  SetMainFrameInitiator(handle);
  content::MockNavigationThrottleRegistry registry(
      &handle,
      content::MockNavigationThrottleRegistry::RegistrationMode::kHold);

  RewardsProtocolNavigationThrottle::MaybeCreateAndAdd(registry, nullptr);

  EXPECT_TRUE(registry.throttles().empty());
}

TEST_F(RewardsProtocolNavigationThrottleNavigationTest,
       DoesNotRegisterWhenRewardsDisabled) {
  user_prefs::UserPrefs::Get(browser_context())
      ->SetBoolean(prefs::kEnabled, false);
  content::MockNavigationHandle handle(GURL("rewards://uphold/authorization"),
                                       main_rfh());
  SetMainFrameInitiator(handle);
  content::MockNavigationThrottleRegistry registry(
      &handle,
      content::MockNavigationThrottleRegistry::RegistrationMode::kHold);
  brave_ads::test::FakeRewardsService rewards_service;

  RewardsProtocolNavigationThrottle::MaybeCreateAndAdd(registry,
                                                       &rewards_service);

  EXPECT_TRUE(registry.throttles().empty());
}

TEST_F(RewardsProtocolNavigationThrottleNavigationTest,
       LoadsRewardsPageWhenInitiatedByProviderPage) {
  content::MockNavigationHandle handle(
      GURL("rewards://uphold/authorization?code=123"), main_rfh());
  SetMainFrameInitiator(handle);

  EXPECT_EQ(content::NavigationThrottle::CANCEL, RunThrottle(handle));
  ASSERT_TRUE(GetPendingEntry());
  EXPECT_EQ(GURL("chrome://rewards/uphold/authorization?code=123"),
            GetPendingEntry()->GetURL());
}

TEST_F(RewardsProtocolNavigationThrottleNavigationTest,
       DoesNotLoadWhenInitiatedByAnotherFrame) {
  // For example, an opener navigating a popup that has a provider page
  // committed.
  content::MockNavigationHandle handle(
      GURL("rewards://uphold/authorization?code=123"), main_rfh());
  SetMainFrameInitiator(handle);
  const content::GlobalRenderFrameHostToken other_frame_token;
  handle.set_initiator_frame_token(&other_frame_token.frame_token);

  EXPECT_EQ(content::NavigationThrottle::CANCEL, RunThrottle(handle));
  EXPECT_FALSE(GetPendingEntry());
}

TEST_F(RewardsProtocolNavigationThrottleNavigationTest,
       DoesNotLoadForCrossOriginInitiator) {
  content::MockNavigationHandle handle(
      GURL("rewards://uphold/authorization?code=123"), main_rfh());
  SetMainFrameInitiator(handle);
  handle.set_initiator_origin(url::Origin::Create(GURL("https://example.com")));

  EXPECT_EQ(content::NavigationThrottle::CANCEL, RunThrottle(handle));
  EXPECT_FALSE(GetPendingEntry());
}

TEST_F(RewardsProtocolNavigationThrottleNavigationTest,
       DoesNotLoadForBrowserInitiatedNavigation) {
  content::MockNavigationHandle handle(
      GURL("rewards://uphold/authorization?code=123"), main_rfh());
  SetMainFrameInitiator(handle);
  handle.set_is_renderer_initiated(false);

  EXPECT_EQ(content::NavigationThrottle::CANCEL, RunThrottle(handle));
  EXPECT_FALSE(GetPendingEntry());
}

TEST_F(RewardsProtocolNavigationThrottleNavigationTest,
       DoesNotLoadWhenInitiatedByNonProviderPage) {
  NavigateAndCommit(GURL("https://example.com/"));

  content::MockNavigationHandle handle(
      GURL("rewards://uphold/authorization?code=123"), main_rfh());
  SetMainFrameInitiator(handle);

  EXPECT_EQ(content::NavigationThrottle::CANCEL, RunThrottle(handle));
  EXPECT_FALSE(GetPendingEntry());
}

TEST_F(RewardsProtocolNavigationThrottleNavigationTest,
       LoadsRewardsPageAfterRedirectWithinProvider) {
  const GURL rewards_url("rewards://uphold/authorization?code=123");
  content::MockNavigationHandle handle(rewards_url, main_rfh());
  SetMainFrameInitiator(handle);
  handle.set_redirect_chain({ProviderUrl("/callback"), rewards_url});

  EXPECT_EQ(content::NavigationThrottle::CANCEL,
            RunThrottle(handle, /*is_redirect=*/true));
  ASSERT_TRUE(GetPendingEntry());
  EXPECT_EQ(GURL("chrome://rewards/uphold/authorization?code=123"),
            GetPendingEntry()->GetURL());
}

TEST_F(RewardsProtocolNavigationThrottleNavigationTest,
       DoesNotLoadAfterRedirectThroughNonProviderHost) {
  const GURL rewards_url("rewards://uphold/authorization?code=123");
  content::MockNavigationHandle handle(rewards_url, main_rfh());
  SetMainFrameInitiator(handle);
  handle.set_redirect_chain({GURL("https://example.com/bounce"), rewards_url});

  EXPECT_EQ(content::NavigationThrottle::CANCEL,
            RunThrottle(handle, /*is_redirect=*/true));
  EXPECT_FALSE(GetPendingEntry());
}

enum class CallbackHop { kNone, kProvider, kHttpProvider, kOtherProvider };

struct BadCallbackParam {
  const char* name;
  const char* rewards_url;
  CallbackHop hop;
};

class RewardsProtocolNavigationThrottleBadCallbackTest
    : public RewardsProtocolNavigationThrottleNavigationTest,
      public testing::WithParamInterface<BadCallbackParam> {};

TEST_P(RewardsProtocolNavigationThrottleBadCallbackTest,
       DoesNotLoadRewardsPage) {
  const GURL rewards_url(GetParam().rewards_url);
  content::MockNavigationHandle handle(rewards_url, main_rfh());
  SetMainFrameInitiator(handle);
  switch (GetParam().hop) {
    case CallbackHop::kNone:
      break;
    case CallbackHop::kProvider:
      handle.set_redirect_chain({ProviderUrl("/callback"), rewards_url});
      break;
    case CallbackHop::kHttpProvider:
      handle.set_redirect_chain({HttpProviderUrl("/callback"), rewards_url});
      break;
    case CallbackHop::kOtherProvider:
      handle.set_redirect_chain(
          {GURL(BUILDFLAG(BITFLYER_PRODUCTION_URL)).Resolve("/bounce"),
           rewards_url});
      break;
  }

  EXPECT_EQ(content::NavigationThrottle::CANCEL,
            RunThrottle(handle, GetParam().hop != CallbackHop::kNone));
  EXPECT_FALSE(GetPendingEntry());
}

INSTANTIATE_TEST_SUITE_P(
    All,
    RewardsProtocolNavigationThrottleBadCallbackTest,
    testing::Values(
        BadCallbackParam{"RedirectThroughOtherProvider",
                         "rewards://uphold/authorization?code=123",
                         CallbackHop::kOtherProvider},
        BadCallbackParam{"RedirectToUnknownProvider",
                         "rewards://unknown/authorization?code=123",
                         CallbackHop::kProvider},
        BadCallbackParam{"RedirectToMissingProvider",
                         "rewards:///authorization?code=123",
                         CallbackHop::kProvider},
        BadCallbackParam{"OtherProviderCallback",
                         "rewards://bitflyer/authorization?code=123",
                         CallbackHop::kNone},
        BadCallbackParam{"RedirectThroughHttpProvider",
                         "rewards://uphold/authorization?code=123",
                         CallbackHop::kHttpProvider},
        BadCallbackParam{"ProviderRoot", "rewards://uphold?code=123",
                         CallbackHop::kNone},
        BadCallbackParam{"NonAuthorizationPath",
                         "rewards://uphold/settings?creator=example.com",
                         CallbackHop::kNone},
        BadCallbackParam{"NestedAuthorizationPath",
                         "rewards://uphold/authorization/extra?code=123",
                         CallbackHop::kNone}),
    [](const auto& info) { return info.param.name; });

TEST_F(RewardsProtocolNavigationThrottleNavigationTest,
       LoadsRewardsPageWithTrailingSlash) {
  content::MockNavigationHandle handle(
      GURL("rewards://uphold/authorization/?code=123"), main_rfh());
  SetMainFrameInitiator(handle);

  EXPECT_EQ(content::NavigationThrottle::CANCEL, RunThrottle(handle));
  ASSERT_TRUE(GetPendingEntry());
  EXPECT_EQ(GURL("chrome://rewards/uphold/authorization?code=123"),
            GetPendingEntry()->GetURL());
}

TEST_F(RewardsProtocolNavigationThrottleNavigationTest,
       DoesNotLoadWhenInitiatedByHttpProviderPage) {
  NavigateAndCommit(HttpProviderUrl("/authorize"));

  content::MockNavigationHandle handle(
      GURL("rewards://uphold/authorization?code=123"), main_rfh());
  SetMainFrameInitiator(handle);

  EXPECT_EQ(content::NavigationThrottle::CANCEL, RunThrottle(handle));
  EXPECT_FALSE(GetPendingEntry());
}

TEST_F(RewardsProtocolNavigationThrottleNavigationTest,
       DoesNotLoadWithoutInitiatorFrameToken) {
  content::MockNavigationHandle handle(
      GURL("rewards://uphold/authorization?code=123"), main_rfh());
  SetMainFrameInitiator(handle);
  handle.set_initiator_frame_token(nullptr);

  EXPECT_EQ(content::NavigationThrottle::CANCEL, RunThrottle(handle));
  EXPECT_FALSE(GetPendingEntry());
}

TEST_F(RewardsProtocolNavigationThrottleNavigationTest,
       DoesNotLoadWithoutInitiatorOrigin) {
  content::MockNavigationHandle handle(
      GURL("rewards://uphold/authorization?code=123"), main_rfh());
  const auto frame_token = main_rfh()->GetGlobalFrameToken();
  handle.set_is_renderer_initiated(true);
  handle.set_initiator_frame_token(&frame_token.frame_token);
  handle.set_initiator_process_id(
      content::ChildProcessId::FromUnsafeValue(frame_token.child_id));

  EXPECT_EQ(content::NavigationThrottle::CANCEL, RunThrottle(handle));
  EXPECT_FALSE(GetPendingEntry());
}

TEST_F(RewardsProtocolNavigationThrottleNavigationTest,
       IgnoresNavigationOutsidePrimaryMainFrame) {
  content::MockNavigationHandle handle(
      GURL("rewards://uphold/authorization?code=123"), main_rfh());
  SetMainFrameInitiator(handle);
  handle.set_is_in_primary_main_frame(false);

  EXPECT_EQ(content::NavigationThrottle::PROCEED, RunThrottle(handle));
  EXPECT_FALSE(GetPendingEntry());
}

TEST_F(RewardsProtocolNavigationThrottleNavigationTest,
       IgnoresNonRewardsNavigation) {
  content::MockNavigationHandle handle(ProviderUrl("/next"), main_rfh());
  SetMainFrameInitiator(handle);

  EXPECT_EQ(content::NavigationThrottle::PROCEED, RunThrottle(handle));
  EXPECT_FALSE(GetPendingEntry());
}

TEST_F(RewardsProtocolNavigationThrottleNavigationTest,
       DoesNotLoadForOpaqueInitiatorOrigin) {
  content::MockNavigationHandle handle(
      GURL("rewards://uphold/authorization?code=123"), main_rfh());
  SetMainFrameInitiator(handle);
  handle.set_initiator_origin(url::Origin());

  EXPECT_EQ(content::NavigationThrottle::CANCEL, RunThrottle(handle));
  EXPECT_FALSE(GetPendingEntry());
}

TEST_F(RewardsProtocolNavigationThrottleNavigationTest,
       LoadsRewardsPageForBitflyerCallbackWithQuery) {
  NavigateAndCommit(GURL(BUILDFLAG(BITFLYER_PRODUCTION_URL)).Resolve("/login"));

  content::MockNavigationHandle handle(
      GURL("rewards://bitflyer/"
           "authorization?error=access_denied&state="
           "2B57A19DD21010147403EC0FFDD4C4F0634DAA6094A98AB5A0F2D9A67C3E16F6&"
           "error_description=User+does+not+meet+minimum+requirements"),
      main_rfh());
  SetMainFrameInitiator(handle);

  EXPECT_EQ(content::NavigationThrottle::CANCEL, RunThrottle(handle));
  ASSERT_TRUE(GetPendingEntry());
  EXPECT_EQ(
      GURL("chrome://rewards/bitflyer/authorization?error=access_denied&state="
           "2B57A19DD21010147403EC0FFDD4C4F0634DAA6094A98AB5A0F2D9A67C3E16F6&"
           "error_description=User+does+not+meet+minimum+requirements"),
      GetPendingEntry()->GetURL());
}

TEST_F(RewardsProtocolNavigationThrottleNavigationTest,
       LoadsRewardsPageWhenInitiatedByGate3) {
  NavigateAndCommit(
      brave_domains::GetGate3URL().Resolve("/api/oauth/uphold/production/"));

  content::MockNavigationHandle handle(
      GURL("rewards://uphold/authorization?code=123"), main_rfh());
  SetMainFrameInitiator(handle);

  EXPECT_EQ(content::NavigationThrottle::CANCEL, RunThrottle(handle));
  ASSERT_TRUE(GetPendingEntry());
  EXPECT_EQ(GURL("chrome://rewards/uphold/authorization?code=123"),
            GetPendingEntry()->GetURL());
}

}  // namespace brave_rewards
