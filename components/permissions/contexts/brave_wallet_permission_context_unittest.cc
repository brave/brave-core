/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/permissions/contexts/brave_wallet_permission_context.h"

#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "base/memory/raw_ptr.h"
#include "base/test/scoped_feature_list.h"
#include "brave/components/brave_wallet/browser/brave_wallet_service.h"
#include "brave/components/brave_wallet/browser/permission_utils.h"
#include "brave/components/brave_wallet/browser/pref_names.h"
#include "brave/components/brave_wallet/browser/test_utils.h"
#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"
#include "brave/components/brave_wallet/common/common_utils.h"
#include "brave/components/brave_wallet/common/features.h"
#include "brave/components/permissions/contexts/brave_wallet_account_permission_context.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/content_settings/core/common/content_settings.h"
#include "components/content_settings/core/common/content_settings_types.h"
#include "components/permissions/object_permission_context_base.h"
#include "components/permissions/permission_manager.h"
#include "components/permissions/permission_util.h"
#include "components/permissions/test/test_permissions_client.h"
#include "components/sync_preferences/testing_pref_service_syncable.h"
#include "content/public/test/browser_task_environment.h"
#include "content/public/test/test_browser_context.h"
#include "services/network/public/cpp/weak_wrapper_shared_url_loader_factory.h"
#include "services/network/test/test_url_loader_factory.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/blink/public/common/permissions/permission_utils.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace permissions {

namespace {

using brave_wallet::mojom::AccountIdPtr;

struct TestAccounts {
  // Two accounts of the same coin.
  AccountIdPtr account;
  AccountIdPtr other_account;
};

std::vector<TestAccounts> MakeTestAccounts() {
  using brave_wallet::MakeAccountId;
  using brave_wallet::MakeIndexBasedAccountId;
  using brave_wallet::mojom::AccountKind;
  using brave_wallet::mojom::CoinType;
  using brave_wallet::mojom::KeyringId;

  std::vector<TestAccounts> accounts;
  accounts.push_back(
      {MakeAccountId(CoinType::ETH, KeyringId::kDefault, AccountKind::kDerived,
                     "0x407637cC04893DA7FA4A7C0B58884F82d69eD448"),
       MakeAccountId(CoinType::ETH, KeyringId::kDefault, AccountKind::kDerived,
                     "0xaf5Ad1E10926C0Ee4af4eDAC61DD60E853753f8A")});
  accounts.push_back(
      {MakeAccountId(CoinType::SOL, KeyringId::kSolana, AccountKind::kDerived,
                     "BrG44HdsEhzapvs8bEqzvkq4egwevS3fRE6ze2ENo6S8"),
       MakeAccountId(CoinType::SOL, KeyringId::kSolana, AccountKind::kDerived,
                     "4Nd1m9JqEDez3tJ6aLzHgk8aG9Qr6X6Pz5jV9uZk1B2C")});
  accounts.push_back(
      {MakeIndexBasedAccountId(CoinType::ADA, KeyringId::kCardanoMainnet,
                               AccountKind::kDerived, 0),
       MakeIndexBasedAccountId(CoinType::ADA, KeyringId::kCardanoMainnet,
                               AccountKind::kDerived, 1)});
  return accounts;
}

ContentSettingsType GetContentSettingsType(const AccountIdPtr& account_id) {
  return *brave_wallet::CoinTypeToContentSettingsType(account_id->coin);
}

blink::PermissionType GetPermissionType(const AccountIdPtr& account_id) {
  return PermissionUtil::ContentSettingsTypeToPermissionType(
      GetContentSettingsType(account_id));
}

// Serves the account context a test installs, as the profile's factory does
// for the browser's permissions client.
class WalletTestPermissionsClient : public TestPermissionsClient {
 public:
  void set_account_context(ObjectPermissionContextBase* account_context) {
    account_context_ = account_context;
  }

  ObjectPermissionContextBase* GetChooserContext(
      content::BrowserContext* browser_context,
      ContentSettingsType type) override {
    return type == ContentSettingsType::BRAVE_WALLET_ACCOUNTS
               ? account_context_.get()
               : nullptr;
  }

 private:
  raw_ptr<ObjectPermissionContextBase> account_context_ = nullptr;
};

}  // namespace

class BraveWalletPermissionContextUnitTest : public testing::Test {
 public:
  BraveWalletPermissionContextUnitTest() = default;
  ~BraveWalletPermissionContextUnitTest() override = default;

  void SetUp() override {
    PermissionManager::PermissionContextMap permission_contexts;
    for (ContentSettingsType type : {ContentSettingsType::BRAVE_ETHEREUM,
                                     ContentSettingsType::BRAVE_SOLANA,
                                     ContentSettingsType::BRAVE_CARDANO}) {
      permission_contexts[type] =
          std::make_unique<BraveWalletPermissionContext>(&browser_context_,
                                                         type);
    }
    auto permission_manager = std::make_unique<PermissionManager>(
        &browser_context_, std::move(permission_contexts));
    permission_manager_ = permission_manager.get();
    browser_context_.SetPermissionControllerDelegate(
        std::move(permission_manager));
  }

  void TearDown() override {
    permission_manager_->Shutdown();
    permission_manager_ = nullptr;
    browser_context_.SetPermissionControllerDelegate(nullptr);
  }

  HostContentSettingsMap* map() {
    return client_.GetSettingsMap(&browser_context_);
  }

  content::BrowserContext* browser_context() { return &browser_context_; }
  WalletTestPermissionsClient& client() { return client_; }
  bool Matches(const GURL& url1, const GURL& url2) {
    return (url1.scheme() == url2.scheme()) && (url1.host() == url2.host()) &&
           ((url1.has_port() && url2.has_port()) ? url1.port() == url2.port()
                                                 : true);
  }

 private:
  content::BrowserTaskEnvironment browser_task_environment_;
  content::TestBrowserContext browser_context_;
  WalletTestPermissionsClient client_;
  raw_ptr<PermissionManager> permission_manager_ = nullptr;
};

TEST_F(BraveWalletPermissionContextUnitTest, AddPermission) {
  url::Origin origin = url::Origin::Create(GURL("https://www.brave.com/"));
  for (const auto& test_accounts : MakeTestAccounts()) {
    const auto& account_id = test_accounts.account;
    SCOPED_TRACE(account_id->unique_key);
    EXPECT_FALSE(permissions::BraveWalletPermissionContext::HasPermission(
        browser_context(), origin, account_id));

    EXPECT_TRUE(permissions::BraveWalletPermissionContext::AddPermission(
        browser_context(), origin, account_id));

    // Verify the permission is set
    EXPECT_TRUE(permissions::BraveWalletPermissionContext::HasPermission(
        browser_context(), origin, account_id));

    // Set blocked content setting for the url.
    map()->SetContentSettingDefaultScope(origin.GetURL(), origin.GetURL(),
                                         GetContentSettingsType(account_id),
                                         CONTENT_SETTING_BLOCK);
    EXPECT_FALSE(permissions::BraveWalletPermissionContext::HasPermission(
        browser_context(), origin, account_id));

    // Set content setting to default
    map()->SetContentSettingDefaultScope(origin.GetURL(), origin.GetURL(),
                                         GetContentSettingsType(account_id),
                                         CONTENT_SETTING_DEFAULT);
    EXPECT_TRUE(permissions::BraveWalletPermissionContext::HasPermission(
        browser_context(), origin, account_id));
  }
}

TEST_F(BraveWalletPermissionContextUnitTest, ResetPermission) {
  url::Origin origin = url::Origin::Create(GURL("https://www.brave.com/"));
  for (const auto& test_accounts : MakeTestAccounts()) {
    const auto& account_id = test_accounts.account;
    SCOPED_TRACE(account_id->unique_key);
    EXPECT_TRUE(permissions::BraveWalletPermissionContext::AddPermission(
        browser_context(), origin, account_id));

    // Adding twice is OK
    EXPECT_TRUE(permissions::BraveWalletPermissionContext::AddPermission(
        browser_context(), origin, account_id));

    // Verify the permission is set
    EXPECT_TRUE(permissions::BraveWalletPermissionContext::HasPermission(
        browser_context(), origin, account_id));

    // CONTENT_SETTING_BLOCK shouldn't affect reset.
    map()->SetContentSettingDefaultScope(origin.GetURL(), origin.GetURL(),
                                         GetContentSettingsType(account_id),
                                         CONTENT_SETTING_BLOCK);
    // Reset the permission
    ASSERT_TRUE(permissions::BraveWalletPermissionContext::ResetPermission(
        browser_context(), origin, account_id));
    map()->SetContentSettingDefaultScope(origin.GetURL(), origin.GetURL(),
                                         GetContentSettingsType(account_id),
                                         CONTENT_SETTING_DEFAULT);

    // Verify the permission is reset
    EXPECT_FALSE(permissions::BraveWalletPermissionContext::HasPermission(
        browser_context(), origin, account_id));
  }
}

TEST_F(BraveWalletPermissionContextUnitTest, ResetAllPermissions) {
  url::Origin origin = url::Origin::Create(GURL("https://www.brave.com/"));
  const auto test_accounts = MakeTestAccounts();
  for (const auto& [account_id, unused_other_account_id] : test_accounts) {
    SCOPED_TRACE(account_id->unique_key);
    EXPECT_TRUE(permissions::BraveWalletPermissionContext::AddPermission(
        browser_context(), origin, account_id));

    // Verify the permission is set
    EXPECT_TRUE(permissions::BraveWalletPermissionContext::HasPermission(
        browser_context(), origin, account_id));
  }

  // Reset all permissions
  permissions::BraveWalletPermissionContext::ResetAllPermissions(
      browser_context());

  // Verify permissions are reset
  for (const auto& [account_id, unused_other_account_id] : test_accounts) {
    SCOPED_TRACE(account_id->unique_key);
    EXPECT_FALSE(permissions::BraveWalletPermissionContext::HasPermission(
        browser_context(), origin, account_id));
  }
}

TEST_F(BraveWalletPermissionContextUnitTest, ResetPermissionsForAccount) {
  url::Origin first_origin =
      url::Origin::Create(GURL("https://www.brave.com/"));
  url::Origin second_origin =
      url::Origin::Create(GURL("https://wallet.brave.com/"));
  for (const auto& [account_id, other_account_id] : MakeTestAccounts()) {
    SCOPED_TRACE(account_id->unique_key);

    ASSERT_TRUE(BraveWalletPermissionContext::AddPermission(
        browser_context(), first_origin, account_id));
    ASSERT_TRUE(BraveWalletPermissionContext::AddPermission(
        browser_context(), second_origin, account_id));
    ASSERT_TRUE(BraveWalletPermissionContext::AddPermission(
        browser_context(), first_origin, other_account_id));

    BraveWalletPermissionContext::ResetPermissionsForAccount(browser_context(),
                                                             account_id);

    EXPECT_FALSE(BraveWalletPermissionContext::HasPermission(
        browser_context(), first_origin, account_id));
    EXPECT_FALSE(BraveWalletPermissionContext::HasPermission(
        browser_context(), second_origin, account_id));
    EXPECT_TRUE(BraveWalletPermissionContext::HasPermission(
        browser_context(), first_origin, other_account_id));

    BraveWalletPermissionContext::ResetAllPermissions(browser_context());
  }
}

TEST_F(BraveWalletPermissionContextUnitTest, GetWebSitesWithPermission) {
  url::Origin origin = url::Origin::Create(GURL("https://www.brave.com/"));
  for (const auto& [account_id, unused_other_account_id] : MakeTestAccounts()) {
    SCOPED_TRACE(account_id->unique_key);
    EXPECT_TRUE(permissions::BraveWalletPermissionContext::AddPermission(
        browser_context(), origin, account_id));

    std::vector<std::string> web_sites =
        permissions::BraveWalletPermissionContext::GetWebSitesWithPermission(
            GetPermissionType(account_id), browser_context());
    ASSERT_EQ(web_sites.size(), 1u);

    auto origin_wallet_address =
        brave_wallet::GetSubRequestOrigin(origin, account_id);
    ASSERT_TRUE(origin_wallet_address);
    // origin_wallet_address looks like that
    // "https://www.brave.com__brg44hdsehzapvs8beqzvkq4egwevs3fre6ze2eno6s8/"
    // web_sites[0] looks like that
    // "https://www.brave.com__brg44hdsehzapvs8beqzvkq4egwevs3fre6ze2eno6s8:443"
    // That's why we are going to compare scheme, host and port if it's exist
    // in both URLs
    EXPECT_TRUE(Matches(origin_wallet_address->GetURL(), GURL(web_sites[0])));
  }
}

TEST_F(BraveWalletPermissionContextUnitTest, ResetWebSitePermission) {
  url::Origin origin = url::Origin::Create(GURL("https://www.brave.com/"));
  for (const auto& [account_id, unused_other_account_id] : MakeTestAccounts()) {
    SCOPED_TRACE(account_id->unique_key);
    const blink::PermissionType permission = GetPermissionType(account_id);
    EXPECT_TRUE(permissions::BraveWalletPermissionContext::AddPermission(
        browser_context(), origin, account_id));

    std::vector<std::string> web_sites =
        permissions::BraveWalletPermissionContext::GetWebSitesWithPermission(
            permission, browser_context());
    ASSERT_EQ(web_sites.size(), 1u);

    // Not a valid URL test
    EXPECT_FALSE(
        permissions::BraveWalletPermissionContext::ResetWebSitePermission(
            permission, browser_context(), "not_valid"));

    EXPECT_TRUE(
        permissions::BraveWalletPermissionContext::ResetWebSitePermission(
            permission, browser_context(), web_sites[0]));

    web_sites =
        permissions::BraveWalletPermissionContext::GetWebSitesWithPermission(
            permission, browser_context());
    EXPECT_EQ(web_sites.size(), (uint32_t)0);
  }
}

// Flag-on tests: grants are account objects instead of per-account origins. The
// account context returns grants only for accounts the wallet's keyring knows,
// so it gets a real wallet.
class BraveWalletPermissionContextAccountObjectsUnitTest
    : public BraveWalletPermissionContextUnitTest {
 public:
  BraveWalletPermissionContextAccountObjectsUnitTest() {
    feature_list_.InitWithFeatures(
        {brave_wallet::features::kBraveWalletAccountObjectPermissions,
         // The Cardano keyring is off by default on some platforms.
         brave_wallet::features::kBraveWalletCardanoFeature},
        {});
  }

  void SetUp() override {
    BraveWalletPermissionContextUnitTest::SetUp();
    brave_wallet::RegisterLocalStatePrefs(local_state_.registry());
    brave_wallet::RegisterProfilePrefs(prefs_.registry());
    brave_wallet::RegisterProfilePrefsForMigration(prefs_.registry());
    wallet_service_ = std::make_unique<brave_wallet::BraveWalletService>(
        url_loader_factory_.GetSafeWeakWrapper(),
        brave_wallet::TestBraveWalletServiceDelegate::Create(), &prefs_,
        &local_state_);
    account_utils().CreateWallet(brave_wallet::kMnemonicDivideCruise,
                                 brave_wallet::kTestWalletPassword);
    account_context_ = std::make_unique<BraveWalletAccountPermissionContext>(
        map(), wallet_service_.get());
    client().set_account_context(account_context_.get());
  }

  void TearDown() override {
    client().set_account_context(nullptr);
    account_context_.reset();
    wallet_service_.reset();
    BraveWalletPermissionContextUnitTest::TearDown();
  }

  brave_wallet::AccountUtils account_utils() {
    return brave_wallet::AccountUtils(wallet_service_->keyring_service());
  }

  // Two accounts of each coin, which the wallet's keyring knows.
  std::vector<TestAccounts> AccountCases() {
    std::vector<TestAccounts> cases;
    cases.push_back({account_utils().EnsureEthAccount(0)->account_id.Clone(),
                     account_utils().EnsureEthAccount(1)->account_id.Clone()});
    cases.push_back({account_utils().EnsureSolAccount(0)->account_id.Clone(),
                     account_utils().EnsureSolAccount(1)->account_id.Clone()});
    cases.push_back({account_utils().EnsureAdaAccount(0)->account_id.Clone(),
                     account_utils().EnsureAdaAccount(1)->account_id.Clone()});
    return cases;
  }

 private:
  base::test::ScopedFeatureList feature_list_;
  sync_preferences::TestingPrefServiceSyncable prefs_;
  sync_preferences::TestingPrefServiceSyncable local_state_;
  network::TestURLLoaderFactory url_loader_factory_;
  std::unique_ptr<brave_wallet::BraveWalletService> wallet_service_;
  std::unique_ptr<BraveWalletAccountPermissionContext> account_context_;
};

TEST_F(BraveWalletPermissionContextAccountObjectsUnitTest,
       AddHasAndResetByAccountId) {
  url::Origin origin = url::Origin::Create(GURL("https://www.brave.com/"));
  for (const auto& [account_id, other_account_id] : AccountCases()) {
    SCOPED_TRACE(account_id->unique_key);
    EXPECT_FALSE(BraveWalletPermissionContext::HasPermission(
        browser_context(), origin, account_id));
    EXPECT_TRUE(BraveWalletPermissionContext::AddPermission(
        browser_context(), origin, account_id));
    EXPECT_TRUE(BraveWalletPermissionContext::HasPermission(
        browser_context(), origin, account_id));

    // Another account on the same site is not granted.
    EXPECT_FALSE(BraveWalletPermissionContext::HasPermission(
        browser_context(), origin, other_account_id));

    EXPECT_TRUE(BraveWalletPermissionContext::ResetPermission(
        browser_context(), origin, account_id));
    EXPECT_FALSE(BraveWalletPermissionContext::HasPermission(
        browser_context(), origin, account_id));
  }
}

TEST_F(BraveWalletPermissionContextAccountObjectsUnitTest,
       FormedWebSitesNameTheAccount) {
  url::Origin origin = url::Origin::Create(GURL("https://www.brave.com/"));
  // The cases hold move-only accounts, so keep the vector alive and refer to
  // its first element.
  const std::vector<TestAccounts> cases = AccountCases();
  const auto& [account_id, other_account_id] = cases[0];
  const blink::PermissionType permission = GetPermissionType(account_id);
  ASSERT_TRUE(BraveWalletPermissionContext::AddPermission(browser_context(),
                                                          origin, account_id));
  ASSERT_TRUE(BraveWalletPermissionContext::AddPermission(
      browser_context(), origin, other_account_id));

  // Each formed website is the site with the account's unique_key as its ref.
  std::vector<std::string> web_sites =
      BraveWalletPermissionContext::GetWebSitesWithPermission(
          permission, browser_context());
  ASSERT_EQ(web_sites.size(), 2u);
  std::set<std::string> refs;
  for (const std::string& web_site : web_sites) {
    refs.insert(std::string(GURL(web_site).ref()));
  }
  EXPECT_EQ(refs, std::set<std::string>(
                      {account_id->unique_key, other_account_id->unique_key}));

  // Resetting one formed website revokes only the account it names.
  EXPECT_TRUE(BraveWalletPermissionContext::ResetWebSitePermission(
      permission, browser_context(), web_sites[0]));
  EXPECT_EQ(BraveWalletPermissionContext::GetWebSitesWithPermission(
                permission, browser_context())
                .size(),
            1u);
}

TEST_F(BraveWalletPermissionContextAccountObjectsUnitTest,
       ResetAllPermissionsClearsGrants) {
  url::Origin origin = url::Origin::Create(GURL("https://www.brave.com/"));
  const std::vector<TestAccounts> cases = AccountCases();
  for (const auto& [account_id, unused_other_account_id] : cases) {
    SCOPED_TRACE(account_id->unique_key);
    ASSERT_TRUE(BraveWalletPermissionContext::AddPermission(
        browser_context(), origin, account_id));
  }

  BraveWalletPermissionContext::ResetAllPermissions(browser_context());

  for (const auto& [account_id, unused_other_account_id] : cases) {
    SCOPED_TRACE(account_id->unique_key);
    EXPECT_FALSE(BraveWalletPermissionContext::HasPermission(
        browser_context(), origin, account_id));
  }
}

}  // namespace permissions
