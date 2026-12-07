/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_wallet/browser/permission_utils.h"

#include <optional>
#include <string>
#include <vector>

#include "base/strings/string_util.h"
#include "base/time/time.h"
#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"
#include "brave/components/brave_wallet/common/common_utils.h"
#include "brave/components/permissions/permission_lifetime_utils.h"
#include "components/content_settings/core/common/content_settings_types.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace brave_wallet {

TEST(PermissionUtilsUnitTest, ParseRequestingOriginFromSubRequest) {
  struct {
    ContentSettingsType type;
    const char* invalid_origin;
    const char* invalid_origin_with_path;
    const char* valid_origin;
    const char* valid_origin_with_port;
    const char* account;
  } cases[] = {
      {ContentSettingsType::BRAVE_ETHEREUM, "https://test.com0x123",
       "https://test.com0x123/path",
       "https://test.com0xaf5Ad1E10926C0Ee4af4eDAC61DD60E853753f8A",
       "https://test.com0xaf5Ad1E10926C0Ee4af4eDAC61DD60E853753f8A:123",
       "0xaf5Ad1E10926C0Ee4af4eDAC61DD60E853753f8A"},
      {ContentSettingsType::BRAVE_SOLANA,
       "https://test.com--BrG44HdsEhzapvs8bEqzvkq4egwevS3fRE6ze2ENo6S8",
       "https://test.com--BrG44HdsEhzapvs8bEqzvkq4egwevS3fRE6ze2ENo6S8/path",
       "https://test.com__BrG44HdsEhzapvs8bEqzvkq4egwevS3fRE6ze2ENo6S8",
       "https://test.com__BrG44HdsEhzapvs8bEqzvkq4egwevS3fRE6ze2ENo6S8:123",
       "BrG44HdsEhzapvs8bEqzvkq4egwevS3fRE6ze2ENo6S8"},
      {ContentSettingsType::BRAVE_CARDANO,
       "https://"
       "test.com--"
       "1815_0_0_0",
       "https://"
       "test.com--"
       "1815_0_0_0/path",
       "https://"
       "test.com__"
       "1815_0_0_0",
       "https://"
       "test.com__"
       "1815_0_0_0:123",
       "1815_0_0_0"},
      {ContentSettingsType::BRAVE_POLKADOT, "https://test.com--354_0_0_0",
       "https://test.com--354_0_0_0/path", "https://test.com__354_0_0_0",
       "https://test.com__354_0_0_0:123", "354_0_0_0"}};

  url::Origin requesting_origin;
  std::string account;
  for (auto& test_case : cases) {
    SCOPED_TRACE(testing::Message() << test_case.account);

    // Invalid requesting_origin format:
    EXPECT_FALSE(ParseRequestingOriginFromSubRequest(
        test_case.type, url::Origin::Create(GURL(test_case.invalid_origin)),
        nullptr, nullptr));
    EXPECT_FALSE(ParseRequestingOriginFromSubRequest(
        test_case.type,
        url::Origin::Create(GURL(test_case.invalid_origin_with_path)), nullptr,
        nullptr));
    EXPECT_FALSE(ParseRequestingOriginFromSubRequest(
        test_case.type, url::Origin(), nullptr, nullptr));
    // invalid type
    EXPECT_FALSE(ParseRequestingOriginFromSubRequest(
        ContentSettingsType::GEOLOCATION,
        url::Origin::Create(GURL(test_case.valid_origin)), nullptr, nullptr));
    EXPECT_TRUE(ParseRequestingOriginFromSubRequest(
        test_case.type, url::Origin::Create(GURL(test_case.valid_origin)),
        &requesting_origin, &account));
    EXPECT_EQ(requesting_origin.GetURL(), GURL("https://test.com"));
    EXPECT_TRUE(base::EqualsCaseInsensitiveASCII(account, test_case.account));

    EXPECT_TRUE(ParseRequestingOriginFromSubRequest(
        test_case.type,
        url::Origin::Create(GURL(test_case.valid_origin_with_port)),
        &requesting_origin, &account));
    EXPECT_EQ(requesting_origin.GetURL(), GURL("https://test.com:123"));
    EXPECT_TRUE(base::EqualsCaseInsensitiveASCII(account, test_case.account));
  }

  // separator in domain would still work
  EXPECT_TRUE(ParseRequestingOriginFromSubRequest(
      ContentSettingsType::BRAVE_SOLANA,
      url::Origin::Create(GURL(
          "https://test__.com__BrG44HdsEhzapvs8bEqzvkq4egwevS3fRE6ze2ENo6S8")),
      &requesting_origin, &account));
  EXPECT_EQ(requesting_origin.GetURL(), GURL("https://test__.com"));
  EXPECT_TRUE(base::EqualsCaseInsensitiveASCII(
      account, "BrG44HdsEhzapvs8bEqzvkq4egwevS3fRE6ze2ENo6S8"));
  EXPECT_TRUE(ParseRequestingOriginFromSubRequest(
      ContentSettingsType::BRAVE_SOLANA,
      url::Origin::Create(
          GURL("https://"
               "test__.com__BrG44HdsEhzapvs8bEqzvkq4egwevS3fRE6ze2ENo6S8:123")),
      &requesting_origin, &account));
  EXPECT_EQ(requesting_origin.GetURL(), GURL("https://test__.com:123"));
  EXPECT_TRUE(base::EqualsCaseInsensitiveASCII(
      account, "BrG44HdsEhzapvs8bEqzvkq4egwevS3fRE6ze2ENo6S8"));
}

TEST(PermissionUtilsUnitTest, GetSubRequestOrigin) {
  url::Origin old_origin = url::Origin::Create(GURL("https://test.com"));
  url::Origin old_origin_with_port =
      url::Origin::Create(GURL("https://test.com:123"));

  struct {
    mojom::AccountIdPtr account_id;
    const char* expected_new_origin;
    const char* expected_new_origin_with_port;
  } cases[] = {
      {MakeAccountId(mojom::CoinType::ETH, mojom::KeyringId::kDefault,
                     mojom::AccountKind::kDerived,
                     "0xaf5Ad1E10926C0Ee4af4eDAC61DD60E853753f8B"),
       "https://test.com0xaf5Ad1E10926C0Ee4af4eDAC61DD60E853753f8B",
       "https://test.com0xaf5Ad1E10926C0Ee4af4eDAC61DD60E853753f8B:123"},
      {MakeAccountId(mojom::CoinType::SOL, mojom::KeyringId::kSolana,
                     mojom::AccountKind::kDerived,
                     "BrG44HdsEhzapvs8bEqzvkq4egwevS3fRE6ze2ENo6S8"),
       "https://test.com__BrG44HdsEhzapvs8bEqzvkq4egwevS3fRE6ze2ENo6S8",
       "https://"
       "test.com__BrG44HdsEhzapvs8bEqzvkq4egwevS3fRE6ze2ENo6S8:123"},
      // Cardano and Polkadot accounts are identified by their unique key.
      {MakeIndexBasedAccountId(mojom::CoinType::ADA,
                               mojom::KeyringId::kCardanoMainnet,
                               mojom::AccountKind::kDerived, 0),
       "https://test.com__1815_12_0_0", "https://test.com__1815_12_0_0:123"},
      {MakeIndexBasedAccountId(mojom::CoinType::DOT,
                               mojom::KeyringId::kPolkadotMainnet,
                               mojom::AccountKind::kDerived, 0),
       "https://test.com__354_14_0_0", "https://test.com__354_14_0_0:123"}};
  for (auto& test_case : cases) {
    SCOPED_TRACE(testing::Message() << test_case.account_id->unique_key);

    // Opaque origin.
    EXPECT_FALSE(GetSubRequestOrigin(url::Origin(), test_case.account_id));

    EXPECT_EQ(GetSubRequestOrigin(old_origin, test_case.account_id),
              url::Origin::Create(GURL(test_case.expected_new_origin)));
    EXPECT_EQ(
        GetSubRequestOrigin(old_origin_with_port, test_case.account_id),
        url::Origin::Create(GURL(test_case.expected_new_origin_with_port)));
  }

  // Coin without a dApp permission.
  EXPECT_FALSE(GetSubRequestOrigin(
      old_origin, MakeIndexBasedAccountId(mojom::CoinType::BTC,
                                          mojom::KeyringId::kBitcoin84,
                                          mojom::AccountKind::kDerived, 0)));

  // Empty permission identifier.
  EXPECT_FALSE(GetSubRequestOrigin(
      old_origin,
      MakeAccountId(mojom::CoinType::ETH, mojom::KeyringId::kDefault,
                    mojom::AccountKind::kDerived, "")));
}

TEST(PermissionUtilsUnitTest, GetConnectWithSiteWebUIURL) {
  GURL base_url("chrome://wallet-panel.top-chrome/");
  url::Origin origin = url::Origin::Create(GURL("https://a.test.com:123"));
  struct {
    std::vector<std::string> addrs;
    const char* expected_out_url;
  } cases[] = {
      {{"0xaf5Ad1E10926C0Ee4af4eDAC61DD60E853753f8A",
        "0xaf5Ad1E10926C0Ee4af4eDAC61DD60E853753f8B"},
       "chrome://wallet-panel.top-chrome/"
       "?addr=0xaf5Ad1E10926C0Ee4af4eDAC61DD60E853753f8A&addr="
       "0xaf5Ad1E10926C0Ee4af4eDAC61DD60E853753f8B&origin-spec=https://"
       "a.test.com:123&etld-plus-one=test.com#connectWithSite"},
      {{"BrG44HdsEhzapvs8bEqzvkq4egwevS3fRE6ze2ENo6S8",
        "JDqrvDz8d8tFCADashbUKQDKfJZFobNy13ugN65t1wvV"},
       "chrome://wallet-panel.top-chrome/"
       "?addr=BrG44HdsEhzapvs8bEqzvkq4egwevS3fRE6ze2ENo6S8&addr="
       "JDqrvDz8d8tFCADashbUKQDKfJZFobNy13ugN65t1wvV&origin-spec=https://"
       "a.test.com:123&etld-plus-one=test.com#connectWithSite"},
      {{"1815_0_0_0", "1815_0_0_1"},
       "chrome://wallet-panel.top-chrome/"
       "?addr=1815_0_0_0&addr="
       "1815_0_0_1&origin-spec=https://"
       "a.test.com:123&etld-plus-one=test.com#connectWithSite"}};

  for (auto& test_case : cases) {
    SCOPED_TRACE(testing::Message() << test_case.addrs[0]);

    GURL url_out =
        GetConnectWithSiteWebUIURL(base_url, test_case.addrs, origin);
    EXPECT_EQ(url_out.spec(), test_case.expected_out_url);
  }
}

TEST(PermissionUtilsUnitTest, SyncingWithCreatePermissionLifetimeOptions) {
  const auto options = permissions::CreatePermissionLifetimeOptions();
  ASSERT_EQ(
      options.size(),
      static_cast<size_t>(mojom::PermissionLifetimeOption::kMaxValue) + 1);
  ASSERT_EQ(mojom::PermissionLifetimeOption::kPageClosed,
            mojom::PermissionLifetimeOption::kMinValue);
  ASSERT_EQ(mojom::PermissionLifetimeOption::kForever,
            mojom::PermissionLifetimeOption::kMaxValue);

  for (size_t i = 0; i < options.size(); ++i) {
    EXPECT_TRUE(mojom::IsKnownEnumValue(
        static_cast<mojom::PermissionLifetimeOption>(i)));
  }
  EXPECT_EQ(
      options[static_cast<size_t>(mojom::PermissionLifetimeOption::kPageClosed)]
          .lifetime,
      base::TimeDelta());
  EXPECT_EQ(
      options[static_cast<size_t>(mojom::PermissionLifetimeOption::k24Hours)]
          .lifetime,
      base::Hours(24));
  EXPECT_EQ(
      options[static_cast<size_t>(mojom::PermissionLifetimeOption::k7Days)]
          .lifetime,
      base::Days(7));
  EXPECT_EQ(
      options[static_cast<size_t>(mojom::PermissionLifetimeOption::kForever)]
          .lifetime,
      std::nullopt);
}

TEST(PermissionUtilsUnitTest, CoinTypeToContentSettingsType) {
  auto type = CoinTypeToContentSettingsType(mojom::CoinType::ETH);
  ASSERT_TRUE(type);
  EXPECT_EQ(*type, ContentSettingsType::BRAVE_ETHEREUM);
  type = CoinTypeToContentSettingsType(mojom::CoinType::SOL);
  ASSERT_TRUE(type);
  EXPECT_EQ(*type, ContentSettingsType::BRAVE_SOLANA);
  type = CoinTypeToContentSettingsType(mojom::CoinType::ADA);
  ASSERT_TRUE(type);
  EXPECT_EQ(*type, ContentSettingsType::BRAVE_CARDANO);
  type = CoinTypeToContentSettingsType(mojom::CoinType::DOT);
  ASSERT_TRUE(type);
  EXPECT_EQ(*type, ContentSettingsType::BRAVE_POLKADOT);
  EXPECT_FALSE(CoinTypeToContentSettingsType(mojom::CoinType::FIL));
  EXPECT_FALSE(CoinTypeToContentSettingsType(mojom::CoinType::BTC));
}

}  // namespace brave_wallet
