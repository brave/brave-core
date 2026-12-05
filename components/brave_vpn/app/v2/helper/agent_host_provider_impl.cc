/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_vpn/app/v2/helper/agent_host_provider_impl.h"

#include <utility>

#include "base/check_deref.h"

namespace brave_vpn::v2 {

AgentHostProviderImpl::AgentHostProviderImpl(Delegate* delegate)
    : delegate_(CHECK_DEREF(delegate)) {}

AgentHostProviderImpl::~AgentHostProviderImpl() = default;

void AgentHostProviderImpl::Initialize(mojo::PlatformHandle identity_channel,
                                       InitializeCallback callback) {
  // The delegate owns the policy and rejects the connection if needed; this
  // surface only forwards and relays the result back to the agent.
  delegate_->InitializeAgent(std::move(identity_channel), std::move(callback));
}

void AgentHostProviderImpl::BindAgentHost(
    mojo::PendingRemote<mojom::AgentEndpoint> agent_endpoint,
    mojo::PendingReceiver<mojom::AgentHost> host,
    BindAgentHostCallback callback) {
  // The delegate owns the policy, refuses the request if needed, and binds
  // |host| itself on success; this surface only forwards and relays the result
  // back to the agent.
  delegate_->BindAgentHost(std::move(agent_endpoint), std::move(host),
                           std::move(callback));
}

}  // namespace brave_vpn::v2
