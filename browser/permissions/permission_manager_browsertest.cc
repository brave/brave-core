/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_wallet/common/buildflags/buildflags.h"

#if BUILDFLAG(ENABLE_BRAVE_WALLET)

#include <array>
#include <ranges>
#include <utility>
#include <vector>

#include "base/check.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/raw_ptr.h"
#include "base/notreached.h"
#include "base/test/bind.h"
#include "base/test/run_until.h"
#include "base/test/test_future.h"
#include "brave/components/brave_wallet/browser/brave_wallet_utils.h"
#include "brave/components/brave_wallet/browser/permission_utils.h"
#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"
#include "brave/components/brave_wallet/common/common_utils.h"
#include "brave/components/permissions/contexts/brave_wallet_permission_context.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/permissions/permission_manager_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/content_settings/core/common/content_settings.h"
#include "components/content_settings/core/common/content_settings_types.h"
#include "components/permissions/permission_manager.h"
#include "components/permissions/permission_request_manager.h"
#include "components/permissions/permissions_client.h"
#include "components/permissions/request_type.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/test_utils.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "url/gurl.h"
#include "url/origin.h"

using base::test::TestFuture;

namespace permissions {

namespace {

class PermissionRequestManagerObserver
    : public PermissionRequestManager::Observer {
 public:
  explicit PermissionRequestManagerObserver(PermissionRequestManager* manager)
      : manager_(manager) {
    manager_->AddObserver(this);
  }

  ~PermissionRequestManagerObserver() override {
    manager_->RemoveObserver(this);
  }

  // PermissionRequestManager::Observer:
  void OnPromptAdded() override { is_showing_bubble_ = true; }
  void OnPromptRemoved() override { is_showing_bubble_ = false; }
  void OnRequestsFinalized() override { is_requests_finalized_ = true; }

  bool IsShowingBubble() { return is_showing_bubble_; }
  bool IsRequestsFinalized() { return is_requests_finalized_; }
  void Reset() { is_showing_bubble_ = is_requests_finalized_ = false; }

 private:
  raw_ptr<PermissionRequestManager> manager_ = nullptr;
  bool is_showing_bubble_ = false;
  bool is_requests_finalized_ = false;
};

// Two accounts of `coin` to request permissions for.
std::vector<brave_wallet::mojom::AccountIdPtr> MakeTestAccounts(
    brave_wallet::mojom::CoinType coin) {
  using brave_wallet::mojom::AccountKind;
  using brave_wallet::mojom::CoinType;
  using brave_wallet::mojom::KeyringId;

  std::vector<brave_wallet::mojom::AccountIdPtr> accounts;
  switch (coin) {
    case CoinType::ETH:
      accounts.push_back(brave_wallet::MakeAccountId(
          CoinType::ETH, KeyringId::kDefault, AccountKind::kDerived,
          "0xaf5Ad1E10926C0Ee4af4eDAC61DD60E853753f8A"));
      accounts.push_back(brave_wallet::MakeAccountId(
          CoinType::ETH, KeyringId::kDefault, AccountKind::kDerived,
          "0x407637cC04893DA7FA4A7C0B58884F82d69eD448"));
      break;
    case CoinType::SOL:
      accounts.push_back(brave_wallet::MakeAccountId(
          CoinType::SOL, KeyringId::kSolana, AccountKind::kDerived,
          "BrG44HdsEhzapvs8bEqzvkq4egwevS3fRE6ze2ENo6S8"));
      accounts.push_back(brave_wallet::MakeAccountId(
          CoinType::SOL, KeyringId::kSolana, AccountKind::kDerived,
          "JDqrvDz8d8tFCADashbUKQDKfJZFobNy13ugN65t1wvV"));
      break;
    case CoinType::ADA:
      accounts.push_back(brave_wallet::MakeIndexBasedAccountId(
          CoinType::ADA, KeyringId::kCardanoMainnet, AccountKind::kDerived, 0));
      accounts.push_back(brave_wallet::MakeIndexBasedAccountId(
          CoinType::ADA, KeyringId::kCardanoMainnet, AccountKind::kDerived, 1));
      break;
    default:
      NOTREACHED();
  }
  return accounts;
}

// Sub-request origins the permission prompts of `accounts` are created for.
std::vector<url::Origin> GetSubRequestOrigins(
    const url::Origin& origin,
    const std::vector<brave_wallet::mojom::AccountIdPtr>& accounts) {
  std::vector<url::Origin> sub_request_origins;
  for (const auto& account : accounts) {
    auto sub_request_origin =
        brave_wallet::GetSubRequestOrigin(origin, account);
    CHECK(sub_request_origin);
    sub_request_origins.push_back(*sub_request_origin);
  }
  return sub_request_origins;
}

}  // namespace

class PermissionManagerBrowserTest : public InProcessBrowserTest {
 public:
  PermissionManagerBrowserTest()
      : https_server_(net::EmbeddedTestServer::TYPE_HTTPS) {}

  ~PermissionManagerBrowserTest() override = default;

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    host_resolver()->AddRule("*", "127.0.0.1");
    https_server_.SetSSLConfig(net::EmbeddedTestServer::CERT_TEST_NAMES);
    https_server()->ServeFilesFromSourceDirectory(GetChromeTestDataDir());
    ASSERT_TRUE(https_server()->Start());
  }

  PermissionRequestManager* GetPermissionRequestManager() {
    return PermissionRequestManager::FromWebContents(
        browser()->tab_strip_model()->GetActiveWebContents());
  }

  HostContentSettingsMap* host_content_settings_map(Profile* profile) {
    return HostContentSettingsMapFactory::GetForProfile(profile);
  }

  content::WebContents* web_contents() {
    return browser()->tab_strip_model()->GetActiveWebContents();
  }
  url::Origin GetLastCommitedOrigin() {
    return url::Origin::Create(web_contents()->GetLastCommittedURL());
  }

  net::EmbeddedTestServer* https_server() { return &https_server_; }

 protected:
  net::test_server::EmbeddedTestServer https_server_;
};

IN_PROC_BROWSER_TEST_F(PermissionManagerBrowserTest, RequestPermissions) {
  const GURL& url = https_server()->GetURL("a.test", "/empty.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));

  auto* permission_request_manager = GetPermissionRequestManager();
  EXPECT_FALSE(permission_request_manager->IsRequestInProgress());
  struct TestEntries {
    ContentSettingsType type;
    brave_wallet::mojom::CoinType coin;
  };
  auto cases = std::to_array<TestEntries>(
      {{ContentSettingsType::BRAVE_ETHEREUM,
        brave_wallet::mojom::CoinType::ETH},
       {ContentSettingsType::BRAVE_SOLANA, brave_wallet::mojom::CoinType::SOL},
       {ContentSettingsType::BRAVE_CARDANO,
        brave_wallet::mojom::CoinType::ADA}});
  for (auto& test_case : cases) {
    SCOPED_TRACE(testing::Message() << test_case.type);

    const auto accounts = MakeTestAccounts(test_case.coin);
    RequestType request_type = ContentSettingsTypeToRequestType(test_case.type);

    const auto sub_request_origins =
        GetSubRequestOrigins(GetLastCommitedOrigin(), accounts);

    auto observer = std::make_unique<PermissionRequestManagerObserver>(
        permission_request_manager);

    TestFuture<std::vector<brave_wallet::mojom::AccountIdPtr>>
        request_permissions_future;
    BraveWalletPermissionContext::RequestWalletPermissions(
        accounts, url::Origin::Create(url),
        web_contents()->GetPrimaryMainFrame(),
        request_permissions_future.GetCallback());

    ASSERT_TRUE(
        base::test::RunUntil([&] { return observer->IsShowingBubble(); }));

    EXPECT_TRUE(permission_request_manager->IsRequestInProgress());
    EXPECT_TRUE(observer->IsShowingBubble());
    // update anchor should not dismiss the bubble
    permission_request_manager->UpdateAnchor();
    EXPECT_TRUE(observer->IsShowingBubble());

    // Check sub-requests are created as expected.
    EXPECT_EQ(permission_request_manager->Requests().size(), accounts.size());
    for (const auto [request, sub_request_origin] : std::views::zip(
             permission_request_manager->Requests(), sub_request_origins)) {
      SCOPED_TRACE(testing::Message() << sub_request_origin);

      EXPECT_EQ(request->request_type(), request_type);
      EXPECT_EQ(sub_request_origin.GetURL(), request->requesting_origin());
    }

    // Test dismissing request.
    permissions::BraveWalletPermissionContext::Cancel(web_contents());
    EXPECT_TRUE(request_permissions_future.Take().empty());
    EXPECT_TRUE(observer->IsRequestsFinalized());
    EXPECT_TRUE(!observer->IsShowingBubble());

    for (const auto& sub_request_origin : sub_request_origins) {
      SCOPED_TRACE(testing::Message() << sub_request_origin);

      EXPECT_EQ(host_content_settings_map(browser()->GetProfile())
                    ->GetContentSetting(sub_request_origin.GetURL(),
                                        GetLastCommitedOrigin().GetURL(),
                                        test_case.type),
                ContentSetting::CONTENT_SETTING_ASK);
    }

    observer->Reset();
    BraveWalletPermissionContext::RequestWalletPermissions(
        accounts, url::Origin::Create(url),
        web_contents()->GetPrimaryMainFrame(),
        request_permissions_future.GetCallback());

    ASSERT_TRUE(
        base::test::RunUntil([&] { return observer->IsShowingBubble(); }));
    EXPECT_TRUE(permission_request_manager->IsRequestInProgress());
    EXPECT_TRUE(observer->IsShowingBubble());
    // update anchor should not dismiss the bubble
    permission_request_manager->UpdateAnchor();
    EXPECT_TRUE(observer->IsShowingBubble());

    // Check sub-requests are created as expected.
    EXPECT_EQ(permission_request_manager->Requests().size(), accounts.size());
    for (const auto [request, sub_request_origin] : std::views::zip(
             permission_request_manager->Requests(), sub_request_origins)) {
      SCOPED_TRACE(testing::Message() << sub_request_origin);

      EXPECT_EQ(request->request_type(), request_type);
      EXPECT_EQ(sub_request_origin.GetURL(), request->requesting_origin());
    }

    // Test accepting request with one of the accounts.
    permissions::BraveWalletPermissionContext::AcceptOrCancel(
        accounts[1], brave_wallet::mojom::PermissionLifetimeOption::kForever,
        web_contents());
    auto granted_accounts = request_permissions_future.Take();
    ASSERT_EQ(granted_accounts.size(), 1u);
    EXPECT_EQ(granted_accounts[0], accounts[1]);
    std::vector<ContentSetting> expected_settings(
        {ContentSetting::CONTENT_SETTING_ASK,
         ContentSetting::CONTENT_SETTING_ALLOW});
    EXPECT_TRUE(observer->IsRequestsFinalized());
    EXPECT_TRUE(!observer->IsShowingBubble());

    for (const auto [setting, sub_request_origin] :
         std::views::zip(expected_settings, sub_request_origins)) {
      SCOPED_TRACE(testing::Message() << sub_request_origin);

      EXPECT_EQ(host_content_settings_map(browser()->GetProfile())
                    ->GetContentSetting(sub_request_origin.GetURL(),
                                        GetLastCommitedOrigin().GetURL(),
                                        test_case.type),
                setting);
    }
  }
}

// Request callbacks run inside `AcceptDenyCancel()`. A decision they start must
// not finalize the requests that it is still iterating.
IN_PROC_BROWSER_TEST_F(PermissionManagerBrowserTest,
                       AcceptOrCancelIgnoresNestedDecision) {
  const GURL& url = https_server()->GetURL("a.test", "/empty.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));

  auto* permission_request_manager = GetPermissionRequestManager();
  const auto accounts = MakeTestAccounts(brave_wallet::mojom::CoinType::ETH);
  PermissionRequestManagerObserver observer(permission_request_manager);

  bool callback_ran_during_decision = false;
  size_t requests_after_nested_cancel = 0;
  TestFuture<std::vector<brave_wallet::mojom::AccountIdPtr>> future;
  BraveWalletPermissionContext::RequestWalletPermissions(
      accounts, url::Origin::Create(url), web_contents()->GetPrimaryMainFrame(),
      base::BindLambdaForTesting(
          [&](std::vector<brave_wallet::mojom::AccountIdPtr> granted) {
            callback_ran_during_decision =
                permission_request_manager->IsRequestInProgress();
            if (callback_ran_during_decision) {
              BraveWalletPermissionContext::Cancel(web_contents());
              requests_after_nested_cancel =
                  permission_request_manager->Requests().size();
            }
            future.SetValue(std::move(granted));
          }));
  ASSERT_TRUE(base::test::RunUntil([&] { return observer.IsShowingBubble(); }));

  BraveWalletPermissionContext::AcceptOrCancel(
      accounts[1], brave_wallet::mojom::PermissionLifetimeOption::kForever,
      web_contents());

  auto granted_accounts = future.Take();
  ASSERT_TRUE(callback_ran_during_decision);
  EXPECT_EQ(requests_after_nested_cancel, accounts.size());
  ASSERT_EQ(granted_accounts.size(), 1u);
  EXPECT_EQ(granted_accounts[0], accounts[1]);
  EXPECT_TRUE(observer.IsRequestsFinalized());
  EXPECT_FALSE(observer.IsShowingBubble());
}

IN_PROC_BROWSER_TEST_F(PermissionManagerBrowserTest,
                       RequestPermissionsTabClosed) {
  const GURL& url = https_server()->GetURL("a.test", "/empty.html");

  struct TestEntries {
    ContentSettingsType type;
    brave_wallet::mojom::CoinType coin;
  };
  auto cases = std::to_array<TestEntries>(
      {{ContentSettingsType::BRAVE_ETHEREUM,
        brave_wallet::mojom::CoinType::ETH},
       {ContentSettingsType::BRAVE_SOLANA, brave_wallet::mojom::CoinType::SOL},
       {ContentSettingsType::BRAVE_CARDANO,
        brave_wallet::mojom::CoinType::ADA}});
  for (auto& test_case : cases) {
    SCOPED_TRACE(testing::Message() << test_case.type);

    ASSERT_TRUE(AddTabAtIndexToBrowser(browser(), 0, url,
                                       ui::PAGE_TRANSITION_TYPED, true));
    auto* permission_request_manager = GetPermissionRequestManager();
    EXPECT_FALSE(permission_request_manager->IsRequestInProgress());
    const auto accounts = MakeTestAccounts(test_case.coin);
    RequestType request_type = ContentSettingsTypeToRequestType(test_case.type);

    const auto sub_request_origins =
        GetSubRequestOrigins(GetLastCommitedOrigin(), accounts);

    auto observer = std::make_unique<PermissionRequestManagerObserver>(
        permission_request_manager);

    BraveWalletPermissionContext::RequestWalletPermissions(
        accounts, url::Origin::Create(url),
        web_contents()->GetPrimaryMainFrame(), base::DoNothing());
    ASSERT_TRUE(
        base::test::RunUntil([&] { return observer->IsShowingBubble(); }));

    EXPECT_TRUE(permission_request_manager->IsRequestInProgress());
    EXPECT_TRUE(observer->IsShowingBubble());
    // update anchor should not dismiss the bubble
    permission_request_manager->UpdateAnchor();
    EXPECT_TRUE(observer->IsShowingBubble());

    // Check sub-requests are created as expected.
    EXPECT_EQ(permission_request_manager->Requests().size(), accounts.size());
    for (const auto [request, sub_request_origin] : std::views::zip(
             permission_request_manager->Requests(), sub_request_origins)) {
      SCOPED_TRACE(testing::Message() << sub_request_origin);

      EXPECT_EQ(request->request_type(), request_type);
      EXPECT_EQ(sub_request_origin.GetURL(), request->requesting_origin());
    }

    // Remove the observer before closing the tab.
    observer.reset();

    // Close tab with active request pending.
    content::WebContentsDestroyedWatcher tab_destroyed_watcher(web_contents());
    browser()->tab_strip_model()->CloseWebContentsAt(0,
                                                     TabCloseTypes::CLOSE_NONE);
    tab_destroyed_watcher.Wait();
  }
}

IN_PROC_BROWSER_TEST_F(PermissionManagerBrowserTest, GetCanonicalOrigin) {
  const GURL& url = https_server()->GetURL("a.test", "/empty.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));

  struct TestEntries {
    ContentSettingsType type;
    brave_wallet::mojom::CoinType coin;
  };
  auto cases = std::to_array<TestEntries>(
      {{ContentSettingsType::BRAVE_ETHEREUM,
        brave_wallet::mojom::CoinType::ETH},
       {ContentSettingsType::BRAVE_SOLANA, brave_wallet::mojom::CoinType::SOL},
       {ContentSettingsType::BRAVE_CARDANO,
        brave_wallet::mojom::CoinType::ADA}});
  for (auto& test_case : cases) {
    SCOPED_TRACE(testing::Message() << test_case.type);

    for (const auto& account : MakeTestAccounts(test_case.coin)) {
      auto origin =
          brave_wallet::GetSubRequestOrigin(GetLastCommitedOrigin(), account);
      ASSERT_TRUE(origin);

      EXPECT_EQ(origin->GetURL(),
                permissions::PermissionUtil::GetCanonicalOrigin(
                    *browser()->GetProfile(), test_case.type, origin->GetURL(),
                    GetLastCommitedOrigin().GetURL()))
          << "GetCanonicalOrigin should return requesting_origin for Ethereum "
             "permission.";
    }
  }
}

class PermissionManagerIncognitoBrowserTest : public InProcessBrowserTest {
 public:
  PermissionManagerIncognitoBrowserTest()
      : https_server_(net::EmbeddedTestServer::TYPE_HTTPS) {}

  ~PermissionManagerIncognitoBrowserTest() override = default;

  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    host_resolver()->AddRule("*", "127.0.0.1");
    https_server_.SetSSLConfig(net::EmbeddedTestServer::CERT_TEST_NAMES);
    https_server()->ServeFilesFromSourceDirectory(GetChromeTestDataDir());
    ASSERT_TRUE(https_server()->Start());
  }

  net::EmbeddedTestServer* https_server() { return &https_server_; }

  void TestRequestPermissionsDoNotLeak(BrowserWindowInterface* browser1,
                                       BrowserWindowInterface* browser2) {
    ASSERT_TRUE(ui_test_utils::NavigateToURL(
        browser1, https_server()->GetURL("a.test", "/empty.html")));

    auto* web_contents = browser1->tab_strip_model()->GetActiveWebContents();
    auto active_origin =
        url::Origin::Create(web_contents->GetLastCommittedURL());

    ContentSettingsType type = ContentSettingsType::BRAVE_ETHEREUM;

    std::vector<brave_wallet::mojom::AccountIdPtr> accounts;
    accounts.push_back(brave_wallet::MakeAccountId(
        brave_wallet::mojom::CoinType::ETH,
        brave_wallet::mojom::KeyringId::kDefault,
        brave_wallet::mojom::AccountKind::kDerived,
        "0xaf5Ad1E10926C0Ee4af4eDAC61DD60E853753f8A"));

    auto sub_request_origin =
        brave_wallet::GetSubRequestOrigin(active_origin, accounts[0]);
    ASSERT_TRUE(sub_request_origin);

    auto observer = std::make_unique<PermissionRequestManagerObserver>(
        PermissionRequestManager::FromWebContents(web_contents));

    TestFuture<std::vector<brave_wallet::mojom::AccountIdPtr>>
        request_permissions_future;

    BraveWalletPermissionContext::RequestWalletPermissions(
        accounts, active_origin, web_contents->GetPrimaryMainFrame(),
        request_permissions_future.GetCallback());

    ASSERT_TRUE(
        base::test::RunUntil([&] { return observer->IsShowingBubble(); }));
    permissions::BraveWalletPermissionContext::AcceptOrCancel(
        accounts[0], brave_wallet::mojom::PermissionLifetimeOption::kForever,
        web_contents);

    EXPECT_EQ(request_permissions_future.Take(), accounts);

    EXPECT_TRUE(observer->IsRequestsFinalized());
    EXPECT_TRUE(!observer->IsShowingBubble());

    // Verify the permission has changed for profile1
    EXPECT_EQ(
        HostContentSettingsMapFactory::GetForProfile(browser1->GetProfile())
            ->GetContentSetting(sub_request_origin->GetURL(),
                                active_origin.GetURL(), type),
        ContentSetting::CONTENT_SETTING_ALLOW);

    // Verify the permission hasn't leaked to profile2
    EXPECT_EQ(
        HostContentSettingsMapFactory::GetForProfile(browser2->GetProfile())
            ->GetContentSetting(sub_request_origin->GetURL(),
                                active_origin.GetURL(), type),
        ContentSetting::CONTENT_SETTING_ASK);
  }

 protected:
  net::test_server::EmbeddedTestServer https_server_;
};

IN_PROC_BROWSER_TEST_F(PermissionManagerIncognitoBrowserTest,
                       IncognitoPermissionsDoNotLeak) {
  auto* incognito_browser = CreateIncognitoBrowser(browser()->GetProfile());

  // Verify permissions do not leak from incognito profile into normal profile.
  TestRequestPermissionsDoNotLeak(incognito_browser, browser());
}

IN_PROC_BROWSER_TEST_F(PermissionManagerIncognitoBrowserTest,
                       PermissionsDoNotLeak) {
  auto* incognito_browser = CreateIncognitoBrowser(browser()->GetProfile());

  // Verify permissions do not leak from normal profile into incognito profile.
  TestRequestPermissionsDoNotLeak(browser(), incognito_browser);
}

}  // namespace permissions

#endif  // BUILDFLAG(ENABLE_BRAVE_WALLET)
