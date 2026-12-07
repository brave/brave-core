/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/permissions/contexts/brave_wallet_permission_context.h"

#include <string>
#include <string_view>
#include <vector>

#include "base/command_line.h"
#include "brave/components/brave_wallet/browser/permission_utils.h"
#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"
#include "brave/components/brave_wallet/common/common_utils.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/content_settings/core/common/content_settings.h"
#include "components/content_settings/core/common/content_settings_types.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/content_mock_cert_verifier.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace permissions {

class BraveWalletPermissionContextBrowserTest : public InProcessBrowserTest {
 public:
  BraveWalletPermissionContextBrowserTest() = default;
  ~BraveWalletPermissionContextBrowserTest() override = default;

  void SetUpCommandLine(base::CommandLine* command_line) override {
    InProcessBrowserTest::SetUpCommandLine(command_line);
    mock_cert_verifier_.SetUpCommandLine(command_line);
  }

  void SetUpInProcessBrowserTestFixture() override {
    InProcessBrowserTest::SetUpInProcessBrowserTestFixture();
    mock_cert_verifier_.SetUpInProcessBrowserTestFixture();
  }

  void TearDownInProcessBrowserTestFixture() override {
    mock_cert_verifier_.TearDownInProcessBrowserTestFixture();
    InProcessBrowserTest::TearDownInProcessBrowserTestFixture();
  }

  void SetUpOnMainThread() override {
    mock_cert_verifier_.mock_cert_verifier()->set_default_result(net::OK);
    host_resolver()->AddRule("*", "127.0.0.1");
    https_server()->ServeFilesFromSourceDirectory(GetChromeTestDataDir());
    ASSERT_TRUE(https_server()->Start());
  }

  HostContentSettingsMap* host_content_settings_map() {
    return HostContentSettingsMapFactory::GetForProfile(
        browser()->GetProfile());
  }

  content::WebContents* web_contents() {
    return browser()->tab_strip_model()->GetActiveWebContents();
  }

  url::Origin GetLastCommitedOrigin() {
    return url::Origin::Create(web_contents()->GetLastCommittedURL());
  }

  net::EmbeddedTestServer* https_server() { return &https_server_; }

 protected:
  content::ContentMockCertVerifier mock_cert_verifier_;
  net::test_server::EmbeddedTestServer https_server_{
      net::EmbeddedTestServer::TYPE_HTTPS};
};

IN_PROC_BROWSER_TEST_F(BraveWalletPermissionContextBrowserTest,
                       GetAllowedAccounts) {
  std::vector<std::string> addresses = {
      "0xaf5Ad1E10926C0Ee4af4eDAC61DD60E853753f8A",
      "0xaf5Ad1E10926C0Ee4af4eDAC61DD60E853753f8B",
      "0xaf5Ad1E10926C0Ee4af4eDAC61DD60E853753f8C"};

  // AccountIdPtr is move-only, so build a fresh vector each time it's needed
  // rather than trying to reuse/clone one across calls.
  auto build_accounts = [&] {
    std::vector<brave_wallet::mojom::AccountIdPtr> accounts;
    for (const auto& address : addresses) {
      accounts.push_back(brave_wallet::MakeAccountId(
          brave_wallet::mojom::CoinType::ETH,
          brave_wallet::mojom::KeyringId::kDefault,
          brave_wallet::mojom::AccountKind::kDerived, address));
    }
    return accounts;
  };

  // Fail if rfh is null.
  auto allowed_accounts = BraveWalletPermissionContext::GetAllowedAccounts(
      nullptr /* rfh */, build_accounts());
  EXPECT_TRUE(allowed_accounts.empty());

  const GURL& url = https_server()->GetURL("a.com", "/empty.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  // No allowed accounts before setting permissions.
  allowed_accounts = BraveWalletPermissionContext::GetAllowedAccounts(
      web_contents()->GetPrimaryMainFrame(), build_accounts());
  EXPECT_TRUE(allowed_accounts.empty());

  // Return allowed accounts after permissions are set.
  std::vector<std::string> expected_addresses = {addresses[0], addresses[2]};
  for (const auto& address : expected_addresses) {
    auto sub_request_origin = brave_wallet::GetSubRequestOrigin(
        GetLastCommitedOrigin(),
        brave_wallet::MakeAccountId(brave_wallet::mojom::CoinType::ETH,
                                    brave_wallet::mojom::KeyringId::kDefault,
                                    brave_wallet::mojom::AccountKind::kDerived,
                                    address));
    ASSERT_TRUE(sub_request_origin);
    host_content_settings_map()->SetContentSettingDefaultScope(
        sub_request_origin->GetURL(), GetLastCommitedOrigin().GetURL(),
        ContentSettingsType::BRAVE_ETHEREUM,
        ContentSetting::CONTENT_SETTING_ALLOW);
  }
  allowed_accounts = BraveWalletPermissionContext::GetAllowedAccounts(
      web_contents()->GetPrimaryMainFrame(), build_accounts());

  std::vector<brave_wallet::mojom::AccountIdPtr> expected_allowed_accounts;
  for (const auto& address : expected_addresses) {
    expected_allowed_accounts.push_back(brave_wallet::MakeAccountId(
        brave_wallet::mojom::CoinType::ETH,
        brave_wallet::mojom::KeyringId::kDefault,
        brave_wallet::mojom::AccountKind::kDerived, address));
  }
  EXPECT_EQ(allowed_accounts, expected_allowed_accounts);

  // No allowed accounts when the permission is blocked for the origin, even
  // though the accounts were granted individually.
  host_content_settings_map()->SetContentSettingDefaultScope(
      GetLastCommitedOrigin().GetURL(), GetLastCommitedOrigin().GetURL(),
      ContentSettingsType::BRAVE_ETHEREUM,
      ContentSetting::CONTENT_SETTING_BLOCK);
  allowed_accounts = BraveWalletPermissionContext::GetAllowedAccounts(
      web_contents()->GetPrimaryMainFrame(), build_accounts());
  EXPECT_TRUE(allowed_accounts.empty());
}

IN_PROC_BROWSER_TEST_F(BraveWalletPermissionContextBrowserTest,
                       AddPermissionVisibleToGetAllowedAccounts) {
  static constexpr std::string_view kAccount =
      "0xaf5Ad1E10926C0Ee4af4eDAC61DD60E853753f8A";
  static constexpr std::string_view kOtherAccount =
      "0xaf5Ad1E10926C0Ee4af4eDAC61DD60E853753f8B";

  const GURL& url = https_server()->GetURL("a.com", "/empty.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));

  const url::Origin origin = GetLastCommitedOrigin();
  EXPECT_TRUE(BraveWalletPermissionContext::AddPermission(
      blink::PermissionType::BRAVE_ETHEREUM, browser()->GetProfile(), origin,
      std::string(kAccount)));

  std::vector<brave_wallet::mojom::AccountIdPtr> accounts;
  for (std::string_view account : {kAccount, kOtherAccount}) {
    accounts.emplace_back(brave_wallet::MakeAccountId(
        brave_wallet::mojom::CoinType::ETH,
        brave_wallet::mojom::KeyringId::kDefault,
        brave_wallet::mojom::AccountKind::kDerived, std::string(account)));
  }

  auto allowed_accounts = BraveWalletPermissionContext::GetAllowedAccounts(
      web_contents()->GetPrimaryMainFrame(), accounts);
  ASSERT_EQ(allowed_accounts.size(), 1u);
  EXPECT_EQ(allowed_accounts.at(0)->address, kAccount);
}

}  // namespace permissions
