/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_AGENT_BROWSER_REGISTRY_H_
#define BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_AGENT_BROWSER_REGISTRY_H_

#include <stdint.h>

#include <memory>

#include "base/functional/callback.h"
#include "base/memory/raw_ref.h"
#include "brave/components/brave_vpn/app/v2/agent/browser_host_provider_impl.h"
#include "brave/components/brave_vpn/app/v2/shared/client_registry_base.h"
#include "brave/components/brave_vpn/common/mojom/browser_agent.mojom.h"
#include "components/named_mojo_ipc_server/connection_info.h"
#include "components/named_mojo_ipc_server/ipc_server.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/platform/named_platform_channel.h"
#include "mojo/public/cpp/platform/platform_handle.h"

namespace brave_vpn::v2 {

class ConnectionManager;

// Owns the IPC server and every browser to agent connection on it, plus the
// authentication policy the unauthenticated surface delegates to. Sessions
// are keyed by the BrowserHostProvider receiver id, which identifies the
// connection: one authenticated BrowserHost per connection at a time. The
// ConnectionManager is shared by every BrowserHost this registry creates and
// must outlive it. ClientRegistryBase holds the connection and authentication
// state.
class BrowserRegistry : public ClientRegistryBase,
                        public BrowserHostProviderImpl::Delegate {
 public:
  BrowserRegistry(ConnectionManager& connection_manager,
                  mojo::NamedPlatformChannel::ServerName server_name);
  ~BrowserRegistry() override;

  BrowserRegistry(const BrowserRegistry&) = delete;
  BrowserRegistry& operator=(const BrowserRegistry&) = delete;

  // Takes the IPC server directly, so a test can choose connection ids and
  // report disconnects without a real endpoint.
  static std::unique_ptr<BrowserRegistry> CreateForTesting(
      ConnectionManager& connection_manager,
      std::unique_ptr<named_mojo_ipc_server::IpcServer> host_server);

 private:
  friend class BrowserRegistryTest;

  BrowserRegistry(
      ConnectionManager& connection_manager,
      std::unique_ptr<named_mojo_ipc_server::IpcServer> host_server);

  // Accept-time policy: cheap, non-blocking checks only; nullptr refuses the
  // connection.
  brave_vpn::mojom::BrowserHostProvider* OnBrowserConnecting(
      const named_mojo_ipc_server::ConnectionInfo& info);

  // BrowserHostProviderImpl::Delegate:
  void InitializeBrowser(
      uint32_t protocol_version,
      mojo::PlatformHandle identity_channel,
      base::OnceCallback<void(mojom::InitializeResult)> callback) override;

  void BindBrowserHost(
      mojo::PendingRemote<mojom::BrowserEndpoint> browser_endpoint,
      mojo::PendingReceiver<mojom::BrowserHost> host,
      base::OnceCallback<void(mojom::BindHostResult)> callback) override;

  const raw_ref<ConnectionManager> connection_manager_;

  // Shared by every connection: the IPC server hands the same instance to each
  // one, so it must outlive the host server.
  BrowserHostProviderImpl host_provider_{this};
};

}  // namespace brave_vpn::v2

#endif  // BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_AGENT_BROWSER_REGISTRY_H_
