/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_vpn/app/v2/agent/test/fake_helper.h"

#include <memory>
#include <utility>

#include "base/functional/bind.h"
#include "base/location.h"
#include "brave/components/brave_vpn/common/mojom/handshake.mojom.h"
#include "brave/components/brave_vpn/common/v2/test/fake_server_process_identity.h"

namespace brave_vpn::v2 {
namespace {
std::optional<mojo::NamedPlatformChannel::ServerName> GetServerName() {
  // Never looked up - Connect() ignores it - so its only job is to be present.
  return mojo::NamedPlatformChannel::ServerNameFromUTF8("fake-helper");
}
}  // namespace

FakeAgentHost::FakeAgentHost() = default;

FakeAgentHost::~FakeAgentHost() = default;

FakeHelper::FakeHelper() = default;

FakeHelper::~FakeHelper() = default;

HelperClient::ServerNameProvider FakeHelper::GetServerNameProvider() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  return base::BindRepeating(&GetServerName);
}

HelperClient::Connector FakeHelper::GetConnector() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  return base::BindRepeating(&FakeHelper::Connect, base::Unretained(this),
                             base::SequencedTaskRunner::GetCurrentDefault());
}

void FakeHelper::CloseAllConnections() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  agent_endpoints_.clear();
  host_receivers_.Clear();
  provider_receivers_.Clear();
}

int FakeHelper::initialize_calls() const {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  return initialize_calls_;
}

int FakeHelper::bind_agent_host_calls() const {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  return bind_agent_host_calls_;
}

size_t FakeHelper::session_count() const {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  return agent_endpoints_.size();
}

std::optional<HelperClient::Transport> FakeHelper::Connect(
    scoped_refptr<base::SequencedTaskRunner> helper_task_runner,
    const mojo::NamedPlatformChannel::ServerName& server_name) {
  // Deliberately no sequence check: this runs on the thread pool, like the
  // production connector.
  if (transport_fails_.load()) {
    return std::nullopt;
  }
  HelperClient::Transport transport;
  transport.identity =
      std::make_unique<FakeServerProcessIdentity>(identity_result_.load());

  // Stands in for a connected channel plus an accepted invitation. Created here
  // rather than on the helper's sequence so that the handle reaches the client
  // the same way the real one does: as the return value of an off-sequence
  // call.
  mojo::MessagePipe pipe;
  helper_task_runner->PostTask(
      FROM_HERE,
      base::BindOnce(&FakeHelper::BindProvider, base::Unretained(this),
                     std::move(pipe.handle0)));
  transport.pipe = std::move(pipe.handle1);
  return transport;
}

void FakeHelper::BindProvider(mojo::ScopedMessagePipeHandle pipe) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  provider_receivers_.Add(
      this, mojo::PendingReceiver<mojom::AgentHostProvider>(std::move(pipe)));
}

void FakeHelper::Initialize(mojo::PlatformHandle identity_channel,
                            InitializeCallback callback) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  ++initialize_calls_;
  std::move(callback).Run(mojom::InitializeResult::kSuccess);
}

void FakeHelper::BindAgentHost(
    mojo::PendingRemote<mojom::AgentEndpoint> agent_endpoint,
    mojo::PendingReceiver<mojom::AgentHost> host,
    BindAgentHostCallback callback) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  ++bind_agent_host_calls_;
  agent_endpoints_.emplace_back(std::move(agent_endpoint));
  host_receivers_.Add(&agent_host_, std::move(host));
  std::move(callback).Run(mojom::BindHostResult::kSuccess);
}

}  // namespace brave_vpn::v2
