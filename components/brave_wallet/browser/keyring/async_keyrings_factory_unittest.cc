/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_wallet/browser/keyring/async_keyrings_factory.h"

#include <memory>
#include <string>

#include "base/functional/bind.h"
#include "base/location.h"
#include "base/task/sequenced_task_runner.h"
#include "base/test/task_environment.h"
#include "base/test/test_future.h"
#include "brave/components/brave_wallet/browser/bip39.h"
#include "brave/components/brave_wallet/browser/keyring/keyrings_bundle.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_keyring.h"
#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace brave_wallet {

namespace {

constexpr char kMnemonic[] =
    "immense leader act drama someone renew become mention fragile wide "
    "cinnamon obtain wool window mirror";

bool IsAddressAllowed(const std::string&) {
  return true;
}

}  // namespace

class AsyncKeyringsFactoryUnitTest : public testing::Test {
 public:
  AsyncKeyringsFactoryUnitTest() = default;
  ~AsyncKeyringsFactoryUnitTest() override = default;

 protected:
  base::test::TaskEnvironment task_environment_;
};

TEST_F(AsyncKeyringsFactoryUnitTest, SequentialQueue) {
  auto seed = bip39::MnemonicToSeed(kMnemonic);
  ASSERT_TRUE(seed);

  AsyncKeyringsFactory factory;
  base::test::TestFuture<std::unique_ptr<KeyringsBundle>> future;
  factory.Start(
      *seed, base::BindRepeating(IsAddressAllowed),
      {mojom::KeyringId::kZCashMainnet, mojom::KeyringId::kZCashTestnet},
      future.GetCallback());

  EXPECT_FALSE(future.IsReady());
  auto bundle = future.Take();
  ASSERT_TRUE(bundle);
  ASSERT_TRUE(bundle->zcash_hd_mainnet_keyring);
  ASSERT_TRUE(bundle->zcash_hd_testnet_keyring);
  EXPECT_EQ(bundle->zcash_hd_mainnet_keyring->keyring_id(),
            mojom::KeyringId::kZCashMainnet);
  EXPECT_EQ(bundle->zcash_hd_testnet_keyring->keyring_id(),
            mojom::KeyringId::kZCashTestnet);
  EXPECT_TRUE(
      bundle->zcash_hd_mainnet_keyring->GetPubkey(mojom::ZCashKeyId(0, 0, 0)));
}

TEST_F(AsyncKeyringsFactoryUnitTest, InitFailureReturnsNullBundle) {
  AsyncKeyringsFactory factory;
  base::test::TestFuture<std::unique_ptr<KeyringsBundle>> future;
  // An empty seed cannot produce HD roots.
  factory.Start({}, base::BindRepeating(IsAddressAllowed),
                {mojom::KeyringId::kZCashMainnet}, future.GetCallback());

  EXPECT_FALSE(future.Take());
  EXPECT_FALSE(factory.IsCreating());
}

TEST_F(AsyncKeyringsFactoryUnitTest, CancelDropsInFlightWork) {
  auto seed = bip39::MnemonicToSeed(kMnemonic);
  ASSERT_TRUE(seed);

  AsyncKeyringsFactory factory;
  bool callback_called = false;
  factory.Start(
      *seed, base::BindRepeating(IsAddressAllowed),
      {mojom::KeyringId::kZCashMainnet, mojom::KeyringId::kZCashTestnet},
      base::BindOnce(
          [](bool* called, std::unique_ptr<KeyringsBundle>) { *called = true; },
          &callback_called));

  factory.Cancel();
  base::test::TestFuture<void> idle;
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(FROM_HERE,
                                                           idle.GetCallback());
  EXPECT_TRUE(idle.Wait());
  EXPECT_FALSE(callback_called);
}

}  // namespace brave_wallet
