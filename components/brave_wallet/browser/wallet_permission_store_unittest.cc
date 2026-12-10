/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_wallet/browser/wallet_permission_store.h"

#include <string>
#include <vector>

#include "base/test/task_environment.h"
#include "brave/components/brave_wallet/browser/permission_utils.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/content_settings/core/common/content_settings.h"
#include "components/sync_preferences/testing_pref_service_syncable.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace brave_wallet {

namespace {

constexpr char kEthAccount[] = "0xaf5Ad1E10926C0Ee4af4eDAC61DD60E853753f8A";
constexpr char kSolAccount[] = "BrG44HdsEhzapvs8bEqzvkq4egwevS3fRE6ze2ENo6S8";
constexpr char kCardanoAccount[] = "1815_0_0_0";
constexpr char kPolkadotAccount[] = "354_0_0_0";

struct TypeCase {
  ContentSettingsType type;
  const char* account;
};

constexpr TypeCase kTypeCases[] = {
    {ContentSettingsType::BRAVE_ETHEREUM, kEthAccount},
    {ContentSettingsType::BRAVE_SOLANA, kSolAccount},
    {ContentSettingsType::BRAVE_CARDANO, kCardanoAccount},
    {ContentSettingsType::BRAVE_POLKADOT, kPolkadotAccount},
};

}  // namespace

class WalletPermissionStoreTest : public testing::Test {
 public:
  void SetUp() override {
    HostContentSettingsMap::RegisterProfilePrefs(prefs_.registry());
    map_ = new HostContentSettingsMap(&prefs_, /*is_off_the_record=*/false,
                                      /*store_last_modified=*/false,
                                      /*restore_session=*/false,
                                      /*should_record_metrics=*/false);
  }

  void TearDown() override { map_->ShutdownOnUIThread(); }

  HostContentSettingsMap* map() { return map_.get(); }

  void BlockOrigin(ContentSettingsType type, const url::Origin& origin) {
    map_->SetContentSettingDefaultScope(origin.GetURL(), origin.GetURL(), type,
                                        CONTENT_SETTING_BLOCK);
  }

  const url::Origin kOrigin = url::Origin::Create(GURL("https://test.com"));
  const url::Origin kOtherOrigin =
      url::Origin::Create(GURL("https://other.com"));

 private:
  base::test::TaskEnvironment task_environment_;
  sync_preferences::TestingPrefServiceSyncable prefs_;
  scoped_refptr<HostContentSettingsMap> map_;
};

TEST_F(WalletPermissionStoreTest, AddHasReset) {
  for (const auto& test_case : kTypeCases) {
    SCOPED_TRACE(test_case.account);

    EXPECT_FALSE(
        HasWalletPermission(map(), test_case.type, kOrigin, test_case.account));

    EXPECT_TRUE(
        AddWalletPermission(map(), test_case.type, kOrigin, test_case.account));
    EXPECT_TRUE(
        HasWalletPermission(map(), test_case.type, kOrigin, test_case.account));

    // Adding again is idempotent.
    EXPECT_TRUE(
        AddWalletPermission(map(), test_case.type, kOrigin, test_case.account));
    EXPECT_TRUE(
        HasWalletPermission(map(), test_case.type, kOrigin, test_case.account));

    EXPECT_TRUE(ResetWalletPermission(map(), test_case.type, kOrigin,
                                      test_case.account));
    EXPECT_FALSE(
        HasWalletPermission(map(), test_case.type, kOrigin, test_case.account));
  }
}

// A grant is scoped to the origin that requested it.
TEST_F(WalletPermissionStoreTest, GrantIsPerOrigin) {
  const auto type = ContentSettingsType::BRAVE_ETHEREUM;
  ASSERT_TRUE(AddWalletPermission(map(), type, kOrigin, kEthAccount));

  EXPECT_TRUE(HasWalletPermission(map(), type, kOrigin, kEthAccount));
  EXPECT_FALSE(HasWalletPermission(map(), type, kOtherOrigin, kEthAccount));
}

// A grant for one coin does not leak into another.
TEST_F(WalletPermissionStoreTest, GrantIsPerType) {
  ASSERT_TRUE(AddWalletPermission(map(), ContentSettingsType::BRAVE_ETHEREUM,
                                  kOrigin, kEthAccount));

  EXPECT_FALSE(HasWalletPermission(map(), ContentSettingsType::BRAVE_SOLANA,
                                   kOrigin, kSolAccount));
}

TEST_F(WalletPermissionStoreTest, RejectsUnencodableRequests) {
  const auto type = ContentSettingsType::BRAVE_ETHEREUM;

  // Opaque origin has no sub-request origin.
  EXPECT_FALSE(AddWalletPermission(map(), type, url::Origin(), kEthAccount));
  EXPECT_FALSE(HasWalletPermission(map(), type, url::Origin(), kEthAccount));
  EXPECT_FALSE(ResetWalletPermission(map(), type, url::Origin(), kEthAccount));

  // Empty account has no sub-request origin.
  EXPECT_FALSE(AddWalletPermission(map(), type, kOrigin, ""));

  // Not a wallet permission type.
  EXPECT_FALSE(AddWalletPermission(map(), ContentSettingsType::GEOLOCATION,
                                   kOrigin, kEthAccount));
}

TEST_F(WalletPermissionStoreTest, GetAllowedWalletAccounts) {
  const auto type = ContentSettingsType::BRAVE_ETHEREUM;
  constexpr char kOtherEthAccount[] =
      "0x407637cC04893DA7FA4A7C0B58884F82d69eD448";
  const std::vector<std::string> addresses = {kEthAccount, kOtherEthAccount};

  EXPECT_TRUE(
      GetAllowedWalletAccounts(map(), type, kOrigin, addresses).empty());

  ASSERT_TRUE(AddWalletPermission(map(), type, kOrigin, kEthAccount));

  // Only granted addresses are returned, and with the caller's own casing
  // rather than the lowercased stored key.
  EXPECT_EQ(GetAllowedWalletAccounts(map(), type, kOrigin, addresses),
            std::vector<std::string>({kEthAccount}));

  // Grants of other origins and other types are not visible.
  EXPECT_TRUE(
      GetAllowedWalletAccounts(map(), type, kOtherOrigin, addresses).empty());
  EXPECT_TRUE(GetAllowedWalletAccounts(map(), ContentSettingsType::BRAVE_SOLANA,
                                       kOrigin, addresses)
                  .empty());

  // A blocked origin hides every grant.
  BlockOrigin(type, kOrigin);
  EXPECT_TRUE(
      GetAllowedWalletAccounts(map(), type, kOrigin, addresses).empty());
}

TEST_F(WalletPermissionStoreTest, BlockedOriginDeniesAllAccounts) {
  const auto type = ContentSettingsType::BRAVE_ETHEREUM;
  ASSERT_TRUE(AddWalletPermission(map(), type, kOrigin, kEthAccount));
  ASSERT_FALSE(IsWalletPermissionDenied(map(), type, kOrigin));

  BlockOrigin(type, kOrigin);

  EXPECT_TRUE(IsWalletPermissionDenied(map(), type, kOrigin));
  EXPECT_FALSE(HasWalletPermission(map(), type, kOrigin, kEthAccount));
  EXPECT_FALSE(IsWalletPermissionDenied(map(), type, kOtherOrigin));
}

TEST_F(WalletPermissionStoreTest, GetWebSitesWithWalletPermission) {
  const auto type = ContentSettingsType::BRAVE_ETHEREUM;
  EXPECT_TRUE(GetWebSitesWithWalletPermission(map(), type).empty());

  ASSERT_TRUE(AddWalletPermission(map(), type, kOrigin, kEthAccount));

  auto websites = GetWebSitesWithWalletPermission(map(), type);
  ASSERT_EQ(websites.size(), 1u);

  // The entry is the encoded sub-request origin, and is a valid URL so that it
  // can be passed back to ResetWebSiteWalletPermission.
  const auto sub_origin = GetSubRequestOrigin(type, kOrigin, kEthAccount);
  ASSERT_TRUE(sub_origin);
  EXPECT_EQ(GURL(websites[0]).host(), sub_origin->host());

  // BLOCK rules are not reported as grants.
  BlockOrigin(type, kOtherOrigin);
  EXPECT_EQ(GetWebSitesWithWalletPermission(map(), type).size(), 1u);
}

TEST_F(WalletPermissionStoreTest, ResetWebSiteWalletPermission) {
  const auto type = ContentSettingsType::BRAVE_ETHEREUM;
  ASSERT_TRUE(AddWalletPermission(map(), type, kOrigin, kEthAccount));
  ASSERT_TRUE(AddWalletPermission(map(), type, kOtherOrigin, kEthAccount));

  auto websites = GetWebSitesWithWalletPermission(map(), type);
  ASSERT_EQ(websites.size(), 2u);

  for (const auto& website : websites) {
    EXPECT_TRUE(ResetWebSiteWalletPermission(map(), type, website));
  }

  EXPECT_TRUE(GetWebSitesWithWalletPermission(map(), type).empty());
  EXPECT_FALSE(HasWalletPermission(map(), type, kOrigin, kEthAccount));
  EXPECT_FALSE(HasWalletPermission(map(), type, kOtherOrigin, kEthAccount));

  EXPECT_FALSE(ResetWebSiteWalletPermission(map(), type, "not a url"));
}

TEST_F(WalletPermissionStoreTest, ResetWalletPermissionsForAccount) {
  const auto type = ContentSettingsType::BRAVE_ETHEREUM;
  constexpr char kOtherEthAccount[] =
      "0x407637cC04893DA7FA4A7C0B58884F82d69eD448";

  ASSERT_TRUE(AddWalletPermission(map(), type, kOrigin, kEthAccount));
  ASSERT_TRUE(AddWalletPermission(map(), type, kOtherOrigin, kEthAccount));
  ASSERT_TRUE(AddWalletPermission(map(), type, kOrigin, kOtherEthAccount));

  ResetWalletPermissionsForAccount(map(), type, kEthAccount);

  // Cleared for every origin, but only for that account.
  EXPECT_FALSE(HasWalletPermission(map(), type, kOrigin, kEthAccount));
  EXPECT_FALSE(HasWalletPermission(map(), type, kOtherOrigin, kEthAccount));
  EXPECT_TRUE(HasWalletPermission(map(), type, kOrigin, kOtherEthAccount));
}

// Addresses are compared case-insensitively, so a checksummed address clears
// a grant stored in a different case.
TEST_F(WalletPermissionStoreTest, ResetWalletPermissionsForAccountIgnoresCase) {
  const auto type = ContentSettingsType::BRAVE_ETHEREUM;
  ASSERT_TRUE(AddWalletPermission(map(), type, kOrigin, kEthAccount));

  ResetWalletPermissionsForAccount(
      map(), type, "0xaf5ad1e10926c0ee4af4edac61dd60e853753f8a");

  EXPECT_FALSE(HasWalletPermission(map(), type, kOrigin, kEthAccount));
}

TEST_F(WalletPermissionStoreTest, ResetWalletPermissionsForAccountEmpty) {
  const auto type = ContentSettingsType::BRAVE_ETHEREUM;
  ASSERT_TRUE(AddWalletPermission(map(), type, kOrigin, kEthAccount));

  ResetWalletPermissionsForAccount(map(), type, "");

  EXPECT_TRUE(HasWalletPermission(map(), type, kOrigin, kEthAccount));
}

TEST_F(WalletPermissionStoreTest, ResetAllWalletPermissions) {
  for (const auto& test_case : kTypeCases) {
    ASSERT_TRUE(
        AddWalletPermission(map(), test_case.type, kOrigin, test_case.account));
  }

  ResetAllWalletPermissions(map());

  for (const auto& test_case : kTypeCases) {
    SCOPED_TRACE(test_case.account);
    EXPECT_FALSE(
        HasWalletPermission(map(), test_case.type, kOrigin, test_case.account));
    EXPECT_TRUE(GetWebSitesWithWalletPermission(map(), test_case.type).empty());
  }
}

// Every type the store clears in ResetAllWalletPermissions must be one it can
// actually encode a grant for.
TEST_F(WalletPermissionStoreTest, GetWalletPermissionTypes) {
  EXPECT_EQ(GetWalletPermissionTypes().size(), std::size(kTypeCases));
  for (auto type : GetWalletPermissionTypes()) {
    EXPECT_TRUE(GetSubRequestOrigin(type, kOrigin, kEthAccount));
  }
}

}  // namespace brave_wallet
