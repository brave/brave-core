/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_vpn/app/v2/agent/helper_client.h"

#include <memory>
#include <optional>
#include <utility>

#include "base/check.h"
#include "base/functional/bind.h"
#include "base/memory/ptr_util.h"
#include "base/sequence_checker.h"
#include "brave/components/brave_vpn/app/v2/shared/helper_utils.h"
#include "brave/components/brave_vpn/common/v2/server_process_identity.h"
#include "build/build_config.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"

namespace brave_vpn::v2 {
namespace {
// The helper's name is fixed, so it always resolves.
std::optional<mojo::NamedPlatformChannel::ServerName> GetServerName() {
  return GetHelperServerName();
}
}  // namespace

HelperClient::HelperClient(mojom::AgentEndpoint* agent_endpoint)
    : HelperClient(agent_endpoint,
                   base::BindRepeating(&GetServerName),
                   base::BindRepeating(&HelperClient::ConnectToHelperServer)) {}

HelperClient::HelperClient(mojom::AgentEndpoint* agent_endpoint,
                           ServerNameProvider server_name_provider,
                           Connector connector,
                           const base::TickClock* tick_clock)
    : ClientBase(std::move(server_name_provider),
                 std::move(connector),
                 tick_clock),
      endpoint_receiver_(agent_endpoint) {
  CHECK(agent_endpoint);
}

HelperClient::~HelperClient() = default;

// static
std::unique_ptr<HelperClient> HelperClient::CreateForTesting(  // IN-TEST
    mojom::AgentEndpoint* agent_endpoint,
    ServerNameProvider server_name_provider,
    Connector connector,
    const base::TickClock* tick_clock) {
  return base::WrapUnique(new HelperClient(agent_endpoint,
                                           std::move(server_name_provider),
                                           std::move(connector), tick_clock));
}

mojom::AgentHost* HelperClient::agent_host() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  // The host pipe is bound before the handshake completes, so gate on the state
  // rather than on the remote: sending to an unauthenticated host would just be
  // queued into a pipe the helper is about to close.
  return state() == State::kConnected ? host_.get() : nullptr;
}

void HelperClient::AddObserver(Observer* observer) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  observers_.AddObserver(observer);
}

void HelperClient::RemoveObserver(Observer* observer) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  observers_.RemoveObserver(observer);
}

// static
std::optional<HelperClient::Transport> HelperClient::ConnectToHelperServer(
    const mojo::NamedPlatformChannel::ServerName& server_name) {
  mojo::NamedPlatformChannel::Options options;
  options.server_name = server_name;
#if BUILDFLAG(IS_WIN)
  options.pipe_name_type = kHelperPipeNameType;
  // Mojo refuses a server at a lower integrity level than the agent's, and the
  // client then treats it as unreachable. A same-user squatter passes this;
  // the privileged-account check in ClientBase is what rejects it.
  options.verify_server_privilege = true;
#endif  // BUILDFLAG(IS_WIN)
  return ConnectToServer(
      options, ServerProcessIdentity::AccountScope::kPrivilegedAccount);
}

void HelperClient::BindProviderAndInitialize(
    mojo::ScopedMessagePipeHandle pipe,
    mojo::PlatformHandle identity_channel,
    InitializeCallback callback) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  // Agent and helper ship together, so Initialize() carries no protocol
  // version, and the interface version is 0: no [MinVersion]-based versioning.
  provider_.Bind(mojo::PendingRemote<mojom::AgentHostProvider>(std::move(pipe),
                                                               /*version=*/0));
  provider_.set_disconnect_handler(GetProviderDisconnectHandler());
  provider_->Initialize(std::move(identity_channel), std::move(callback));
}

void HelperClient::BindHost(BindHostCallback callback) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  CHECK(!endpoint_receiver_.is_bound());
  mojo::PendingRemote<mojom::AgentEndpoint> endpoint_remote =
      endpoint_receiver_.BindNewPipeAndPassRemote();
  endpoint_receiver_.set_disconnect_handler(
      GetSessionPipeDisconnectHandler("endpoint pipe closed"));

  // The endpoint has a pipe of its own, so Mojo does not order the helper's
  // first calls on it against the BindAgentHost() reply. Held until that reply
  // is in.
  endpoint_receiver_.Pause();

  mojo::PendingReceiver<mojom::AgentHost> host_receiver =
      host_.BindNewPipeAndPassReceiver();
  host_.set_disconnect_handler(
      GetSessionPipeDisconnectHandler("host pipe closed"));
  provider_->BindAgentHost(std::move(endpoint_remote), std::move(host_receiver),
                           std::move(callback));
}

void HelperClient::ResumeSession() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  endpoint_receiver_.Resume();
}

void HelperClient::ResetSessionPipes() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  host_.reset();
  endpoint_receiver_.reset();
}

void HelperClient::ResetProvider() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  provider_.reset();
}

void HelperClient::OnServerConnected() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  observers_.Notify(&Observer::OnHelperConnected);
}

void HelperClient::OnServerSessionStable() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  observers_.Notify(&Observer::OnHelperSessionStable);
}

void HelperClient::OnServerDisconnected() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  observers_.Notify(&Observer::OnHelperDisconnected);
}

void HelperClient::OnServerNotRunning() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  observers_.Notify(&Observer::OnHelperNotRunning);
}

void HelperClient::OnServerConnectionFailed(Error error) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  observers_.Notify(&Observer::OnHelperConnectionFailed, error);
}

}  // namespace brave_vpn::v2
