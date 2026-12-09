/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_vpn/app/v2/helper/agent_host_impl.h"

#include <utility>

namespace brave_vpn::v2 {

AgentHostImpl::AgentHostImpl(
    mojo::PendingRemote<mojom::AgentEndpoint> agent_endpoint,
    mojo::PendingReceiver<mojom::AgentHost> receiver,
    base::OnceClosure disconnect_handler)
    : ClientSessionBase(std::move(disconnect_handler)),
      agent_endpoint_(std::move(agent_endpoint)),
      receiver_(this, std::move(receiver)) {
  agent_endpoint_.set_disconnect_handler(MakePipeDisconnectHandler());
  receiver_.set_disconnect_handler(MakePipeDisconnectHandler());
}

AgentHostImpl::~AgentHostImpl() = default;

}  // namespace brave_vpn::v2
