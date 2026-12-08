/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_vpn/app/v2/helper/agent_registry.h"

#include <memory>
#include <utility>

#include "base/functional/bind.h"
#include "base/memory/ptr_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/bind_post_task.h"
#include "brave/components/brave_vpn/app/v2/helper/agent_host_impl.h"
#include "brave/components/brave_vpn/app/v2/shared/client_process_identity.h"
#include "brave/components/brave_vpn/app/v2/shared/helper_utils.h"
#include "build/build_config.h"
#include "components/named_mojo_ipc_server/endpoint_options.h"
#include "components/named_mojo_ipc_server/named_mojo_ipc_server.h"
#include "mojo/public/cpp/system/invitation.h"
#include "third_party/abseil-cpp/absl/strings/str_format.h"

#if BUILDFLAG(IS_WIN)
#include <windows.h>
#endif  // BUILDFLAG(IS_WIN)

namespace brave_vpn::v2 {
namespace {
// Agents run as whichever user is logged in, in that user's session.
constexpr ClientProcessIdentity::UserScope kIdentityUserScope =
    ClientProcessIdentity::UserScope::kAnyUser;

#if BUILDFLAG(IS_WIN)
// What mojo's client asks for when it opens the pipe: read and write, minus
// FILE_CREATE_PIPE_INSTANCE, which GENERIC_WRITE includes.
constexpr DWORD kAgentPipeAccess =
    (FILE_GENERIC_READ | FILE_GENERIC_WRITE) & ~FILE_CREATE_PIPE_INSTANCE;
#endif  // BUILDFLAG(IS_WIN)
}  // namespace

AgentRegistry::AgentRegistry(mojo::NamedPlatformChannel::ServerName server_name)
    : ClientRegistryBase(
          std::make_unique<named_mojo_ipc_server::NamedMojoIpcServer<
              brave_vpn::mojom::AgentHostProvider>>(
              CreateEndpointOptions(std::move(server_name)),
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

// static
named_mojo_ipc_server::EndpointOptions AgentRegistry::CreateEndpointOptions(
    mojo::NamedPlatformChannel::ServerName server_name) {
  named_mojo_ipc_server::EndpointOptions endpoint_options(
      std::move(server_name),
      named_mojo_ipc_server::EndpointOptions::kUseIsolatedConnection,
      // Agents are less privileged: on Windows this stops one passing a handle
      // value it claims already belongs to the helper.
      MOJO_SEND_INVITATION_FLAG_UNTRUSTED_PROCESS);
#if BUILDFLAG(IS_WIN)
  endpoint_options.pipe_name_type = kHelperPipeNameType;
  // SYSTEM and Administrators have full access; interactive users may connect
  // but not create instances of the pipe, which would let them answer other
  // users' agents.
  endpoint_options.security_descriptor = base::ASCIIToWide(absl::StrFormat(
      "D:(A;;GA;;;SY)(A;;GA;;;BA)(A;;0x%x;;;IU)", kAgentPipeAccess));
  // ClientProcessIdentity pins the peer by the pid the pipe reports.
  endpoint_options.include_peer_process_info = true;
#elif BUILDFLAG(IS_LINUX)
  // The helper runs as root; the default would refuse every agent.
  endpoint_options.require_same_peer_user = false;
#endif  // BUILDFLAG(IS_WIN)
  return endpoint_options;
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
#if !BUILDFLAG(IS_MAC)
  // Only macOS uses the channel; anywhere else a handle here is one the helper
  // never asked for, so it is refused outright.
  if (identity_channel.is_valid()) {
    base::BindPostTaskToCurrentDefault(std::move(callback))
        .Run(mojom::InitializeResult::kInvalidRequest);
    return;
  }
#endif  // !BUILDFLAG(IS_MAC)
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
