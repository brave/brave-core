/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/permissions/contexts/brave_wallet_permission_request.h"

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "base/functional/callback_helpers.h"
#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"
#include "brave/components/brave_wallet/common/common_utils.h"
#include "components/permissions/permission_prompt_decision.h"
#include "components/permissions/permission_request_data.h"
#include "components/permissions/request_type.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

using brave_wallet::MakeAccountId;
using brave_wallet::mojom::AccountIdPtr;
using brave_wallet::mojom::AccountKind;
using brave_wallet::mojom::CoinType;
using brave_wallet::mojom::KeyringId;

namespace permissions {

namespace {

AccountIdPtr EthAccount(const char* address,
                        AccountKind kind = AccountKind::kDerived) {
  return MakeAccountId(CoinType::ETH, KeyringId::kDefault, kind, address);
}

AccountIdPtr SolAccount(const char* address) {
  return MakeAccountId(CoinType::SOL, KeyringId::kSolana, AccountKind::kDerived,
                       address);
}

std::unique_ptr<BraveWalletPermissionRequest> MakeRequest(
    const GURL& origin,
    std::vector<AccountIdPtr> account_ids) {
  return std::make_unique<BraveWalletPermissionRequest>(
      std::make_unique<PermissionRequestData>(RequestType::kBraveWalletAccount,
                                              /*user_gesture=*/true, origin,
                                              origin),
      std::move(account_ids),
      base::DoNothingAs<void(const PermissionPromptDecision&,
                             const PermissionRequestData&)>());
}

TEST(BraveWalletPermissionRequestTest, KeepsAllAskedAccounts) {
  std::vector<AccountIdPtr> accounts;
  accounts.push_back(EthAccount("0xaaa"));
  accounts.push_back(EthAccount("0xbbb"));
  const std::string key_a = accounts[0]->unique_key;
  const std::string key_b = accounts[1]->unique_key;
  auto request = MakeRequest(GURL("https://a.test/"), std::move(accounts));

  ASSERT_EQ(request->account_ids().size(), 2u);
  EXPECT_EQ(request->account_ids()[0]->unique_key, key_a);
  EXPECT_EQ(request->account_ids()[1]->address, "0xbbb");
  EXPECT_EQ(request->account_ids()[1]->unique_key, key_b);
}

TEST(BraveWalletPermissionRequestTest, SelectionDefaultsToAllAskedAccounts) {
  // Acceptance that does not set a selection, such as auto-approval, accepts
  // every account the request asks about.
  std::vector<AccountIdPtr> accounts;
  accounts.push_back(EthAccount("0xaaa"));
  accounts.push_back(EthAccount("0xbbb"));
  auto request = MakeRequest(GURL("https://a.test/"), std::move(accounts));
  ASSERT_EQ(request->selected_account_ids().size(), 2u);
  EXPECT_EQ(request->selected_account_ids()[0]->address, "0xaaa");
  EXPECT_EQ(request->selected_account_ids()[1]->address, "0xbbb");
}

TEST(BraveWalletPermissionRequestTest, ExplicitSelectionReplacesTheDefault) {
  std::vector<AccountIdPtr> accounts;
  accounts.push_back(EthAccount("0xaaa"));
  accounts.push_back(EthAccount("0xbbb"));
  auto request = MakeRequest(GURL("https://a.test/"), std::move(accounts));

  std::vector<AccountIdPtr> selected;
  selected.push_back(EthAccount("0xbbb"));
  request->SetSelectedAccountIds(std::move(selected));
  ASSERT_EQ(request->selected_account_ids().size(), 1u);
  EXPECT_EQ(request->selected_account_ids()[0]->address, "0xbbb");
  // The asked accounts are unchanged by the selection.
  EXPECT_EQ(request->account_ids().size(), 2u);

  // An explicit empty selection stays empty. It is not the default.
  request->SetSelectedAccountIds({});
  EXPECT_TRUE(request->selected_account_ids().empty());
}

TEST(BraveWalletPermissionRequestTest, RequestsAreNeverDuplicates) {
  // Each request keeps its own selection, so an identical request is not
  // coalesced into this one.
  const GURL site("https://a.test/");
  std::vector<AccountIdPtr> accounts;
  accounts.push_back(EthAccount("0xaaa"));
  auto request = MakeRequest(site, std::move(accounts));

  std::vector<AccountIdPtr> same_accounts;
  same_accounts.push_back(EthAccount("0xaaa"));
  auto other = MakeRequest(site, std::move(same_accounts));
  EXPECT_FALSE(request->IsDuplicateOf(other.get()));
}

TEST(BraveWalletPermissionRequestTest, CoinIsTheCoinOfTheAskedAccounts) {
  std::vector<AccountIdPtr> eth_accounts;
  eth_accounts.push_back(EthAccount("0xaaa"));
  eth_accounts.push_back(EthAccount("0xbbb"));
  EXPECT_EQ(
      MakeRequest(GURL("https://a.test/"), std::move(eth_accounts))->coin(),
      CoinType::ETH);

  std::vector<AccountIdPtr> sol_accounts;
  sol_accounts.push_back(
      SolAccount("BrG44HdsEhzapvs8bEqzvkq4egwevS3fRE6ze2ENo6S8"));
  EXPECT_EQ(
      MakeRequest(GURL("https://a.test/"), std::move(sol_accounts))->coin(),
      CoinType::SOL);
}

}  // namespace

}  // namespace permissions
