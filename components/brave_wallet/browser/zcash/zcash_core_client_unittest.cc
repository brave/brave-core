// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/brave_wallet/browser/zcash/zcash_core_client.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "base/containers/span.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/shared_memory_mapping.h"
#include "base/test/task_environment.h"
#include "base/test/test_future.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_core_launcher.h"
#include "build/build_config.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/test_support/test_utils.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace brave_wallet {

namespace {

// Answers CalculateFee with the transparent input count; never replies to
// Propose (to test replies lost with the host).
class FakeZCashCore : public mojom::ZCashCore {
 public:
  void Warmup(WarmupCallback callback) override {
    ++warmups;
    std::move(callback).Run();
  }
  void CalculateFee(mojom::ZCashCoreFeeShapePtr shape,
                    CalculateFeeCallback callback) override {
    std::move(callback).Run(shape->transparent_inputs, std::nullopt);
  }
  void Propose(mojom::ZCashCoreProposeRequestPtr request,
               ProposeCallback callback) override {
    held_propose = std::move(callback);
    if (on_propose) {
      std::move(on_propose).Run();
    }
  }
  void CreateProvenTransaction(
      mojom::ZCashCoreTxRequestPtr request,
      CreateProvenTransactionCallback callback) override {}
  void Finalize(const std::vector<uint8_t>& proven_tx,
                const std::vector<std::vector<uint8_t>>& signatures,
                mojom::ZCashCoreSecretPtr orchard_sk,
                FinalizeCallback callback) override {}
  void DeriveOrchardAccounts(mojom::ZCashCoreSecretPtr seed,
                             uint32_t seed_size,
                             bool testnet,
                             const std::vector<uint32_t>& accounts,
                             DeriveOrchardAccountsCallback callback) override {
    received_seed_as_bytes = seed->is_bytes();
    base::WritableSharedMemoryMapping mapping;
    base::span<uint8_t> bytes;
    if (seed->is_bytes()) {
      bytes = seed->get_bytes();
    } else {
      mapping = seed->get_region().Map();
      ASSERT_TRUE(mapping.IsValid());
      bytes = mapping.GetMemoryAsSpan<uint8_t>();
    }
    received_seed.assign(bytes.begin(), bytes.end());
    if (wipe_secrets) {
      std::ranges::fill(bytes, 0);
    }
    std::move(callback).Run(
        std::vector<mojom::ZCashCoreOrchardAccountKeysPtr>(), std::nullopt);
  }
  void DecodeActions(mojom::ZCashCoreDecodeRequestPtr request,
                     DecodeActionsCallback callback) override {}
  void TreeInsert(mojom::ZCashCoreTreeIdPtr tree,
                  mojom::ZCashCoreTreeInsertRequestPtr request,
                  TreeInsertCallback callback) override {}
  void TreeWitness(mojom::ZCashCoreTreeIdPtr tree,
                   uint32_t position,
                   uint32_t checkpoint,
                   TreeWitnessCallback callback) override {}
  void TreeTruncate(mojom::ZCashCoreTreeIdPtr tree,
                    uint32_t checkpoint,
                    TreeTruncateCallback callback) override {}
  void TreeInsertWithSnapshot(
      mojom::ZCashCoreTreeSnapshotPtr snapshot,
      mojom::ZCashCoreTreeInsertRequestPtr request,
      TreeInsertWithSnapshotCallback callback) override {}
  void TreeWitnessWithSnapshot(
      mojom::ZCashCoreTreeSnapshotPtr snapshot,
      uint32_t position,
      uint32_t checkpoint,
      TreeWitnessWithSnapshotCallback callback) override {}
  void TreeTruncateWithSnapshot(
      mojom::ZCashCoreTreeSnapshotPtr snapshot,
      uint32_t checkpoint,
      TreeTruncateWithSnapshotCallback callback) override {}

  int warmups = 0;
  bool wipe_secrets = true;
  std::vector<uint8_t> received_seed;
  bool received_seed_as_bytes = false;
  ProposeCallback held_propose;
  base::OnceClosure on_propose;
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
  void SetStopIfIdleCallback(base::RepeatingClosure stop_if_idle) override {
    stop_if_idle_ = std::move(stop_if_idle);
  }

  void StopIfIdle() { stop_if_idle_.Run(); }

  // Simulates the page binding the core.
  void Bind() {
    ASSERT_TRUE(on_bound_);
    mojo::PendingRemote<mojom::ZCashShardStore> unused;
    std::move(on_bound_).Run(receiver_.BindNewPipeAndPassRemote(),
                             unused.InitWithNewPipeAndPassReceiver());
  }

  // Simulates the renderer going away.
  void Crash() { receiver_.reset(); }

  bool has_pending_launch() const { return !on_bound_.is_null(); }

  FakeZCashCore core;
  int launches = 0;
  int shutdowns = 0;

 private:
  BoundCallback on_bound_;
  base::RepeatingClosure stop_if_idle_;
  mojo::Receiver<mojom::ZCashCore> receiver_{&core};
};

mojom::ZCashCoreFeeShapePtr Shape(uint32_t transparent_inputs) {
  auto shape = mojom::ZCashCoreFeeShape::New();
  shape->transparent_inputs = transparent_inputs;
  return shape;
}

mojom::ZCashCoreProposeRequestPtr ProposeRequest() {
  auto request = mojom::ZCashCoreProposeRequest::New();
  request->fvk = std::vector<uint8_t>(96);
  request->recipient =
      mojom::ZCashCoreRecipient::NewShieldedAddress(std::vector<uint8_t>(43));
  return request;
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

  base::test::TaskEnvironment task_environment_{
      base::test::TaskEnvironment::TimeSource::MOCK_TIME};
  raw_ptr<FakeLauncher> launcher_ = nullptr;
  std::unique_ptr<ZCashCoreClient> client_;
};

TEST_F(ZCashCoreClientTest, QueuesUntilBoundAndWarmsUp) {
  EXPECT_EQ(launcher_->launches, 0);

  base::test::TestFuture<std::optional<uint64_t>,
                         const std::optional<std::string>&>
      fee;
  client_->CalculateFee(Shape(3), fee.GetCallback());
  EXPECT_EQ(launcher_->launches, 1);
  EXPECT_FALSE(fee.IsReady());

  launcher_->Bind();
  EXPECT_EQ(fee.Get<0>(), 3u);
  EXPECT_FALSE(fee.Get<1>());
  // Warmup only on request.
  EXPECT_EQ(launcher_->core.warmups, 0);

  // Bound: no relaunch.
  base::test::TestFuture<std::optional<uint64_t>,
                         const std::optional<std::string>&>
      fee2;
  client_->CalculateFee(Shape(5), fee2.GetCallback());
  EXPECT_EQ(fee2.Get<0>(), 5u);
  EXPECT_EQ(launcher_->launches, 1);
}

TEST_F(ZCashCoreClientTest, LostHostRepliesWithErrorAndRelaunches) {
  client_->Warmup();
  launcher_->Bind();

  base::test::TestFuture<mojom::ZCashCoreProposalPtr,
                         const std::optional<std::string>&>
      proposal;
  base::test::TestFuture<void> received;
  launcher_->core.on_propose = received.GetCallback();
  client_->Propose(ProposeRequest(), proposal.GetCallback());
  ASSERT_TRUE(received.Wait());

  // Close the pipe first: mojo forbids dropping a responder on a live pipe.
  launcher_->Crash();
  launcher_->core.held_propose.Reset();
  EXPECT_FALSE(proposal.Get<0>());
  EXPECT_EQ(proposal.Get<1>(), ZCashCoreClient::kCoreUnavailableError);
  EXPECT_FALSE(client_->IsBoundForTesting());

  // The next call starts a new host.
  base::test::TestFuture<std::optional<uint64_t>,
                         const std::optional<std::string>&>
      fee;
  client_->CalculateFee(Shape(1), fee.GetCallback());
  EXPECT_EQ(launcher_->launches, 2);
  launcher_->Bind();
  EXPECT_EQ(fee.Get<0>(), 1u);
}

using KeysFuture = base::test::TestFuture<
    std::optional<std::vector<mojom::ZCashCoreOrchardAccountKeysPtr>>,
    const std::optional<std::string>&>;

TEST_F(ZCashCoreClientTest, SecretWipedByCore) {
  const std::vector<uint8_t> seed(64, 7);
  KeysFuture keys;
  client_->DeriveOrchardAccounts(seed, /*testnet=*/false, {0},
                                 keys.GetCallback());
  launcher_->Bind();
  EXPECT_TRUE(keys.Get<0>());
  EXPECT_EQ(keys.Get<1>(), std::nullopt);
  EXPECT_EQ(launcher_->core.received_seed, seed);
  EXPECT_TRUE(client_->IsBoundForTesting());
}

// Shared memory except on iOS, where MojoFacade has none.
TEST_F(ZCashCoreClientTest, SecretTransport) {
  KeysFuture keys;
  client_->DeriveOrchardAccounts(std::vector<uint8_t>(64, 7),
                                 /*testnet=*/false, {0}, keys.GetCallback());
  launcher_->Bind();
  ASSERT_TRUE(keys.Wait());
  EXPECT_EQ(launcher_->core.received_seed_as_bytes, !!BUILDFLAG(IS_IOS));
}

#if !BUILDFLAG(IS_IOS)
// A core that keeps the secret loses its reply and its host. Bytes (iOS)
// can't be checked.
TEST_F(ZCashCoreClientTest, SecretNotWipedByCore) {
  launcher_->core.wipe_secrets = false;
  mojo::test::BadMessageObserver bad_message;
  KeysFuture keys;
  client_->DeriveOrchardAccounts(std::vector<uint8_t>(64, 7),
                                 /*testnet=*/false, {0}, keys.GetCallback());
  launcher_->Bind();
  EXPECT_FALSE(keys.Get<0>());
  EXPECT_EQ(keys.Get<1>(), ZCashCoreClient::kSecretNotWipedError);
  EXPECT_EQ(bad_message.WaitForBadMessage(),
            ZCashCoreClient::kSecretNotWipedError);
  EXPECT_FALSE(client_->IsBoundForTesting());
  EXPECT_EQ(launcher_->shutdowns, 1);
}
#endif  // !BUILDFLAG(IS_IOS)

// The launcher can stop an idle host (iOS: app backgrounded), never one with
// a call in flight.
TEST_F(ZCashCoreClientTest, LauncherStopsIdleHost) {
  base::test::TestFuture<std::optional<uint64_t>,
                         const std::optional<std::string>&>
      fee;
  client_->CalculateFee(Shape(1), fee.GetCallback());
  launcher_->Bind();
  ASSERT_TRUE(fee.Wait());
  ASSERT_TRUE(client_->IsBoundForTesting());

  base::test::TestFuture<void> proposing;
  launcher_->core.on_propose = proposing.GetCallback();
  base::test::TestFuture<mojom::ZCashCoreProposalPtr,
                         const std::optional<std::string>&>
      proposed;
  client_->Propose(ProposeRequest(), proposed.GetCallback());
  ASSERT_TRUE(proposing.Wait());
  launcher_->StopIfIdle();
  EXPECT_TRUE(client_->IsBoundForTesting());
  EXPECT_EQ(launcher_->shutdowns, 0);

  std::move(launcher_->core.held_propose).Run(nullptr, std::nullopt);
  ASSERT_TRUE(proposed.Wait());
  launcher_->StopIfIdle();
  EXPECT_FALSE(client_->IsBoundForTesting());
  EXPECT_EQ(launcher_->shutdowns, 1);
}

TEST_F(ZCashCoreClientTest, WarmupOnRequest) {
  client_->Warmup();
  launcher_->Bind();
  base::test::TestFuture<std::optional<uint64_t>,
                         const std::optional<std::string>&>
      fee;
  client_->CalculateFee(Shape(1), fee.GetCallback());
  ASSERT_TRUE(fee.Wait());
  EXPECT_EQ(launcher_->core.warmups, 1);
}

TEST_F(ZCashCoreClientTest, LaunchTimeoutFailsQueuedCalls) {
  base::test::TestFuture<std::optional<uint64_t>,
                         const std::optional<std::string>&>
      fee;
  client_->CalculateFee(Shape(1), fee.GetCallback());
  EXPECT_TRUE(launcher_->has_pending_launch());

  task_environment_.FastForwardBy(ZCashCoreClient::kLaunchTimeout);
  EXPECT_FALSE(fee.Get<0>());
  EXPECT_EQ(fee.Get<1>(), ZCashCoreClient::kCoreUnavailableError);
  EXPECT_GE(launcher_->shutdowns, 1);
}

TEST_F(ZCashCoreClientTest, StopsWhenIdle) {
  base::test::TestFuture<std::optional<uint64_t>,
                         const std::optional<std::string>&>
      fee;
  client_->CalculateFee(Shape(1), fee.GetCallback());
  launcher_->Bind();
  ASSERT_TRUE(fee.Wait());
  const int shutdowns = launcher_->shutdowns;

  task_environment_.FastForwardBy(ZCashCoreClient::kIdleTimeout -
                                  base::Seconds(1));
  EXPECT_TRUE(client_->IsBoundForTesting());
  task_environment_.FastForwardBy(base::Seconds(2));
  EXPECT_FALSE(client_->IsBoundForTesting());
  EXPECT_EQ(launcher_->shutdowns, shutdowns + 1);
}

TEST_F(ZCashCoreClientTest, DestructionRepliesToQueuedCalls) {
  base::test::TestFuture<std::optional<uint64_t>,
                         const std::optional<std::string>&>
      fee;
  client_->CalculateFee(Shape(1), fee.GetCallback());
  launcher_ = nullptr;
  client_.reset();
  EXPECT_EQ(fee.Get<1>(), ZCashCoreClient::kCoreUnavailableError);
}

}  // namespace brave_wallet
