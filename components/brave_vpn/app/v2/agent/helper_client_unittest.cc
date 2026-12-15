/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_vpn/app/v2/agent/helper_client.h"

#include <memory>

#include "base/task/thread_pool/thread_pool_instance.h"
#include "base/test/task_environment.h"
#include "base/time/time.h"
#include "brave/components/brave_vpn/app/v2/agent/test/fake_helper.h"
#include "brave/components/brave_vpn/common/mojom/agent_helper.mojom.h"
#include "brave/components/brave_vpn/common/v2/server_process_identity.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace brave_vpn::v2 {
namespace {
// Time span enough for a queued task or two to run without reaching any timer.
constexpr base::TimeDelta kTimeBriefly = base::Milliseconds(10);

// Time span long enough to run out any retry the client can schedule.
constexpr base::TimeDelta kTimePastEveryRetry = base::Minutes(60);

class TestAgentEndpoint : public mojom::AgentEndpoint {};
}  // namespace

class HelperClientTest : public testing::Test {
 public:
  void SetUp() override {
    client_ = HelperClient::CreateForTesting(
        &endpoint_, helper_.GetServerNameProvider(), helper_.GetConnector(),
        task_environment_.GetMockTickClock());
  }

  void TearDown() override {
    client_.reset();
    // The connector posts back here with an unretained pointer to |helper_|,
    // so both the pool and this sequence have to run out first.
    base::ThreadPoolInstance::Get()->FlushForTesting();
    task_environment_.FastForwardUntilNoTasksRemain();
  }

 protected:
  base::test::TaskEnvironment task_environment_{
      base::test::TaskEnvironment::TimeSource::MOCK_TIME};
  FakeHelper helper_;
  TestAgentEndpoint endpoint_;
  std::unique_ptr<HelperClient> client_;
};

TEST_F(HelperClientTest, HandshakeSucceeds) {
  client_->EnsureConnected();
  task_environment_.FastForwardBy(kTimeBriefly);

  EXPECT_EQ(client_->state(), HelperClient::State::kConnected);
  EXPECT_TRUE(client_->agent_host());
  EXPECT_EQ(helper_.initialize_calls(), 1);
  EXPECT_EQ(helper_.bind_agent_host_calls(), 1);
  EXPECT_EQ(helper_.session_count(), 1u);
}

// The agent hands its endpoint only to a helper that passed verification, which
// includes running as a privileged account.
TEST_F(HelperClientTest, HostIsNotRequestedWhenHelperVerificationFails) {
  helper_.set_identity_result(
      ServerProcessIdentity::VerificationResult::kRejected);
  client_->EnsureConnected();
  task_environment_.FastForwardBy(kTimeBriefly);

  EXPECT_EQ(client_->state(), HelperClient::State::kUnavailable);
  EXPECT_FALSE(client_->agent_host());
  EXPECT_EQ(helper_.initialize_calls(), 1);
  EXPECT_EQ(helper_.bind_agent_host_calls(), 0);
  EXPECT_EQ(helper_.session_count(), 0u);
}

TEST_F(HelperClientTest, HelperExitIsRetried) {
  client_->EnsureConnected();
  task_environment_.FastForwardBy(kTimeBriefly);
  ASSERT_EQ(client_->state(), HelperClient::State::kConnected);

  helper_.CloseAllConnections();
  task_environment_.FastForwardBy(kTimeBriefly);
  EXPECT_EQ(client_->state(), HelperClient::State::kWaitingToRetry);
  EXPECT_FALSE(client_->agent_host());

  task_environment_.FastForwardBy(kTimePastEveryRetry);
  EXPECT_EQ(client_->state(), HelperClient::State::kConnected);
  EXPECT_EQ(helper_.initialize_calls(), 2);
}

}  // namespace brave_vpn::v2
