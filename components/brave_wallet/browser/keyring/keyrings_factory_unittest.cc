/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_wallet/browser/keyring/keyrings_factory.h"

#include <memory>
#include <optional>
#include <vector>

#include "base/test/scoped_feature_list.h"
#include "base/test/task_environment.h"
#include "base/test/test_future.h"
#include "brave/components/brave_wallet/browser/bip39.h"
#include "brave/components/brave_wallet/browser/test_utils.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_keyring.h"
#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"
#include "brave/components/brave_wallet/common/common_utils.h"
#include "brave/components/brave_wallet/common/features.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace brave_wallet {

namespace {

std::optional<KeyringSeed> MakeTestSeed() {
  KeyringSeed seed;
  auto mnemonic_seed = bip39::MnemonicToSeed(kMnemonicAbandonAbandon);
  if (!mnemonic_seed) {
    return std::nullopt;
  }
  seed.seed = std::move(*mnemonic_seed);
  seed.eth_seed = seed.seed;

  auto entropy = bip39::MnemonicToEntropy(kMnemonicAbandonAbandon);
  if (!entropy) {
    return std::nullopt;
  }
  seed.entropy = std::move(*entropy);

  auto polkadot_seed =
      bip39::MnemonicToEntropyToSeed(kMnemonicAbandonAbandon, "");
  if (!polkadot_seed) {
    return std::nullopt;
  }
  seed.polkadot_seed = *polkadot_seed;
  return seed;
}

}  // namespace

class KeyringsFactoryUnitTest : public testing::Test {
 public:
  KeyringsFactoryUnitTest() = default;
  ~KeyringsFactoryUnitTest() override = default;

 protected:
  base::test::TaskEnvironment task_environment_;
};

TEST_F(KeyringsFactoryUnitTest, CreateEnabledKeyrings) {
  auto seed = MakeTestSeed();
  ASSERT_TRUE(seed);

  KeyringsFactory factory;
  base::test::TestFuture<std::unique_ptr<KeyringsBundle>> future;
  ASSERT_TRUE(
      factory.Create(*seed, GetEnabledKeyrings(), future.GetCallback()));
  auto bundle = future.Take();
  ASSERT_TRUE(bundle);
  EXPECT_FALSE(factory.IsCreating());

  EXPECT_TRUE(bundle->ethereum_keyring);
  EXPECT_TRUE(bundle->solana_keyring);
  EXPECT_TRUE(bundle->filecoin_mainnet_keyring);
  EXPECT_TRUE(bundle->filecoin_testnet_keyring);
  EXPECT_EQ(static_cast<bool>(bundle->bitcoin_hd_mainnet_keyring),
            IsBitcoinEnabled());
  EXPECT_EQ(static_cast<bool>(bundle->zcash_hd_mainnet_keyring),
            IsZCashEnabled());
  EXPECT_EQ(static_cast<bool>(bundle->cardano_hd_mainnet_keyring),
            IsCardanoEnabled());
  EXPECT_EQ(static_cast<bool>(bundle->polkadot_mainnet_keyring),
            IsPolkadotEnabled());
}

TEST_F(KeyringsFactoryUnitTest, MergesSyncAndAsyncKeyrings) {
  base::test::ScopedFeatureList feature_list{
      features::kBraveWalletZCashFeature};

  auto seed = MakeTestSeed();
  ASSERT_TRUE(seed);

  KeyringsFactory factory;
  base::test::TestFuture<std::unique_ptr<KeyringsBundle>> future;
  ASSERT_TRUE(factory.Create(
      *seed,
      {mojom::KeyringId::kDefault, mojom::KeyringId::kZCashMainnet,
       mojom::KeyringId::kZCashTestnet},
      future.GetCallback()));
  EXPECT_TRUE(factory.IsCreating());
  EXPECT_FALSE(future.IsReady());

  auto bundle = future.Take();
  ASSERT_TRUE(bundle);
  EXPECT_TRUE(bundle->ethereum_keyring);
  ASSERT_TRUE(bundle->zcash_hd_mainnet_keyring);
  ASSERT_TRUE(bundle->zcash_hd_testnet_keyring);
  EXPECT_EQ(bundle->zcash_hd_mainnet_keyring->keyring_id(),
            mojom::KeyringId::kZCashMainnet);
  EXPECT_EQ(bundle->zcash_hd_testnet_keyring->keyring_id(),
            mojom::KeyringId::kZCashTestnet);
  EXPECT_TRUE(
      bundle->zcash_hd_mainnet_keyring->GetPubkey(mojom::ZCashKeyId(0, 0, 0)));
}

TEST_F(KeyringsFactoryUnitTest, AsyncFailureReturnsNullBundle) {
  base::test::ScopedFeatureList feature_list{
      features::kBraveWalletZCashFeature};

  KeyringsFactory factory;
  base::test::TestFuture<std::unique_ptr<KeyringsBundle>> future;
  // An empty seed cannot produce ZCash HD roots.
  ASSERT_TRUE(factory.Create(
      KeyringSeed(),
      {mojom::KeyringId::kDefault, mojom::KeyringId::kZCashMainnet},
      future.GetCallback()));

  EXPECT_FALSE(future.Take());
  EXPECT_FALSE(factory.IsCreating());
}

}  // namespace brave_wallet
