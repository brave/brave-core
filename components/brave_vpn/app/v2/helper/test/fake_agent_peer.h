/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_HELPER_TEST_FAKE_AGENT_PEER_H_
#define BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_HELPER_TEST_FAKE_AGENT_PEER_H_

#include "brave/components/brave_vpn/app/v2/helper/test/fake_agent_endpoint.h"
#include "brave/components/brave_vpn/app/v2/shared/test/fake_client_peer.h"
#include "brave/components/brave_vpn/common/mojom/agent_helper.mojom.h"

namespace brave_vpn::v2 {

// The agent's half of one session: it holds the AgentHost remote and serves
// the AgentEndpoint the helper calls back on.
using FakeAgentPeer =
    FakeClientPeer<mojom::AgentEndpoint, mojom::AgentHost, FakeAgentEndpoint>;

}  // namespace brave_vpn::v2

#endif  // BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_HELPER_TEST_FAKE_AGENT_PEER_H_
