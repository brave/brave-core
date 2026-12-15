/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_AGENT_AGENT_ENDPOINT_IMPL_H_
#define BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_AGENT_AGENT_ENDPOINT_IMPL_H_

#include "brave/components/brave_vpn/common/mojom/agent_helper.mojom.h"

namespace brave_vpn::v2 {

// The agent's subordinate surface the helper calls back on, once it has
// accepted the agent. HelperClient binds it for each session.
class AgentEndpointImpl : public mojom::AgentEndpoint {
 public:
  AgentEndpointImpl();
  ~AgentEndpointImpl() override;

  AgentEndpointImpl(const AgentEndpointImpl&) = delete;
  AgentEndpointImpl& operator=(const AgentEndpointImpl&) = delete;
};

}  // namespace brave_vpn::v2

#endif  // BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_AGENT_AGENT_ENDPOINT_IMPL_H_
