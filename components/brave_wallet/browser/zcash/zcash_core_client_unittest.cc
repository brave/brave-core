// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/brave_wallet/browser/zcash/zcash_core_client.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/test/task_environment.h"
#include "base/test/test_future.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_core_launcher.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace brave_wallet {

namespace {

// Replies to DeriveOrchardAccounts with one key set per account, or holds
// the reply (to test replies lost with the host).
class FakeZCashCore : public mojom::ZCashCore {
 public:
  void DeriveOrchardAccounts(const std::vector<uint8_t>& seed,
                             bool testnet,
                             const std::vector<uint32_t>& accounts,
                             DeriveOrchardAccountsCallback callback) override {
    received_seed = seed;
    received_testnet = testnet;
    if (hold_reply) {
      held_reply = std::move(callback);
      std::move(on_held).Run();
      return;
    }
    std::vector<mojom::ZCashCoreOrchardAccountKeysPtr> keys;
    for (uint32_t account : accounts) {
      keys.push_back(mojom::ZCashCoreOrchardAccountKeys::New(
          account, std::vector<uint8_t>(96), std::vector<uint8_t>(32),
          std::vector<uint8_t>(43), std::vector<uint8_t>(43)));
    }
    std::move(callback).Run(std::move(keys), std::nullopt);
  }

  bool hold_reply = false;
  std::vector<uint8_t> received_seed;
  bool received_testnet = false;
  DeriveOrchardAccountsCallback held_reply;
  base::OnceClosure on_held;
};

class FakeLauncher : public ZCashCoreLauncher {
 public:
  void Launch(BoundCallback on_bound) override {
    ++launches;
    on_bound_ = std::move(on_bound);
  }
  void Shutdown() override {
    ++shutdowns;
    on_bound_.Reset();
    receiver_.reset();
  }

  // Simulates the page binding the core.
  void Bind() {
    ASSERT_TRUE(on_bound_);
    std::move(on_bound_).Run(receiver_.BindNewPipeAndPassRemote());
  }

  // Simulates the renderer going away.
  void Crash() { receiver_.reset(); }

  bool has_pending_launch() const { return !on_bound_.is_null(); }

  FakeZCashCore core;
  int launches = 0;
  int shutdowns = 0;

 private:
  BoundCallback on_bound_;
  mojo::Receiver<mojom::ZCashCore> receiver_{&core};
};

using KeysFuture = base::test::TestFuture<
    std::optional<std::vector<mojom::ZCashCoreOrchardAccountKeysPtr>>,
    const std::optional<std::string>&>;

std::vector<uint8_t> Seed() {
  return std::vector<uint8_t>(64, 7);
}

}  // namespace

class ZCashCoreClientTest : public testing::Test {
 protected:
  void SetUp() override {
    auto launcher = std::make_unique<FakeLauncher>();
    launcher_ = launcher.get();
    client_ = std::make_unique<ZCashCoreClient>(std::move(launcher));
  }

  void TearDown() override {
    launcher_ = nullptr;
    client_.reset();
  }

  void Derive(KeysFuture& keys, std::vector<uint32_t> accounts = {0}) {
    client_->DeriveOrchardAccounts(Seed(), /*testnet=*/false,
                                   std::move(accounts), keys.GetCallback());
  }

  base::test::TaskEnvironment task_environment_{
      base::test::TaskEnvironment::TimeSource::MOCK_TIME};
  raw_ptr<FakeLauncher> launcher_ = nullptr;
  std::unique_ptr<ZCashCoreClient> client_;
};

TEST_F(ZCashCoreClientTest, QueuesUntilBound) {
  EXPECT_EQ(launcher_->launches, 0);

  KeysFuture keys;
  Derive(keys, {0, 1});
  EXPECT_EQ(launcher_->launches, 1);
  EXPECT_FALSE(keys.IsReady());

  launcher_->Bind();
  ASSERT_TRUE(keys.Get<0>());
  ASSERT_EQ(keys.Get<0>()->size(), 2u);
  EXPECT_EQ((*keys.Get<0>())[1]->account, 1u);
  EXPECT_FALSE(keys.Get<1>());
  EXPECT_EQ(launcher_->core.received_seed, Seed());
  EXPECT_FALSE(launcher_->core.received_testnet);

  // Bound: no relaunch.
  KeysFuture keys2;
  Derive(keys2);
  EXPECT_TRUE(keys2.Get<0>());
  EXPECT_EQ(launcher_->launches, 1);
}

TEST_F(ZCashCoreClientTest, EmptySeed) {
  KeysFuture keys;
  client_->DeriveOrchardAccounts({}, /*testnet=*/false, {0},
                                 keys.GetCallback());
  EXPECT_FALSE(keys.Get<0>());
  EXPECT_EQ(keys.Get<1>(), ZCashCoreClient::kCoreUnavailableError);
  EXPECT_EQ(launcher_->launches, 0);
}

TEST_F(ZCashCoreClientTest, LostHostRepliesWithErrorAndRelaunches) {
  base::test::TestFuture<void> held;
  launcher_->core.hold_reply = true;
  launcher_->core.on_held = held.GetCallback();
  KeysFuture keys;
  Derive(keys);
  launcher_->Bind();
  ASSERT_TRUE(held.Wait());

  // Close the pipe first: mojo forbids dropping a responder on a live pipe.
  launcher_->Crash();
  launcher_->core.held_reply.Reset();
  EXPECT_FALSE(keys.Get<0>());
  EXPECT_EQ(keys.Get<1>(), ZCashCoreClient::kCoreUnavailableError);
  EXPECT_FALSE(client_->IsBoundForTesting());

  // The next call starts a new host.
  launcher_->core.hold_reply = false;
  KeysFuture keys2;
  Derive(keys2);
  EXPECT_EQ(launcher_->launches, 2);
  launcher_->Bind();
  EXPECT_TRUE(keys2.Get<0>());
}

TEST_F(ZCashCoreClientTest, LaunchTimeoutFailsQueuedCalls) {
  KeysFuture keys;
  Derive(keys);
  EXPECT_TRUE(launcher_->has_pending_launch());

  task_environment_.FastForwardBy(ZCashCoreClient::kLaunchTimeout);
  EXPECT_FALSE(keys.Get<0>());
  EXPECT_EQ(keys.Get<1>(), ZCashCoreClient::kCoreUnavailableError);
  EXPECT_GE(launcher_->shutdowns, 1);
}

TEST_F(ZCashCoreClientTest, StopsWhenIdle) {
  KeysFuture keys;
  Derive(keys);
  launcher_->Bind();
  ASSERT_TRUE(keys.Wait());
  const int shutdowns = launcher_->shutdowns;

  task_environment_.FastForwardBy(ZCashCoreClient::kIdleTimeout -
                                  base::Seconds(1));
  EXPECT_TRUE(client_->IsBoundForTesting());
  task_environment_.FastForwardBy(base::Seconds(2));
  EXPECT_FALSE(client_->IsBoundForTesting());
  EXPECT_EQ(launcher_->shutdowns, shutdowns + 1);
}

TEST_F(ZCashCoreClientTest, DestructionRepliesToQueuedCalls) {
  KeysFuture keys;
  Derive(keys);
  launcher_ = nullptr;
  client_.reset();
  EXPECT_EQ(keys.Get<1>(), ZCashCoreClient::kCoreUnavailableError);
}

}  // namespace brave_wallet
