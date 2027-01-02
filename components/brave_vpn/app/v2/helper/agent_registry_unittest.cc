/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_vpn/app/v2/helper/agent_registry.h"

#include <memory>
#include <utility>
#include <variant>

#include "base/test/task_environment.h"
#include "brave/components/brave_vpn/app/v2/helper/test/fake_agent_peer.h"
#include "brave/components/brave_vpn/app/v2/shared/client_process_identity.h"
#include "brave/components/brave_vpn/app/v2/shared/test/client_registry_test_environment.h"
#include "brave/components/brave_vpn/common/mojom/agent_helper.mojom.h"
#include "build/build_config.h"
#include "components/named_mojo_ipc_server/endpoint_options.h"
#include "mojo/public/cpp/bindings/receiver_set.h"
#include "mojo/public/cpp/platform/named_platform_channel.h"
#include "mojo/public/cpp/platform/platform_handle.h"
#include "mojo/public/cpp/system/invitation.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace brave_vpn::v2 {

// Covers what AgentRegistry adds to ClientRegistryBase: the provider it serves,
// the user scope it captures under, and the AgentHost sessions it makes. The
// connection and authentication policy is covered by ClientRegistryBaseTest.
class AgentRegistryTest : public testing::Test {
 protected:
  AgentRegistryTest() {
    registry_ = AgentRegistry::CreateForTesting(
        registry_test_environment_.CreateServer());
  }

  mojo::ReceiverId NextConnectionId() {
    return registry_test_environment_.NextConnectionId();
  }

  brave_vpn::mojom::AgentHostProvider* CallOnAgentConnecting() {
    return registry_->OnAgentConnecting(
        registry_test_environment_.current_connection_info());
  }

  // Accepts and initializes |connection|, so it may ask for a host.
  mojom::InitializeResult Initialize(
      FakeAgentPeer& agent,
      mojo::ReceiverId connection,
      mojo::PlatformHandle identity_channel = mojo::PlatformHandle()) {
    registry_test_environment_.SetDispatchingConnection(
        connection,
        ClientRegistryTestEnvironment::PidForConnection(connection));
    EXPECT_TRUE(CallOnAgentConnecting());
    registry_->InitializeAgent(std::move(identity_channel),
                               agent.GetInitializeReplyCallback());
    return agent.WaitForInitializeReply();
  }

  mojom::BindHostResult BindAgentHost(FakeAgentPeer& agent,
                                      mojo::ReceiverId connection) {
    registry_test_environment_.SetDispatchingConnection(connection);
    registry_->BindAgentHost(agent.BindEndpoint(), agent.BindHost(),
                             agent.GetBindHostReplyCallback());
    return agent.WaitForBindHostReply();
  }

  base::test::TaskEnvironment task_environment_;
  ClientRegistryTestEnvironment registry_test_environment_{
      ClientProcessIdentity::UserScope::kAnyUser};
  std::unique_ptr<AgentRegistry> registry_;
};

TEST_F(AgentRegistryTest, StartsServingOnConstruction) {
  EXPECT_TRUE(registry_test_environment_.server_state().is_server_started);
  EXPECT_TRUE(registry_test_environment_.server_state().disconnect_handler);
}

TEST_F(AgentRegistryTest, AcceptsAgentAndBindsItsHost) {
  const mojo::ReceiverId connection = NextConnectionId();
  FakeAgentPeer agent;
  ASSERT_EQ(mojom::InitializeResult::kSuccess, Initialize(agent, connection));

  EXPECT_EQ(mojom::BindHostResult::kSuccess, BindAgentHost(agent, connection));

  // The host pipe answering a round trip proves it was bound, not just that the
  // reply said so.
  agent.FlushHost();
  EXPECT_TRUE(agent.host_connected());
}

// Returning null from the accept callback is what refuses the connection.
TEST_F(AgentRegistryTest, RefusesConnectionWhosePeerCannotBeCaptured) {
  registry_test_environment_.set_capture_fails(true);
  registry_test_environment_.SetDispatchingConnection(NextConnectionId());
  EXPECT_FALSE(CallOnAgentConnecting());
}

TEST_F(AgentRegistryTest, DroppingHostEndsSessionAndAllowsRebinding) {
  const mojo::ReceiverId connection = NextConnectionId();
  FakeAgentPeer first;
  ASSERT_EQ(mojom::InitializeResult::kSuccess, Initialize(first, connection));
  ASSERT_EQ(mojom::BindHostResult::kSuccess, BindAgentHost(first, connection));
  first.WatchEndpoint();

  first.DropHost();

  // Tearing the session down closes the endpoint the helper was calling back
  // on.
  EXPECT_TRUE(first.WaitForEndpointClosed());

  // The connection itself is still up, so it may bind again.
  FakeAgentPeer second;
  EXPECT_EQ(mojom::BindHostResult::kSuccess, BindAgentHost(second, connection));
}

TEST_F(AgentRegistryTest, DroppingEndpointEndsSessionAndAllowsRebinding) {
  const mojo::ReceiverId connection = NextConnectionId();
  FakeAgentPeer first;
  ASSERT_EQ(mojom::InitializeResult::kSuccess, Initialize(first, connection));
  ASSERT_EQ(mojom::BindHostResult::kSuccess, BindAgentHost(first, connection));
  first.WatchHost();

  first.DropEndpoint();

  EXPECT_TRUE(first.WaitForHostClosed());

  FakeAgentPeer second;
  EXPECT_EQ(mojom::BindHostResult::kSuccess, BindAgentHost(second, connection));
}

// Shutdown tears down live sessions, which is how an agent learns the helper is
// gone rather than being left with a host that answers nothing.
TEST_F(AgentRegistryTest, DestroyedWithLiveSessionClosesIt) {
  const mojo::ReceiverId connection = NextConnectionId();
  FakeAgentPeer agent;
  ASSERT_EQ(mojom::InitializeResult::kSuccess, Initialize(agent, connection));
  ASSERT_EQ(mojom::BindHostResult::kSuccess, BindAgentHost(agent, connection));
  agent.WatchEndpoint();

  registry_.reset();

  EXPECT_TRUE(agent.WaitForEndpointClosed());
}

// Agents are less privileged than the helper, so they must not be able to pass
// it handles they do not own.
TEST(AgentRegistryEndpointOptionsTest, TreatsAgentsAsUntrusted) {
  const named_mojo_ipc_server::EndpointOptions options =
      AgentRegistry::CreateEndpointOptions(
          mojo::NamedPlatformChannel::ServerNameFromUTF8("test"));

  EXPECT_TRUE(std::holds_alternative<std::monostate>(options.message_pipe_id));
  EXPECT_TRUE(options.extra_send_invitation_flags &
              MOJO_SEND_INVITATION_FLAG_UNTRUSTED_PROCESS);
}

#if !BUILDFLAG(IS_MAC)
// Only macOS uses the identity channel. Anywhere else a handle there is one the
// helper never asked for, so the call is refused rather than the handle taken.
TEST_F(AgentRegistryTest, RefusesIdentityChannelOutsideMac) {
  const mojo::ReceiverId connection = NextConnectionId();
  FakeAgentPeer agent;
  EXPECT_EQ(mojom::InitializeResult::kInvalidRequest,
            Initialize(agent, connection, agent.BindIdentityChannel()));

  // The refusal leaves nothing behind: the same connection can still initialize
  // without a channel.
  FakeAgentPeer retry;
  EXPECT_EQ(mojom::InitializeResult::kSuccess, Initialize(retry, connection));
}

#if BUILDFLAG(IS_WIN)

TEST(AgentRegistryEndpointOptionsTest, UsesAdminProtectedPipeName) {
  const named_mojo_ipc_server::EndpointOptions options =
      AgentRegistry::CreateEndpointOptions(
          mojo::NamedPlatformChannel::ServerNameFromUTF8("test"));

  EXPECT_EQ(mojo::NamedPlatformChannel::PipeNameType::kAdminProtected,
            options.pipe_name_type);
  EXPECT_TRUE(options.include_peer_process_info);
}

#elif BUILDFLAG(IS_LINUX)

// The helper runs as root, so keeping the default would refuse every agent.
TEST(AgentRegistryEndpointOptionsTest, AcceptsAgentsOfOtherUsers) {
  const named_mojo_ipc_server::EndpointOptions options =
      AgentRegistry::CreateEndpointOptions(
          mojo::NamedPlatformChannel::ServerNameFromUTF8("test"));

  EXPECT_FALSE(options.require_same_peer_user);
}
#endif  // BUILDFLAG(IS_WIN)
#endif  // !BUILDFLAG(IS_MAC)

}  // namespace brave_vpn::v2
