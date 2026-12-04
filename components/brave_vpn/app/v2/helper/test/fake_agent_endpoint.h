/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_HELPER_TEST_FAKE_AGENT_ENDPOINT_H_
#define BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_HELPER_TEST_FAKE_AGENT_ENDPOINT_H_

#include "brave/components/brave_vpn/common/mojom/agent_helper.mojom.h"

namespace brave_vpn::v2 {

// Stands in for the surface the agent exposes to the helper. AgentEndpoint
// has no methods yet, so there is nothing to record.
class FakeAgentEndpoint : public mojom::AgentEndpoint {
 public:
  FakeAgentEndpoint();
  ~FakeAgentEndpoint() override;

  FakeAgentEndpoint(const FakeAgentEndpoint&) = delete;
  FakeAgentEndpoint& operator=(const FakeAgentEndpoint&) = delete;
};

}  // namespace brave_vpn::v2

#endif  // BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_HELPER_TEST_FAKE_AGENT_ENDPOINT_H_
