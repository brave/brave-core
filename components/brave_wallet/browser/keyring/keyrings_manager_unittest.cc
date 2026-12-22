/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_wallet/browser/keyring/keyrings_manager.h"

#include <optional>
#include <utility>

#include "base/functional/bind.h"
#include "base/location.h"
#include "base/task/sequenced_task_runner.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/task_environment.h"
#include "base/test/test_future.h"
#include "brave/components/brave_wallet/browser/bip39.h"
#include "brave/components/brave_wallet/browser/test_utils.h"
#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"
#include "brave/components/brave_wallet/common/features.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace brave_wallet {

namespace {

// Enough for Ethereum and ZCash keyrings.
std::optional<KeyringSeed> MakeTestSeed() {
  auto mnemonic_seed = bip39::MnemonicToSeed(kMnemonicAbandonAbandon);
  if (!mnemonic_seed) {
    return std::nullopt;
  }
  KeyringSeed seed;
  seed.seed = std::move(*mnemonic_seed);
  seed.eth_seed = seed.seed;
  return seed;
}

}  // namespace

class KeyringsManagerUnitTest : public testing::Test {
 public:
  KeyringsManagerUnitTest() = default;
  ~KeyringsManagerUnitTest() override = default;

 protected:
  base::test::ScopedFeatureList feature_list_{
      features::kBraveWalletZCashFeature};
  base::test::TaskEnvironment task_environment_;
};

TEST_F(KeyringsManagerUnitTest, SubscribeWhileCreating) {
  auto seed = MakeTestSeed();
  ASSERT_TRUE(seed);

  KeyringsManager manager;
  EXPECT_FALSE(manager.bundle());
  ASSERT_TRUE(manager.Create(
      *seed, {mojom::KeyringId::kDefault, mojom::KeyringId::kZCashMainnet}));
  EXPECT_TRUE(manager.IsCreating());
  EXPECT_FALSE(manager.bundle());

  base::test::TestFuture<bool> first;
  base::test::TestFuture<bool> second;
  manager.Subscribe(first.GetCallback());
  manager.Subscribe(second.GetCallback());
  EXPECT_FALSE(first.IsReady());

  EXPECT_TRUE(first.Get());
  EXPECT_TRUE(second.Get());
  EXPECT_TRUE(manager.IsFinished());
  ASSERT_TRUE(manager.bundle());
  EXPECT_TRUE(manager.bundle()->ethereum_keyring);
  EXPECT_TRUE(manager.bundle()->zcash_hd_mainnet_keyring);
}

TEST_F(KeyringsManagerUnitTest, SubscribeAfterFinish) {
  auto seed = MakeTestSeed();
  ASSERT_TRUE(seed);

  KeyringsManager manager;
  ASSERT_TRUE(manager.Create(*seed, {mojom::KeyringId::kDefault}));
  EXPECT_TRUE(manager.IsFinished());
  const KeyringsBundle* bundle = manager.bundle();

  base::test::TestFuture<bool> future;
  manager.Subscribe(future.GetCallback());
  EXPECT_TRUE(future.IsReady());
  EXPECT_TRUE(future.Get());
  EXPECT_EQ(manager.bundle(), bundle);
  EXPECT_TRUE(bundle->ethereum_keyring);
}

TEST_F(KeyringsManagerUnitTest, CancelDropsInFlightWork) {
  auto seed = MakeTestSeed();
  ASSERT_TRUE(seed);

  KeyringsManager manager;
  ASSERT_TRUE(manager.Create(
      *seed, {mojom::KeyringId::kDefault, mojom::KeyringId::kZCashMainnet}));

  bool callback_called = false;
  manager.Subscribe(base::BindOnce([](bool* called, bool) { *called = true; },
                                   &callback_called));

  manager.Cancel();
  base::test::TestFuture<void> idle;
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(FROM_HERE,
                                                           idle.GetCallback());
  EXPECT_TRUE(idle.Wait());
  EXPECT_FALSE(callback_called);
  EXPECT_FALSE(manager.IsCreating());
  EXPECT_FALSE(manager.IsFinished());
  EXPECT_FALSE(manager.bundle());
}

TEST_F(KeyringsManagerUnitTest, DoubleCreateRejectedWhileInProgress) {
  auto seed = MakeTestSeed();
  ASSERT_TRUE(seed);

  KeyringsManager manager;
  ASSERT_TRUE(manager.Create(
      *seed, {mojom::KeyringId::kDefault, mojom::KeyringId::kZCashMainnet}));
  EXPECT_TRUE(manager.IsCreating());
  EXPECT_FALSE(manager.Create(
      *seed, {mojom::KeyringId::kDefault, mojom::KeyringId::kZCashMainnet}));
}

TEST_F(KeyringsManagerUnitTest, CreationFailure) {
  KeyringsManager manager;
  // An empty seed cannot produce ZCash HD roots.
  ASSERT_TRUE(manager.Create(KeyringSeed(), {mojom::KeyringId::kDefault,
                                             mojom::KeyringId::kZCashMainnet}));

  base::test::TestFuture<bool> future;
  manager.Subscribe(future.GetCallback());
  EXPECT_FALSE(future.Get());
  EXPECT_TRUE(manager.IsFinished());
  EXPECT_FALSE(manager.IsCreating());
  EXPECT_FALSE(manager.bundle());

  // Late subscribers see the failure too.
  base::test::TestFuture<bool> late;
  manager.Subscribe(late.GetCallback());
  EXPECT_FALSE(late.Get());
}

}  // namespace brave_wallet
