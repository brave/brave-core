/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_HELPER_AGENT_HOST_PROVIDER_IMPL_H_
#define BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_HELPER_AGENT_HOST_PROVIDER_IMPL_H_

#include "base/functional/callback.h"
#include "base/memory/raw_ref.h"
#include "brave/components/brave_vpn/common/mojom/agent_helper.mojom.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/platform/platform_handle.h"

namespace brave_vpn::v2 {

// The unauthenticated API surface: everything reachable on a fresh connection,
// which today is initialization and authentication, nothing else. A single
// instance is shared by every connected agent (it is what AgentRegistry hands
// the IPC server), so it holds no per-connection state and defers all policy
// to its delegate.
class AgentHostProviderImpl : public brave_vpn::mojom::AgentHostProvider {
 public:
  class Delegate {
   public:
    virtual ~Delegate() = default;

    // Verifies the peer of the connection currently being dispatched, and
    // answers |identity_channel| once that succeeds. Called synchronously from
    // Initialize(), so implementations may read dispatch state (peer info,
    // current receiver) before returning, but not afterwards. |callback| is
    // always run, from a posted task.
    virtual void InitializeAgent(
        mojo::PlatformHandle identity_channel,
        base::OnceCallback<void(mojom::InitializeResult)> callback) = 0;

    // Binds |host| for the connection currently being dispatched, if it
    // completed Initialize() and has no host bound. Called synchronously from
    // BindAgentHost(), so implementations may read dispatch state before
    // returning, but not afterwards. |callback| is always run, from a posted
    // task.
    virtual void BindAgentHost(
        mojo::PendingRemote<mojom::AgentEndpoint> agent_endpoint,
        mojo::PendingReceiver<mojom::AgentHost> host,
        base::OnceCallback<void(mojom::BindHostResult)> callback) = 0;
  };

  explicit AgentHostProviderImpl(Delegate* delegate);
  ~AgentHostProviderImpl() override;

  AgentHostProviderImpl(const AgentHostProviderImpl&) = delete;
  AgentHostProviderImpl& operator=(const AgentHostProviderImpl&) = delete;

 private:
  // brave_vpn::mojom::AgentHostProvider:
  void Initialize(mojo::PlatformHandle identity_channel,
                  InitializeCallback callback) override;

  void BindAgentHost(mojo::PendingRemote<mojom::AgentEndpoint> agent_endpoint,
                     mojo::PendingReceiver<mojom::AgentHost> host,
                     BindAgentHostCallback callback) override;

  // Outlives this; the registry owns both.
  const raw_ref<Delegate> delegate_;
};

}  // namespace brave_vpn::v2

#endif  // BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_HELPER_AGENT_HOST_PROVIDER_IMPL_H_
