/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_vpn/app/v2/helper/agent_registry.h"

#include <memory>
#include <utility>

#include "base/functional/bind.h"
#include "base/memory/ptr_util.h"
#include "brave/components/brave_vpn/app/v2/helper/agent_host_impl.h"
#include "brave/components/brave_vpn/app/v2/shared/client_process_identity.h"
#include "build/build_config.h"
#include "components/named_mojo_ipc_server/endpoint_options.h"
#include "components/named_mojo_ipc_server/named_mojo_ipc_server.h"

namespace brave_vpn::v2 {
namespace {
// Agents run as whichever user is logged in, in that user's session.
constexpr ClientProcessIdentity::UserScope kIdentityUserScope =
    ClientProcessIdentity::UserScope::kAnyUser;

named_mojo_ipc_server::EndpointOptions GetEndpointOptions(
    mojo::NamedPlatformChannel::ServerName server_name) {
  named_mojo_ipc_server::EndpointOptions endpoint_options(
      std::move(server_name),
      named_mojo_ipc_server::EndpointOptions::kUseIsolatedConnection);
#if BUILDFLAG(IS_WIN)
  // ClientProcessIdentity pins the peer by the pid the pipe reports.
  endpoint_options.include_peer_process_info = true;
#endif  // BUILDFLAG(IS_WIN)
  return endpoint_options;
}
}  // namespace

AgentRegistry::AgentRegistry(mojo::NamedPlatformChannel::ServerName server_name)
    : ClientRegistryBase(
          std::make_unique<named_mojo_ipc_server::NamedMojoIpcServer<
              brave_vpn::mojom::AgentHostProvider>>(
              GetEndpointOptions(std::move(server_name)),
              base::BindRepeating(&AgentRegistry::OnAgentConnecting,
                                  base::Unretained(this))),
          kIdentityUserScope) {
  StartHostServer();
}

AgentRegistry::AgentRegistry(
    std::unique_ptr<named_mojo_ipc_server::IpcServer> host_server)
    : ClientRegistryBase(std::move(host_server), kIdentityUserScope) {
  StartHostServer();
}

AgentRegistry::~AgentRegistry() {
  // |host_provider_| goes away before the base, and must outlive the server.
  StopHostServer();
}

// static
std::unique_ptr<AgentRegistry> AgentRegistry::CreateForTesting(  // IN-TEST
    std::unique_ptr<named_mojo_ipc_server::IpcServer> host_server) {
  return base::WrapUnique(new AgentRegistry(std::move(host_server)));
}

brave_vpn::mojom::AgentHostProvider* AgentRegistry::OnAgentConnecting(
    const named_mojo_ipc_server::ConnectionInfo& info) {
  if (!AcceptClient(info)) {
    return nullptr;
  }
  return &host_provider_;
}

void AgentRegistry::InitializeAgent(
    mojo::PlatformHandle identity_channel,
    base::OnceCallback<void(mojom::InitializeResult)> callback) {
  InitializeClient(
      std::move(identity_channel),
      // Agent and helper ship together, so there is no version to settle.
      [] { return true; }, std::move(callback));
}

void AgentRegistry::BindAgentHost(
    mojo::PendingRemote<mojom::AgentEndpoint> agent_endpoint,
    mojo::PendingReceiver<mojom::AgentHost> host,
    base::OnceCallback<void(mojom::BindHostResult)> callback) {
  BindClientHost(
      [&](base::OnceClosure disconnect_handler) {
        return std::make_unique<AgentHostImpl>(std::move(agent_endpoint),
                                               std::move(host),
                                               std::move(disconnect_handler));
      },
      std::move(callback));
}

}  // namespace brave_vpn::v2
