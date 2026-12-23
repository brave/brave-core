/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include <algorithm>

#include "base/check.h"
#include "brave/app/brave_command_ids.h"
#include "brave/browser/brave_wallet/brave_wallet_context_utils.h"
#include "brave/browser/brave_wallet/brave_wallet_service_factory.h"
#include "brave/browser/ui/browser_commands.h"
#include "brave/components/brave_wallet/browser/brave_wallet_utils.h"
#include "brave/components/brave_wallet/browser/pref_names.h"
#include "brave/components/brave_wallet/common/common_utils.h"
#include "brave/components/sidebar/buildflags/buildflags.h"
#include "brave/components/tor/buildflags/buildflags.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_window.h"
#include "chrome/browser/ui/browser_command_controller.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/policy/core/browser/browser_policy_connector.h"
#include "components/policy/core/common/mock_configuration_policy_provider.h"
#include "components/policy/core/common/policy_map.h"
#include "components/policy/policy_constants.h"
#include "components/prefs/pref_service.h"
#include "components/user_prefs/user_prefs.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/navigation_handle_observer.h"
#include "extensions/common/constants.h"
#include "third_party/abseil-cpp/absl/strings/str_format.h"
#include "url/gurl.h"

#if BUILDFLAG(ENABLE_SIDEBAR)
#include "brave/browser/ui/sidebar/sidebar_controller.h"
#include "brave/browser/ui/sidebar/sidebar_model.h"
#include "brave/components/sidebar/browser/sidebar_item.h"
#endif  // BUILDFLAG(ENABLE_SIDEBAR)

namespace policy {

class BraveWalletPolicyTest : public InProcessBrowserTest,
                              public ::testing::WithParamInterface<bool> {
 public:
  BraveWalletPolicyTest() = default;
  ~BraveWalletPolicyTest() override = default;

  void SetUpInProcessBrowserTestFixture() override {
    EXPECT_CALL(provider_, IsInitializationComplete(testing::_))
        .WillRepeatedly(testing::Return(true));
    BrowserPolicyConnector::SetPolicyProviderForTesting(&provider_);
    PolicyMap policies;
    policies.Set(key::kBraveWalletDisabled, POLICY_LEVEL_MANDATORY,
                 POLICY_SCOPE_USER, POLICY_SOURCE_PLATFORM,
                 base::Value(IsBraveWalletDisabledTest()), nullptr);
    provider_.UpdateChromePolicy(policies);
  }

  bool IsBraveWalletDisabledTest() { return GetParam(); }

  content::WebContents* web_contents() const {
    return browser()->tab_strip_model()->GetActiveWebContents();
  }

  content::BrowserContext* browser_context() {
    return web_contents()->GetBrowserContext();
  }

  Profile* profile() { return browser()->GetProfile(); }

  PrefService* prefs() { return user_prefs::UserPrefs::Get(browser_context()); }

 private:
  MockConfigurationPolicyProvider provider_;
};

// Verify that brave_wallet::IsDisabledByPolicy works correctly based on the
// preference set by the policy.
IN_PROC_BROWSER_TEST_P(BraveWalletPolicyTest, IsBraveWalletDisabled) {
  EXPECT_TRUE(
      prefs()->FindPreference(brave_wallet::kBraveWalletDisabledByPolicy));
  if (IsBraveWalletDisabledTest()) {
    EXPECT_TRUE(
        prefs()->GetBoolean(brave_wallet::kBraveWalletDisabledByPolicy));
    EXPECT_FALSE(brave_wallet::IsAllowed(prefs()));
    EXPECT_FALSE(brave_wallet::IsAllowedForContext(profile()));
  } else {
    EXPECT_FALSE(
        prefs()->GetBoolean(brave_wallet::kBraveWalletDisabledByPolicy));
    EXPECT_TRUE(brave_wallet::IsAllowed(prefs()));
    EXPECT_TRUE(brave_wallet::IsAllowedForContext(profile()));

    auto* profile = browser()->GetProfile();
    auto* incognito_profile = CreateIncognitoBrowser(profile)->GetProfile();
    ui_test_utils::BrowserCreatedObserver browser_creation_observer;
    profiles::SwitchToGuestProfile();
    BrowserWindowInterface* guest_browser = browser_creation_observer.Wait();
    DCHECK(guest_browser);
    auto* guest_profile = guest_browser->GetProfile();
    ASSERT_TRUE(guest_profile->IsGuestSession());

#if BUILDFLAG(ENABLE_TOR)
    ui_test_utils::BrowserCreatedObserver tor_browser_creation_observer;
    brave::NewOffTheRecordWindowTor(browser());
    BrowserWindowInterface* tor_browser = tor_browser_creation_observer.Wait();
    DCHECK(tor_browser);
    auto* tor_profile = tor_browser->GetProfile();
    ASSERT_TRUE(tor_profile->IsTor());
#endif

    // By default the wallet should not be allowed for private, guest, or tor.
    EXPECT_FALSE(brave_wallet::IsAllowedForContext(incognito_profile));
#if BUILDFLAG(ENABLE_TOR)
    EXPECT_FALSE(brave_wallet::IsAllowedForContext(tor_profile));
#endif
    EXPECT_FALSE(brave_wallet::IsAllowedForContext(guest_profile));

    // Setting pref should allow it for incognito, but not for guest, or tor.
    prefs()->SetBoolean(brave_wallet::kBraveWalletPrivateWindowsEnabled, true);
    EXPECT_TRUE(brave_wallet::IsAllowedForContext(incognito_profile));
#if BUILDFLAG(ENABLE_TOR)
    EXPECT_FALSE(brave_wallet::IsAllowedForContext(tor_profile));
#endif
    EXPECT_FALSE(brave_wallet::IsAllowedForContext(guest_profile));
  }
}

// Verify that Wallet service doesn't get created when Brave Wallet is
// disabled by policy.
IN_PROC_BROWSER_TEST_P(BraveWalletPolicyTest, GetWalletService) {
  if (IsBraveWalletDisabledTest()) {
    EXPECT_EQ(brave_wallet::BraveWalletServiceFactory::GetServiceForContext(
                  profile()),
              nullptr);
  } else {
    EXPECT_NE(brave_wallet::BraveWalletServiceFactory::GetServiceForContext(
                  profile()),
              nullptr);
  }
}

// Verify that Wallet menu item isn't enabled in the app menu when Brave
// Wallet is disabled by policy.
IN_PROC_BROWSER_TEST_P(BraveWalletPolicyTest, AppMenuItemDisabled) {
  auto* command_controller = chrome::BrowserCommandController::From(browser());
  if (IsBraveWalletDisabledTest()) {
    EXPECT_FALSE(command_controller->IsCommandEnabled(IDC_SHOW_BRAVE_WALLET));
  } else {
    EXPECT_TRUE(command_controller->IsCommandEnabled(IDC_SHOW_BRAVE_WALLET));
  }
}

// Verify that brave://wallet page isn't reachable when Brave Wallet is
// disabled by policy.
IN_PROC_BROWSER_TEST_P(BraveWalletPolicyTest, WalletPageAccess) {
  const GURL url("chrome://wallet");
  auto* rfh = ui_test_utils::NavigateToURL(browser(), url);
  ASSERT_TRUE(rfh);
  EXPECT_EQ(IsBraveWalletDisabledTest(), rfh->IsErrorDocument());
}

#if BUILDFLAG(ENABLE_SIDEBAR)
// Verify that the wallet item is not shown in the sidebar when Brave Wallet is
// disabled by policy.
IN_PROC_BROWSER_TEST_P(BraveWalletPolicyTest, WalletInSidebar) {
  sidebar::SidebarController* controller =
      sidebar::SidebarController::From(browser());
  sidebar::SidebarModel* model = controller->model();

  const auto items = model->GetAllSidebarItems();
  EXPECT_LT(0UL, items.size());

  const auto iter = std::ranges::find_if(items, [](const auto& i) {
    return (i.built_in_item_type ==
            sidebar::SidebarItem::BuiltInItemType::kWallet);
  });

  if (IsBraveWalletDisabledTest()) {
    EXPECT_TRUE(iter == items.end());
  } else {
    EXPECT_FALSE(iter == items.end());
  }
}
#endif  // BUILDFLAG(ENABLE_SIDEBAR)

// Verify that Web3 settings pages are not accessible when Brave Wallet is
// disabled by policy.
IN_PROC_BROWSER_TEST_P(BraveWalletPolicyTest, Web3SettingsPagesAccess) {
  std::vector<GURL> web3_urls = {
      GURL("chrome://settings/content/ethereum"),
      GURL("chrome://settings/content/solana"),
      GURL("chrome://settings/web3"),
  };

  // Only test Cardano if it's enabled
  if (brave_wallet::IsCardanoDAppSupportEnabled()) {
    web3_urls.push_back(GURL("chrome://settings/content/cardano"));
  }

  for (const auto& url : web3_urls) {
    auto* rfh = ui_test_utils::NavigateToURL(browser(), url);
    ASSERT_TRUE(rfh);

    if (IsBraveWalletDisabledTest()) {
      // When wallet is disabled, these pages should redirect
      EXPECT_TRUE(web_contents()->GetLastCommittedURL() != url);
    } else {
      // When wallet is enabled, these pages should be accessible
      EXPECT_FALSE(rfh->IsErrorDocument());
      EXPECT_EQ(web_contents()->GetLastCommittedURL(), url);
    }
  }
}

// Verify that Web3 menu item is not available when Brave Wallet is disabled by
// policy.
IN_PROC_BROWSER_TEST_P(BraveWalletPolicyTest, Web3MenuVisibility) {
  // Navigate to the main settings page
  const GURL settings_url("chrome://settings");
  auto* rfh = ui_test_utils::NavigateToURL(browser(), settings_url);
  ASSERT_TRUE(rfh);
  EXPECT_FALSE(rfh->IsErrorDocument());

  // Wait for the page to load completely
  content::WaitForLoadStop(web_contents());

  // Check the JavaScript values that control Web3 menu visibility
  const std::string web3_script = R"(
    (function() {
      // The Web3 menu should be visible if isBraveWalletAllowed is true
      return loadTimeData.getBoolean('isBraveWalletAllowed');
    })();
  )";

  bool web3_menu_item_exists =
      content::EvalJs(web_contents(), web3_script).ExtractBool();

  if (IsBraveWalletDisabledTest()) {
    // When wallet is disabled, Web3 menu item should not exist
    EXPECT_FALSE(web3_menu_item_exists);
  } else {
    // When wallet is enabled, Web3 menu item should exist
    EXPECT_TRUE(web3_menu_item_exists);
  }
}

INSTANTIATE_TEST_SUITE_P(
    BraveWalletPolicyTest,
    BraveWalletPolicyTest,
    ::testing::Bool(),
    [](const testing::TestParamInfo<BraveWalletPolicyTest::ParamType>& info) {
      return absl::StrFormat("BraveWallet_%sByPolicy",
                             info.param ? "Disabled" : "NotDisabled");
    });

}  // namespace policy
