/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_HELPER_AGENT_REGISTRY_H_
#define BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_HELPER_AGENT_REGISTRY_H_

#include <memory>

#include "base/functional/callback.h"
#include "brave/components/brave_vpn/app/v2/helper/agent_host_provider_impl.h"
#include "brave/components/brave_vpn/app/v2/shared/client_registry_base.h"
#include "brave/components/brave_vpn/common/mojom/agent_helper.mojom.h"
#include "components/named_mojo_ipc_server/connection_info.h"
#include "components/named_mojo_ipc_server/endpoint_options.h"
#include "components/named_mojo_ipc_server/ipc_server.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/platform/named_platform_channel.h"
#include "mojo/public/cpp/platform/platform_handle.h"

namespace brave_vpn::v2 {

// Owns the IPC server and every agent to helper connection on it, plus the
// authentication policy the unauthenticated surface delegates to. Sessions
// are keyed by the AgentHostProvider receiver id, which identifies the
// connection: one authenticated AgentHost per connection at a time.
// ClientRegistryBase holds the connection and authentication state.
class AgentRegistry : public ClientRegistryBase,
                      public AgentHostProviderImpl::Delegate {
 public:
  explicit AgentRegistry(mojo::NamedPlatformChannel::ServerName server_name);
  ~AgentRegistry() override;

  AgentRegistry(const AgentRegistry&) = delete;
  AgentRegistry& operator=(const AgentRegistry&) = delete;

  // Takes the IPC server directly, so a test can choose connection ids and
  // report disconnects without a real endpoint.
  static std::unique_ptr<AgentRegistry> CreateForTesting(
      std::unique_ptr<named_mojo_ipc_server::IpcServer> host_server);

  // Options for the helper's endpoint on |server_name|. Every agent on the
  // machine connects here, from any user, into a privileged process, so this is
  // where the endpoint is locked down.
  static named_mojo_ipc_server::EndpointOptions CreateEndpointOptions(
      mojo::NamedPlatformChannel::ServerName server_name);

 private:
  friend class AgentRegistryTest;

  explicit AgentRegistry(
      std::unique_ptr<named_mojo_ipc_server::IpcServer> host_server);

  // Accept-time policy: cheap, non-blocking checks only; nullptr refuses the
  // connection.
  brave_vpn::mojom::AgentHostProvider* OnAgentConnecting(
      const named_mojo_ipc_server::ConnectionInfo& info);

  // AgentHostProviderImpl::Delegate:
  void InitializeAgent(
      mojo::PlatformHandle identity_channel,
      base::OnceCallback<void(mojom::InitializeResult)> callback) override;

  void BindAgentHost(
      mojo::PendingRemote<mojom::AgentEndpoint> agent_endpoint,
      mojo::PendingReceiver<mojom::AgentHost> host,
      base::OnceCallback<void(mojom::BindHostResult)> callback) override;

  // Shared by every connection: the IPC server hands the same instance to each
  // one, so it must outlive the host server.
  AgentHostProviderImpl host_provider_{this};
};

}  // namespace brave_vpn::v2

#endif  // BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_HELPER_AGENT_REGISTRY_H_
