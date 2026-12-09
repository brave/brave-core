/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_vpn/app/v2/agent/browser_registry.h"

#include <memory>
#include <string>
#include <utility>

#include "base/check.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/memory/ptr_util.h"
#include "base/strings/strcat.h"
#include "brave/components/brave_vpn/app/v2/agent/browser_host_impl.h"
#include "brave/components/brave_vpn/app/v2/shared/client_process_identity.h"
#include "build/build_config.h"
#include "components/named_mojo_ipc_server/endpoint_options.h"
#include "components/named_mojo_ipc_server/named_mojo_ipc_server.h"

#if BUILDFLAG(IS_WIN)
#include "base/win/win_util.h"
#endif  // BUILDFLAG(IS_WIN)

namespace brave_vpn::v2 {
namespace {
// Oldest contract the agent still speaks; mojom::kProtocolVersion is the
// newest. Bumped only when support for older browsers is deliberately dropped,
// which makes every such bump a compatibility break worth reviewing.
constexpr uint32_t kMinSupportedProtocolVersion = 1;

// Browsers run as the agent's own user, in its session.
constexpr ClientProcessIdentity::UserScope kIdentityUserScope =
    ClientProcessIdentity::UserScope::kSameUser;

named_mojo_ipc_server::EndpointOptions GetEndpointOptions(
    mojo::NamedPlatformChannel::ServerName server_name) {
  named_mojo_ipc_server::EndpointOptions endpoint_options(
      std::move(server_name),
      named_mojo_ipc_server::EndpointOptions::kUseIsolatedConnection);
#if BUILDFLAG(IS_WIN)
  std::wstring user_sid;
  CHECK(base::win::GetUserSidString(&user_sid));
  endpoint_options.security_descriptor =
      base::StrCat({L"D:(A;;GA;;;SY)(A;;GA;;;BA)(A;;GA;;;", user_sid, L")"});
  endpoint_options.include_peer_process_info = true;
#endif  // BUILDFLAG(IS_WIN)
  return endpoint_options;
}

bool IsProtocolVersionSupported(uint32_t protocol_version) {
  // Every version in [kMinSupportedProtocolVersion, kProtocolVersion] is
  // accepted, so a browser and agent from different updates still interoperate.
  // A browser newer than this agent is refused, because it would go on to call
  // methods this build does not implement.
  if (protocol_version < kMinSupportedProtocolVersion ||
      protocol_version > mojom::kProtocolVersion) {
    VLOG(1) << "Protocol version " << protocol_version
            << " outside supported range [" << kMinSupportedProtocolVersion
            << ", " << mojom::kProtocolVersion << "]";
    return false;
  }
  return true;
}
}  // namespace

BrowserRegistry::BrowserRegistry(
    ConnectionManager& connection_manager,
    mojo::NamedPlatformChannel::ServerName server_name)
    : ClientRegistryBase(
          std::make_unique<named_mojo_ipc_server::NamedMojoIpcServer<
              brave_vpn::mojom::BrowserHostProvider>>(
              GetEndpointOptions(std::move(server_name)),
              base::BindRepeating(&BrowserRegistry::OnBrowserConnecting,
                                  base::Unretained(this))),
          kIdentityUserScope),
      connection_manager_(connection_manager) {
  StartHostServer();
}

BrowserRegistry::BrowserRegistry(
    ConnectionManager& connection_manager,
    std::unique_ptr<named_mojo_ipc_server::IpcServer> host_server)
    : ClientRegistryBase(std::move(host_server), kIdentityUserScope),
      connection_manager_(connection_manager) {
  StartHostServer();
}

BrowserRegistry::~BrowserRegistry() {
  // |host_provider_| goes away before the base, and must outlive the server.
  StopHostServer();
}

// static
std::unique_ptr<BrowserRegistry> BrowserRegistry::CreateForTesting(  // IN-TEST
    ConnectionManager& connection_manager,
    std::unique_ptr<named_mojo_ipc_server::IpcServer> host_server) {
  return base::WrapUnique(
      new BrowserRegistry(connection_manager, std::move(host_server)));
}

brave_vpn::mojom::BrowserHostProvider* BrowserRegistry::OnBrowserConnecting(
    const named_mojo_ipc_server::ConnectionInfo& info) {
  if (!AcceptClient(info)) {
    return nullptr;
  }
  return &host_provider_;
}

void BrowserRegistry::InitializeBrowser(
    uint32_t protocol_version,
    mojo::PlatformHandle identity_channel,
    base::OnceCallback<void(mojom::InitializeResult)> callback) {
  InitializeClient(
      std::move(identity_channel),
      [protocol_version] {
        return IsProtocolVersionSupported(protocol_version);
      },
      std::move(callback));
}

void BrowserRegistry::BindBrowserHost(
    mojo::PendingRemote<mojom::BrowserEndpoint> browser_endpoint,
    mojo::PendingReceiver<mojom::BrowserHost> host,
    base::OnceCallback<void(mojom::BindHostResult)> callback) {
  BindClientHost(
      [&](base::OnceClosure disconnect_handler) {
        return std::make_unique<BrowserHostImpl>(
            *connection_manager_, std::move(browser_endpoint), std::move(host),
            std::move(disconnect_handler));
      },
      std::move(callback));
}

}  // namespace brave_vpn::v2
