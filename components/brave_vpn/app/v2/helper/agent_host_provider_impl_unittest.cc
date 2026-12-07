/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_vpn/app/v2/helper/agent_host_provider_impl.h"

#include <string>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/location.h"
#include "base/task/sequenced_task_runner.h"
#include "base/test/gtest_util.h"
#include "base/test/task_environment.h"
#include "brave/components/brave_vpn/app/v2/helper/test/fake_agent_peer.h"
#include "brave/components/brave_vpn/common/mojom/agent_helper.mojom.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/bindings/receiver_set.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "mojo/public/cpp/platform/platform_handle.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace brave_vpn::v2 {
namespace {

// Binds the host receiver the provider forwarded, which is the helper's side of
// that pipe rather than the agent's. AgentHost has no methods yet.
class FakeAgentHost : public mojom::AgentHost {};

// Records what the provider forwards, then answers from a separate task. For
// Initialize() that mirrors the verification hop AgentRegistry takes before it
// replies; BindAgentHost() has no such hop in the registry, but posting its
// reply too is what lets every test wait on the client's reply rather than
// draining the sequence.
class FakeAgentHostProviderImplDelegate
    : public AgentHostProviderImpl::Delegate {
 public:
  struct InitializeCall {
    mojo::PlatformHandle identity_channel;
  };

  struct BindAgentHostCall {
    mojo::PendingRemote<mojom::AgentEndpoint> agent_endpoint;
    mojo::PendingReceiver<mojom::AgentHost> host;
  };

  FakeAgentHostProviderImplDelegate() = default;
  ~FakeAgentHostProviderImplDelegate() override = default;

  void SetInitializeResult(mojom::InitializeResult result) {
    initialize_result_ = result;
  }

  void SetBindAgentHostResult(mojom::BindHostResult result) {
    bind_agent_host_result_ = result;
  }

  std::vector<InitializeCall>& initialize_calls() { return initialize_calls_; }
  std::vector<BindAgentHostCall>& bind_agent_host_calls() {
    return bind_agent_host_calls_;
  }

 private:
  // AgentHostProviderImpl::Delegate:
  void InitializeAgent(
      mojo::PlatformHandle identity_channel,
      base::OnceCallback<void(mojom::InitializeResult)> callback) override {
    initialize_calls_.push_back(
        InitializeCall{.identity_channel = std::move(identity_channel)});
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(std::move(callback), initialize_result_));
  }

  void BindAgentHost(
      mojo::PendingRemote<mojom::AgentEndpoint> agent_endpoint,
      mojo::PendingReceiver<mojom::AgentHost> host,
      base::OnceCallback<void(mojom::BindHostResult)> callback) override {
    bind_agent_host_calls_.push_back(BindAgentHostCall{
        .agent_endpoint = std::move(agent_endpoint), .host = std::move(host)});
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(std::move(callback), bind_agent_host_result_));
  }

  mojom::InitializeResult initialize_result_ =
      mojom::InitializeResult::kSuccess;
  mojom::BindHostResult bind_agent_host_result_ =
      mojom::BindHostResult::kSuccess;
  std::vector<InitializeCall> initialize_calls_;
  std::vector<BindAgentHostCall> bind_agent_host_calls_;
};

// Parameters for parameterized tests.
struct InitializeResultParam {
  mojom::InitializeResult result;
  const char* name;
};

struct BindAgentHostResultParam {
  mojom::BindHostResult result;
  const char* name;
};

}  // namespace

class AgentHostProviderImplTest : public testing::Test {
 protected:
  // Every connection is handed the same provider instance.
  mojo::Remote<mojom::AgentHostProvider> ConnectClient() {
    mojo::Remote<mojom::AgentHostProvider> client;
    receivers_.Add(&provider_, client.BindNewPipeAndPassReceiver());
    return client;
  }

  base::test::TaskEnvironment task_environment_;
  FakeAgentHostProviderImplDelegate delegate_;
  AgentHostProviderImpl provider_{&delegate_};
  mojo::ReceiverSet<mojom::AgentHostProvider> receivers_;
};

TEST_F(AgentHostProviderImplTest, ForwardsInitializeToDelegate) {
  mojo::Remote<mojom::AgentHostProvider> client = ConnectClient();
  FakeAgentPeer agent;
  client->Initialize(agent.BindIdentityChannel(),
                     agent.GetInitializeReplyCallback());

  // The reply only arrives after the delegate has been called, so waiting for
  // it is also how the test waits for the forwarded arguments.
  EXPECT_EQ(mojom::InitializeResult::kSuccess, agent.WaitForInitializeReply());
  ASSERT_EQ(1u, delegate_.initialize_calls().size());
  EXPECT_TRUE(delegate_.initialize_calls()[0].identity_channel.is_valid());
}

// The argument is optional, and a null handle is what the agent sends on
// Windows and Linux. It must arrive as a null handle rather than failing the
// call.
TEST_F(AgentHostProviderImplTest, ForwardsNullIdentityChannelToDelegate) {
  mojo::Remote<mojom::AgentHostProvider> client = ConnectClient();
  FakeAgentPeer agent;
  client->Initialize(mojo::PlatformHandle(),
                     agent.GetInitializeReplyCallback());

  EXPECT_EQ(mojom::InitializeResult::kSuccess, agent.WaitForInitializeReply());
  ASSERT_EQ(1u, delegate_.initialize_calls().size());
  EXPECT_FALSE(delegate_.initialize_calls()[0].identity_channel.is_valid());
}

TEST_F(AgentHostProviderImplTest, ForwardsBindAgentHostToDelegate) {
  mojo::Remote<mojom::AgentHostProvider> client = ConnectClient();
  FakeAgentPeer agent;
  client->BindAgentHost(agent.BindEndpoint(), agent.BindHost(),
                        agent.GetBindAgentHostReplyCallback());

  EXPECT_EQ(mojom::BindHostResult::kSuccess, agent.WaitForBindAgentHostReply());
  ASSERT_EQ(1u, delegate_.bind_agent_host_calls().size());
  FakeAgentHostProviderImplDelegate::BindAgentHostCall& call =
      delegate_.bind_agent_host_calls()[0];

  // Both handles must arrive usable rather than merely non-empty. A round trip
  // in each direction proves the pipe survived forwarding; a handle dropped
  // along the way would have closed it.
  mojo::Remote<mojom::AgentEndpoint> endpoint(std::move(call.agent_endpoint));
  FakeAgentHost host_impl;
  mojo::Receiver<mojom::AgentHost> host_receiver(&host_impl,
                                                 std::move(call.host));
  endpoint.FlushForTesting();
  agent.FlushHost();

  EXPECT_TRUE(endpoint.is_connected());
  EXPECT_TRUE(agent.host_connected());
}

// Two BindAgentHost() requests in flight at once must each get their own reply
// and their own handles, with nothing carried between them by the shared
// provider instance.
TEST_F(AgentHostProviderImplTest, ServesConcurrentBindAgentHostCalls) {
  mojo::Remote<mojom::AgentHostProvider> first_client = ConnectClient();
  mojo::Remote<mojom::AgentHostProvider> second_client = ConnectClient();
  FakeAgentPeer first_agent;
  FakeAgentPeer second_agent;

  first_client->BindAgentHost(first_agent.BindEndpoint(),
                              first_agent.BindHost(),
                              first_agent.GetBindAgentHostReplyCallback());
  second_client->BindAgentHost(second_agent.BindEndpoint(),
                               second_agent.BindHost(),
                               second_agent.GetBindAgentHostReplyCallback());

  // One reply per call, whichever order they were dispatched in.
  EXPECT_EQ(mojom::BindHostResult::kSuccess,
            first_agent.WaitForBindAgentHostReply());
  EXPECT_EQ(mojom::BindHostResult::kSuccess,
            second_agent.WaitForBindAgentHostReply());
  ASSERT_EQ(2u, delegate_.bind_agent_host_calls().size());

  first_agent.WatchHost();
  second_agent.WatchHost();

  // Binding both forwarded host receivers must connect both agents' remotes
  // and close neither. Handles crossed between the calls, or a handle dropped
  // on the way, would leave one of the two unaffected either way round.
  FakeAgentHost first_host_impl;
  FakeAgentHost second_host_impl;
  mojo::Receiver<mojom::AgentHost> first_host_receiver(
      &first_host_impl, std::move(delegate_.bind_agent_host_calls()[0].host));
  mojo::Receiver<mojom::AgentHost> second_host_receiver(
      &second_host_impl, std::move(delegate_.bind_agent_host_calls()[1].host));
  first_agent.FlushHost();
  second_agent.FlushHost();

  EXPECT_TRUE(first_agent.host_connected());
  EXPECT_TRUE(second_agent.host_connected());
  EXPECT_FALSE(first_agent.host_closed());
  EXPECT_FALSE(second_agent.host_closed());

  // Same for the endpoints, in the other direction.
  mojo::Remote<mojom::AgentEndpoint> first_endpoint(
      std::move(delegate_.bind_agent_host_calls()[0].agent_endpoint));
  mojo::Remote<mojom::AgentEndpoint> second_endpoint(
      std::move(delegate_.bind_agent_host_calls()[1].agent_endpoint));
  first_endpoint.FlushForTesting();
  second_endpoint.FlushForTesting();

  EXPECT_TRUE(first_endpoint.is_connected());
  EXPECT_TRUE(second_endpoint.is_connected());
}

class AgentHostProviderImplInitializeResultTest
    : public AgentHostProviderImplTest,
      public testing::WithParamInterface<InitializeResultParam> {};

INSTANTIATE_TEST_SUITE_P(
    ,
    AgentHostProviderImplInitializeResultTest,
    testing::Values(
        InitializeResultParam{mojom::InitializeResult::kSuccess, "Success"},
        InitializeResultParam{mojom::InitializeResult::kNotIdentified,
                              "NotIdentified"},
        InitializeResultParam{mojom::InitializeResult::kRejected, "Rejected"},
        InitializeResultParam{mojom::InitializeResult::kInconclusive,
                              "Inconclusive"},
        InitializeResultParam{mojom::InitializeResult::kInvalidRequest,
                              "InvalidRequest"}),
    [](const testing::TestParamInfo<InitializeResultParam>& info) {
      return std::string(info.param.name);
    });

// Every outcome the delegate can produce must reach the agent unchanged.
TEST_P(AgentHostProviderImplInitializeResultTest,
       RelaysDelegateResultToClient) {
  delegate_.SetInitializeResult(GetParam().result);

  mojo::Remote<mojom::AgentHostProvider> client = ConnectClient();
  FakeAgentPeer agent;
  client->Initialize(mojo::PlatformHandle(),
                     agent.GetInitializeReplyCallback());

  EXPECT_EQ(GetParam().result, agent.WaitForInitializeReply());
}

class AgentHostProviderImplBindAgentHostResultTest
    : public AgentHostProviderImplTest,
      public testing::WithParamInterface<BindAgentHostResultParam> {};

INSTANTIATE_TEST_SUITE_P(
    ,
    AgentHostProviderImplBindAgentHostResultTest,
    testing::Values(BindAgentHostResultParam{mojom::BindHostResult::kSuccess,
                                             "Success"},
                    BindAgentHostResultParam{
                        mojom::BindHostResult::kUninitialized, "Uninitialized"},
                    BindAgentHostResultParam{
                        mojom::BindHostResult::kAlreadyBound, "AlreadyBound"}),
    [](const testing::TestParamInfo<BindAgentHostResultParam>& info) {
      return std::string(info.param.name);
    });

TEST_P(AgentHostProviderImplBindAgentHostResultTest,
       RelaysDelegateResultToClient) {
  delegate_.SetBindAgentHostResult(GetParam().result);

  mojo::Remote<mojom::AgentHostProvider> client = ConnectClient();
  FakeAgentPeer agent;
  client->BindAgentHost(agent.BindEndpoint(), agent.BindHost(),
                        agent.GetBindAgentHostReplyCallback());

  EXPECT_EQ(GetParam().result, agent.WaitForBindAgentHostReply());
}

TEST(AgentHostProviderImplDeathTest, NullDelegateChecks) {
  EXPECT_CHECK_DEATH({ AgentHostProviderImpl provider(nullptr); });
}

}  // namespace brave_vpn::v2
