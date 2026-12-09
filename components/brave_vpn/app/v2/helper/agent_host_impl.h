/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_HELPER_AGENT_HOST_IMPL_H_
#define BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_HELPER_AGENT_HOST_IMPL_H_

#include "base/functional/callback.h"
#include "brave/components/brave_vpn/app/v2/shared/client_session_base.h"
#include "brave/components/brave_vpn/common/mojom/agent_helper.mojom.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/bindings/remote.h"

namespace brave_vpn::v2 {

// The authenticated API surface: one instance per authenticated agent,
// created and owned by AgentRegistry once authentication succeeds. An agent
// only ever holds a remote to this after being accepted, so methods here do no
// further checking.
class AgentHostImpl final : public ClientSessionBase,
                            public brave_vpn::mojom::AgentHost {
 public:
  // Constructs the AgentHostImpl for a single authenticated agent. The agent's
  // AgentEndpoint is passed in to allow the helper to call back into the agent.
  // The AgentHost |receiver| is the pipe the agent handed to BindAgentHost(),
  // so the agent can start issuing calls as soon as the reply reaches it.
  // |disconnect_handler| runs if either pipe gets dropped while keeping the
  // connection open, and is allowed to destroy this object.
  AgentHostImpl(mojo::PendingRemote<mojom::AgentEndpoint> agent_endpoint,
                mojo::PendingReceiver<mojom::AgentHost> receiver,
                base::OnceClosure disconnect_handler);
  ~AgentHostImpl() override;

  AgentHostImpl(const AgentHostImpl&) = delete;
  AgentHostImpl& operator=(const AgentHostImpl&) = delete;

 private:
  mojo::Remote<mojom::AgentEndpoint> agent_endpoint_;
  mojo::Receiver<mojom::AgentHost> receiver_;
};

}  // namespace brave_vpn::v2

#endif  // BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_HELPER_AGENT_HOST_IMPL_H_
