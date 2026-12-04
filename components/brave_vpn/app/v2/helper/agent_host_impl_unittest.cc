/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_vpn/app/v2/helper/agent_host_impl.h"

#include <memory>

#include "base/test/task_environment.h"
#include "base/test/test_future.h"
#include "brave/components/brave_vpn/common/mojom/agent_helper.mojom.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace brave_vpn::v2 {
namespace {

// AgentEndpoint has no methods yet.
class FakeAgentEndpoint : public mojom::AgentEndpoint {};

}  // namespace

class AgentHostImplTest : public testing::Test {
 protected:
  void SetUp() override {
    host_ = std::make_unique<AgentHostImpl>(
        endpoint_receiver_.BindNewPipeAndPassRemote(),
        host_remote_.BindNewPipeAndPassReceiver(), disconnected_.GetCallback());
  }

  base::test::TaskEnvironment task_environment_;
  FakeAgentEndpoint endpoint_impl_;
  mojo::Receiver<mojom::AgentEndpoint> endpoint_receiver_{&endpoint_impl_};
  mojo::Remote<mojom::AgentHost> host_remote_;
  std::unique_ptr<AgentHostImpl> host_;
  base::test::TestFuture<void> disconnected_;
};

TEST_F(AgentHostImplTest, StaysAliveWhileBothPipesAreOpen) {
  host_remote_.FlushForTesting();
  endpoint_receiver_.FlushForTesting();
  EXPECT_FALSE(disconnected_.IsReady());
}

TEST_F(AgentHostImplTest, DroppingHostReportsDisconnect) {
  host_remote_.reset();
  EXPECT_TRUE(disconnected_.Wait());
}

// An agent that drops only its endpoint can no longer be called back, so the
// session must end even though the AgentHost pipe is still open.
TEST_F(AgentHostImplTest, DroppingEndpointReportsDisconnect) {
  endpoint_receiver_.reset();
  EXPECT_TRUE(disconnected_.Wait());
}

// The registry destroys sessions itself when a connection goes away, and must
// not get a report back for a session it is deleting.
TEST_F(AgentHostImplTest, DestructionDoesNotReportDisconnect) {
  base::test::TestFuture<void> host_closed;
  host_remote_.set_disconnect_handler(host_closed.GetCallback());

  host_.reset();

  // The agent observing its own end close proves the teardown has been
  // processed, so the report either happened by now or never will.
  EXPECT_TRUE(host_closed.Wait());
  EXPECT_FALSE(disconnected_.IsReady());
}

}  // namespace brave_vpn::v2
