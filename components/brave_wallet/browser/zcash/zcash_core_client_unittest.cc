// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/brave_wallet/browser/zcash/zcash_core_client.h"

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/test/task_environment.h"
#include "base/test/test_future.h"
#include "base/time/time.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_core_launcher.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "testing/gtest/include/gtest/gtest.h"

static_assert(BUILDFLAG(ENABLE_ZCASH_WASM_CORE));

namespace brave_wallet {

namespace {

// Echoes MockCall input back, or holds PlaceholderCallForTesting's reply (to
// test replies lost with the host).
class FakeZCashCore : public mojom::ZCashCore {
 public:
  void MockCall(const std::string& input, MockCallCallback callback) override {
    received_input = input;
    std::move(callback).Run("echo:" + input, std::nullopt);
  }

  void PlaceholderCallForTesting(
      PlaceholderCallForTestingCallback callback) override {
    held_reply = std::move(callback);
    std::move(on_held).Run();
  }

  std::string received_input;
  PlaceholderCallForTestingCallback held_reply;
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

  // Simulates the host failing before the page binds the core.
  void FailLaunch() { on_bound_.Reset(); }

  bool has_pending_launch() const { return !on_bound_.is_null(); }

  FakeZCashCore core;
  int launches = 0;
  int shutdowns = 0;

 private:
  BoundCallback on_bound_;
  mojo::Receiver<mojom::ZCashCore> receiver_{&core};
};

using MockCallFuture =
    base::test::TestFuture<const std::optional<std::string>&,
                           const std::optional<std::string>&>;

}  // namespace

class ZCashCoreClientTest : public testing::Test {
 protected:
  void SetUp() override {
    client_ =
        std::make_unique<ZCashCoreClient>(std::make_unique<FakeLauncher>());
  }

  FakeLauncher* Launcher() {
    return static_cast<FakeLauncher*>(client_->ReturnLauncherForTesting());
  }

  void Call(MockCallFuture& future, std::string_view input = "ping") {
    client_->MockCall(input, future.GetCallback());
  }

  base::test::TaskEnvironment task_environment_{
      base::test::TaskEnvironment::TimeSource::MOCK_TIME};
  std::unique_ptr<ZCashCoreClient> client_;
};

TEST_F(ZCashCoreClientTest, QueuesUntilBound) {
  MockCallFuture first;
  MockCallFuture second;
  Call(first, "first");
  Call(second, "second");
  EXPECT_EQ(Launcher()->launches, 1);
  EXPECT_FALSE(client_->IsBoundForTesting());
  EXPECT_FALSE(first.IsReady());
  EXPECT_FALSE(second.IsReady());

  Launcher()->Bind();
  EXPECT_EQ(first.Get<0>(), "echo:first");
  EXPECT_EQ(first.Get<1>(), std::nullopt);
  EXPECT_EQ(second.Get<0>(), "echo:second");
  EXPECT_EQ(second.Get<1>(), std::nullopt);
  EXPECT_EQ(Launcher()->core.received_input, "second");
  EXPECT_FALSE(client_->IsBoundForTesting());
}

TEST_F(ZCashCoreClientTest, LostHostRepliesWithErrorAndRelaunches) {
  base::test::TestFuture<void> held;
  Launcher()->core.on_held = held.GetCallback();
  MockCallFuture result;
  client_->PlaceholderCallForTesting(result.GetCallback());
  Launcher()->Bind();
  ASSERT_TRUE(held.Wait());
  EXPECT_TRUE(client_->IsBoundForTesting());

  // Close the pipe first: mojo forbids dropping a responder on a live pipe.
  Launcher()->Crash();
  Launcher()->core.held_reply.Reset();
  EXPECT_EQ(result.Get<0>(), std::nullopt);
  EXPECT_EQ(result.Get<1>(), ZCashCoreClient::kCoreUnavailableError);
  EXPECT_FALSE(client_->IsBoundForTesting());

  // The next call starts a new host.
  MockCallFuture result2;
  Call(result2);
  EXPECT_EQ(Launcher()->launches, 2);
  Launcher()->Bind();
  EXPECT_EQ(result2.Get<0>(), "echo:ping");
}

TEST_F(ZCashCoreClientTest, LaunchTimeoutFailsQueuedCalls) {
  MockCallFuture result;
  Call(result);
  EXPECT_TRUE(Launcher()->has_pending_launch());

  task_environment_.FastForwardBy(ZCashCoreClient::kLaunchTimeout);
  EXPECT_EQ(result.Get<0>(), std::nullopt);
  EXPECT_EQ(result.Get<1>(), ZCashCoreClient::kCoreUnavailableError);
  EXPECT_GE(Launcher()->shutdowns, 1);
}

// A dropped `on_bound` fails queued calls without waiting for the timeout.
TEST_F(ZCashCoreClientTest, LaunchFailureFailsQueuedCalls) {
  const base::TimeTicks start = task_environment_.NowTicks();
  MockCallFuture result;
  Call(result);
  Launcher()->FailLaunch();
  EXPECT_EQ(result.Get<0>(), std::nullopt);
  EXPECT_EQ(result.Get<1>(), ZCashCoreClient::kCoreUnavailableError);
  EXPECT_LT(task_environment_.NowTicks() - start,
            ZCashCoreClient::kLaunchTimeout);
  EXPECT_FALSE(client_->IsBoundForTesting());
}

TEST_F(ZCashCoreClientTest, RetryFromLaunchTimeoutCallback) {
  MockCallFuture first;
  MockCallFuture retry;
  auto retry_call =
      base::BindOnce(&ZCashCoreClient::MockCall, client_->GetWeakPtr(), "retry",
                     retry.GetCallback());
  client_->MockCall("first", first.GetCallback().Then(std::move(retry_call)));

  task_environment_.FastForwardBy(ZCashCoreClient::kLaunchTimeout);
  ASSERT_TRUE(first.IsReady());
  EXPECT_EQ(first.Get<1>(), ZCashCoreClient::kCoreUnavailableError);
  ASSERT_EQ(Launcher()->launches, 2);
  ASSERT_TRUE(Launcher()->has_pending_launch());
  Launcher()->Bind();
  EXPECT_EQ(retry.Get<0>(), "echo:retry");
  EXPECT_EQ(retry.Get<1>(), std::nullopt);
}

TEST_F(ZCashCoreClientTest, HoldSpansCompletedCall) {
  base::test::TestFuture<void> held_signal;
  Launcher()->core.on_held = held_signal.GetCallback();
  MockCallFuture held;
  client_->PlaceholderCallForTesting(held.GetCallback());
  Launcher()->Bind();
  ASSERT_TRUE(held_signal.Wait());
  EXPECT_TRUE(client_->IsBoundForTesting());

  MockCallFuture call;
  Call(call);
  EXPECT_EQ(call.Get<0>(), "echo:ping");
  EXPECT_EQ(call.Get<1>(), std::nullopt);
  // The held reply is still in flight, so this call must not stop the host.
  EXPECT_TRUE(client_->IsBoundForTesting());
  EXPECT_EQ(Launcher()->shutdowns, 0);
  EXPECT_EQ(Launcher()->launches, 1);
  EXPECT_FALSE(held.IsReady());

  // Close the pipe first: mojo forbids dropping a responder on a live pipe.
  Launcher()->Crash();
  Launcher()->core.held_reply.Reset();
  EXPECT_EQ(held.Get<0>(), std::nullopt);
  EXPECT_EQ(held.Get<1>(), ZCashCoreClient::kCoreUnavailableError);
  EXPECT_FALSE(client_->IsBoundForTesting());
}

TEST_F(ZCashCoreClientTest, StopsWhenIdle) {
  MockCallFuture result;
  Call(result);
  Launcher()->Bind();
  ASSERT_TRUE(result.Wait());
  EXPECT_FALSE(client_->IsBoundForTesting());
  EXPECT_GE(Launcher()->shutdowns, 1);

  MockCallFuture next;
  Call(next);
  EXPECT_EQ(Launcher()->launches, 2);
  Launcher()->Bind();
  EXPECT_EQ(next.Get<0>(), "echo:ping");
}

TEST_F(ZCashCoreClientTest, DestructionRepliesToQueuedCalls) {
  MockCallFuture result;
  Call(result);
  client_.reset();
  EXPECT_EQ(result.Get<1>(), ZCashCoreClient::kCoreUnavailableError);
}

}  // namespace brave_wallet
