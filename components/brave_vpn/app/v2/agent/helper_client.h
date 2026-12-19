/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_AGENT_HELPER_CLIENT_H_
#define BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_AGENT_HELPER_CLIENT_H_

#include <memory>
#include <optional>

#include "base/observer_list.h"
#include "base/observer_list_types.h"
#include "base/time/tick_clock.h"
#include "brave/components/brave_vpn/common/mojom/agent_helper.mojom.h"
#include "brave/components/brave_vpn/common/v2/client_base.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "mojo/public/cpp/platform/named_platform_channel.h"
#include "mojo/public/cpp/platform/platform_handle.h"
#include "mojo/public/cpp/system/message_pipe.h"

namespace brave_vpn::v2 {

// The agent end of the agent to helper contract: owns the agent's connection to
// the helper, drives the handshake, and hands out the authenticated AgentHost
// once the helper accepts. A helper that does not run as a privileged account
// fails verification.
class HelperClient final : public ClientBase {
 public:
  class Observer : public base::CheckedObserver {
   public:
    // The handshake succeeded; agent host is now usable.
    virtual void OnHelperConnected() {}
    // The session has lasted long enough to count as working. Distinct from
    // OnHelperConnected, which a helper that crashes on startup reaches on
    // every cycle.
    virtual void OnHelperSessionStable() {}
    // A previously connected session went away. Any agent host pointer handed
    // out earlier is dangling from here on.
    virtual void OnHelperDisconnected() {}
    // The helper is not reachable at all. The client retries on its own; the
    // agent cannot start a system service, so there is nothing else to do.
    virtual void OnHelperNotRunning() {}
    // Connecting has failed in a way retrying cannot change, or retrying has
    // been going on long enough that it clearly is not working. Notified once
    // per run of failures, and again only when the answer escalates to one
    // retrying cannot change.
    virtual void OnHelperConnectionFailed(Error error) {}
  };

  // The helper calls into the agent through |agent_endpoint|. It must outlive
  // this object; it's called on this object's sequence and only while a
  // session is up.
  explicit HelperClient(mojom::AgentEndpoint* agent_endpoint);

  ~HelperClient() override;

  HelperClient(const HelperClient&) = delete;
  HelperClient& operator=(const HelperClient&) = delete;

  // The test seam lets a fake helper be reached without a real socket or pipe.
  // |tick_clock| overrides the backoff's clock.
  static std::unique_ptr<HelperClient> CreateForTesting(
      mojom::AgentEndpoint* agent_endpoint,
      ServerNameProvider server_name_provider,
      Connector connector,
      const base::TickClock* tick_clock);

  // The authenticated surface, or nullptr unless state() is "connected". Use it
  // and drop it within the same task: it is invalidated by disconnection.
  mojom::AgentHost* agent_host();

  void AddObserver(Observer* observer);
  void RemoveObserver(Observer* observer);

 private:
  HelperClient(mojom::AgentEndpoint* agent_endpoint,
               ServerNameProvider server_name_provider,
               Connector connector,
               const base::TickClock* tick_clock = nullptr);

  // Connects to the helper's endpoint, holding the helper to a privileged
  // account.
  static std::optional<Transport> ConnectToHelperServer(
      const mojo::NamedPlatformChannel::ServerName& server_name);

  // ClientBase:
  void BindProviderAndInitialize(mojo::ScopedMessagePipeHandle pipe,
                                 mojo::PlatformHandle identity_channel,
                                 InitializeCallback callback) override;
  void BindHost(BindHostCallback callback) override;
  void ResumeSession() override;
  void ResetSessionPipes() override;
  void ResetProvider() override;
  void OnServerConnected() override;
  void OnServerSessionStable() override;
  void OnServerDisconnected() override;
  void OnServerNotRunning() override;
  void OnServerConnectionFailed(Error error) override;

  mojo::Remote<mojom::AgentHostProvider> provider_;
  mojo::Remote<mojom::AgentHost> host_;
  mojo::Receiver<mojom::AgentEndpoint> endpoint_receiver_;
  base::ObserverList<Observer> observers_;
};

}  // namespace brave_vpn::v2

#endif  // BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_AGENT_HELPER_CLIENT_H_
