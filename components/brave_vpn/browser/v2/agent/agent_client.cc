/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_vpn/browser/v2/agent/agent_client.h"

#include <memory>
#include <optional>
#include <string_view>
#include <utility>

#include "base/check.h"
#include "base/functional/bind.h"
#include "base/memory/ptr_util.h"
#include "base/sequence_checker.h"
#include "brave/components/brave_vpn/common/v2/agent_utils.h"
#include "brave/components/brave_vpn/common/v2/server_process_identity.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"

namespace brave_vpn::v2 {

// static
std::string_view AgentClient::ErrorToString(Error error) {
  switch (error) {
    case Error::kServerUnreachable:
      return "agent unreachable";
    case Error::kServerNotResponding:
      return "agent not responding";
    case Error::kServerUnstable:
      return "agent unstable";
    case Error::kClientUnverified:
      return "browser could not be verified";
    case Error::kClientRejected:
      return "browser rejected by the agent";
    case Error::kNoEndpoint:
    case Error::kUnexpectedBehavior:
      return ClientBase::ErrorToString(error);
  }
}

AgentClient::AgentClient(mojom::BrowserEndpoint* browser_endpoint)
    : AgentClient(browser_endpoint,
                  base::BindRepeating(&GetAgentServerName),
                  base::BindRepeating(&AgentClient::ConnectToAgentServer)) {}

AgentClient::AgentClient(mojom::BrowserEndpoint* browser_endpoint,
                         ServerNameProvider server_name_provider,
                         Connector connector,
                         const base::TickClock* tick_clock)
    : ClientBase(std::move(server_name_provider),
                 std::move(connector),
                 tick_clock),
      endpoint_receiver_(browser_endpoint) {
  CHECK(browser_endpoint);
}

AgentClient::~AgentClient() = default;

// static
std::unique_ptr<AgentClient> AgentClient::CreateForTesting(  // IN-TEST
    mojom::BrowserEndpoint* browser_endpoint,
    ServerNameProvider server_name_provider,
    Connector connector,
    const base::TickClock* tick_clock) {
  return base::WrapUnique(new AgentClient(browser_endpoint,
                                          std::move(server_name_provider),
                                          std::move(connector), tick_clock));
}

mojom::BrowserHost* AgentClient::browser_host() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  // The host pipe is bound before the handshake completes, so gate on the state
  // rather than on the remote: sending to an unauthenticated host would just be
  // queued into a pipe the agent is about to close.
  return state() == State::kConnected ? host_.get() : nullptr;
}

void AgentClient::AddObserver(Observer* observer) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  observers_.AddObserver(observer);
}

void AgentClient::RemoveObserver(Observer* observer) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  observers_.RemoveObserver(observer);
}

// static
std::optional<AgentClient::Transport> AgentClient::ConnectToAgentServer(
    const mojo::NamedPlatformChannel::ServerName& server_name) {
  mojo::NamedPlatformChannel::Options options;
  options.server_name = server_name;
  return ConnectToServer(options,
                         ServerProcessIdentity::AccountScope::kAnyAccount);
}

void AgentClient::BindProviderAndInitialize(
    mojo::ScopedMessagePipeHandle pipe,
    mojo::PlatformHandle identity_channel,
    InitializeCallback callback) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  // The pipe the transport was established on is what the agent bound its
  // BrowserHostProvider to. Dropping it later drops the transport with it. Pass
  // 0 as version as we don't support [MinVersion]-based versioning yet.
  provider_.Bind(mojo::PendingRemote<mojom::BrowserHostProvider>(
      std::move(pipe), /*version=*/0));
  provider_.set_disconnect_handler(GetProviderDisconnectHandler());
  provider_->Initialize(mojom::kProtocolVersion, std::move(identity_channel),
                        std::move(callback));
}

void AgentClient::BindHost(BindHostCallback callback) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  CHECK(!endpoint_receiver_.is_bound());
  mojo::PendingRemote<mojom::BrowserEndpoint> endpoint_remote =
      endpoint_receiver_.BindNewPipeAndPassRemote();
  endpoint_receiver_.set_disconnect_handler(
      GetSessionPipeDisconnectHandler("endpoint pipe closed"));

  // The endpoint has a pipe of its own, so Mojo does not order the agent's
  // first calls on it against the BindBrowserHost() reply on the provider's.
  // Hold them until that reply is in: the implementation then never hears from
  // a session observers were not told about, which includes one that fails to
  // finish the handshake. A paused receiver does not notice its pipe closing
  // either; that surfaces when it is resumed.
  endpoint_receiver_.Pause();

  mojo::PendingReceiver<mojom::BrowserHost> host_receiver =
      host_.BindNewPipeAndPassReceiver();
  host_.set_disconnect_handler(
      GetSessionPipeDisconnectHandler("host pipe closed"));
  provider_->BindBrowserHost(std::move(endpoint_remote),
                             std::move(host_receiver), std::move(callback));
}

void AgentClient::ResumeSession() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  endpoint_receiver_.Resume();
}

void AgentClient::ResetSessionPipes() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  host_.reset();
  endpoint_receiver_.reset();
}

void AgentClient::ResetProvider() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  provider_.reset();
}

void AgentClient::OnServerConnected() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  observers_.Notify(&Observer::OnAgentConnected);
}

void AgentClient::OnServerSessionStable() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  observers_.Notify(&Observer::OnAgentSessionStable);
}

void AgentClient::OnServerDisconnected() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  observers_.Notify(&Observer::OnAgentDisconnected);
}

void AgentClient::OnServerNotRunning() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  observers_.Notify(&Observer::OnAgentNotRunning);
}

void AgentClient::OnServerConnectionFailed(ClientBase::Error error) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  observers_.Notify(&Observer::OnAgentConnectionFailed, error);
}

}  // namespace brave_vpn::v2
