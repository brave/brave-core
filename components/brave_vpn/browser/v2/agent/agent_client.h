/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_VPN_BROWSER_V2_AGENT_AGENT_CLIENT_H_
#define BRAVE_COMPONENTS_BRAVE_VPN_BROWSER_V2_AGENT_AGENT_CLIENT_H_

#include <memory>
#include <optional>
#include <string_view>

#include "base/observer_list.h"
#include "base/observer_list_types.h"
#include "base/time/tick_clock.h"
#include "brave/components/brave_vpn/common/buildflags/buildflags.h"
#include "brave/components/brave_vpn/common/mojom/browser_agent.mojom.h"
#include "brave/components/brave_vpn/common/v2/client_base.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "mojo/public/cpp/platform/named_platform_channel.h"
#include "mojo/public/cpp/platform/platform_handle.h"
#include "mojo/public/cpp/system/message_pipe.h"

static_assert(BUILDFLAG(ENABLE_BRAVE_VPN_V2_APPS));

namespace brave_vpn::v2 {

// The browser end of the browser to agent contract: owns the single connection
// a VPN keyed service has to the user's agent, drives the handshake, and hands
// out the authenticated BrowserHost once the agent accepts.
//
// Owned per eligible profile, by a VPN keyed service, and constructed on that
// service's sequence; every method must then be called on that sequence.
// Several instances per browser process is the expected arrangement: the agent
// keys sessions by connection, so each profile gets its own connection,
// handshake, and API surface, and the agent is what reconciles them.
//
// There is one agent per user and many clients per agent - every eligible
// profile of every browser instance the user has open - so from here the agent
// looks like a shared service that may not be running yet and may go away at
// any time.
class AgentClient final : public ClientBase {
 public:
  class Observer : public base::CheckedObserver {
   public:
    // The handshake succeeded; browser host is now usable.
    virtual void OnAgentConnected() {}
    // The session has lasted long enough to count as working. Distinct from
    // OnAgentConnected, which an agent that crashes on startup reaches on every
    // cycle.
    virtual void OnAgentSessionStable() {}
    // A previously connected session went away. Any browser host pointer handed
    // out earlier is dangling from here on.
    virtual void OnAgentDisconnected() {}
    // The agent is not reachable at all, and the client will retry on its own,
    // while the observing code can start (or restart) the agent.
    virtual void OnAgentNotRunning() {}
    // Connecting has failed in a way worth telling a customer about: either
    // retrying cannot change it, or retrying has been going on long enough
    // that it clearly is not working. Notified once per run of failures, and
    // again only when the answer escalates to one retrying cannot change.
    virtual void OnAgentConnectionFailed(Error error) {}
  };

  static std::string_view ErrorToString(Error error);

  // The agent calls into the browser through the |browser_endpoint|. It must
  // outlive this object; it's called on this object's sequence and only while a
  // session is up: nothing arrives before observers got OnAgentConnected(), and
  // nothing after they got OnAgentDisconnected(). Whatever the agent sends
  // ahead of the handshake completing is held back until then, not dropped.
  explicit AgentClient(mojom::BrowserEndpoint* browser_endpoint);

  ~AgentClient() override;

  AgentClient(const AgentClient&) = delete;
  AgentClient& operator=(const AgentClient&) = delete;

  // The test seam lets a fake agent be reached without a real socket or pipe.
  // |tick_clock| overrides the backoff's clock; tests using MOCK_TIME must pass
  // TaskEnvironment's mock tick clock, or the retry paths will not advance.
  static std::unique_ptr<AgentClient> CreateForTesting(
      mojom::BrowserEndpoint* browser_endpoint,
      ServerNameProvider server_name_provider,
      Connector connector,
      const base::TickClock* tick_clock);

  // The authenticated surface, or nullptr unless state() is "connected". Use it
  // and drop it within the same task: it is invalidated by disconnection, which
  // observers learn about through OnAgentDisconnected().
  mojom::BrowserHost* browser_host();

  void AddObserver(Observer* observer);
  void RemoveObserver(Observer* observer);

 private:
  AgentClient(mojom::BrowserEndpoint* browser_endpoint,
              ServerNameProvider server_name_provider,
              Connector connector,
              const base::TickClock* tick_clock = nullptr);

  // Connects to the agent's endpoint. The agent runs as the user it serves, so
  // it is held to no particular account.
  static std::optional<Transport> ConnectToAgentServer(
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

  mojo::Remote<mojom::BrowserHostProvider> provider_;
  mojo::Remote<mojom::BrowserHost> host_;
  mojo::Receiver<mojom::BrowserEndpoint> endpoint_receiver_;
  base::ObserverList<Observer> observers_;
};

}  // namespace brave_vpn::v2

#endif  // BRAVE_COMPONENTS_BRAVE_VPN_BROWSER_V2_AGENT_AGENT_CLIENT_H_
