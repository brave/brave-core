/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_HELPER_TEST_FAKE_AGENT_PEER_H_
#define BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_HELPER_TEST_FAKE_AGENT_PEER_H_

#include "base/functional/callback.h"
#include "base/test/test_future.h"
#include "brave/components/brave_vpn/app/v2/helper/test/fake_agent_endpoint.h"
#include "brave/components/brave_vpn/common/mojom/agent_helper.mojom.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "mojo/public/cpp/platform/platform_channel.h"
#include "mojo/public/cpp/platform/platform_handle.h"

namespace brave_vpn::v2 {

// The agent's half of one session: it holds the AgentHost remote and serves
// the AgentEndpoint the helper calls back on.
class FakeAgentPeer {
 public:
  FakeAgentPeer();
  ~FakeAgentPeer();

  FakeAgentPeer(const FakeAgentPeer&) = delete;
  FakeAgentPeer& operator=(const FakeAgentPeer&) = delete;

  // Handles to pass into a mojom request. Each may only be called once.
  mojo::PendingRemote<mojom::AgentEndpoint> BindEndpoint();
  mojo::PendingReceiver<mojom::AgentHost> BindHost();

  // The channel to pass into an Initialize request, as the agent handing over
  // something for the helper to answer on. A valid handle whose other end this
  // object keeps open, so it stays distinguishable from the null handle an
  // agent sends when it is not asking to verify the helper. May only be called
  // once.
  mojo::PlatformHandle BindIdentityChannel();

  // Reply callbacks for requests, plus their answers. WaitFor*Reply() runs the
  // sequence until the answer arrives.
  base::OnceCallback<void(mojom::InitializeResult)>
  GetInitializeReplyCallback();
  base::OnceCallback<void(mojom::BindHostResult)>
  GetBindAgentHostReplyCallback();
  bool has_initialize_reply() const;
  bool has_bind_agent_host_reply() const;
  mojom::InitializeResult WaitForInitializeReply();
  mojom::BindHostResult WaitForBindAgentHostReply();

  // Watch for the helper closing its end of either pipe, which is what a
  // destroyed session looks like from here. Call after the pipes are bound.
  void WatchHost();
  void WatchEndpoint();

  // Run the sequence until the helper closes the corresponding pipe.
  [[nodiscard]] bool WaitForHostClosed();
  [[nodiscard]] bool WaitForEndpointClosed();

  // Whether the helper has already closed its end. Only meaningful after the
  // matching Watch call, and paired with a barrier such as FlushHost() when
  // asserting that it has *not* happened.
  bool host_closed() const;
  bool endpoint_closed() const;

  // Closes this side of a pipe, as an agent dropping it would.
  void DropHost();
  void DropEndpoint();

  // Round trip through the helper's AgentHost receiver: returns once the helper
  // has processed everything already queued on that pipe.
  void FlushHost();

  bool host_connected() const;

 private:
  FakeAgentEndpoint endpoint_impl_;
  mojo::Receiver<mojom::AgentEndpoint> endpoint_receiver_{&endpoint_impl_};
  mojo::Remote<mojom::AgentHost> host_remote_;
  mojo::PlatformChannel identity_channel_;

  base::test::TestFuture<mojom::InitializeResult> initialize_replied_;
  base::test::TestFuture<mojom::BindHostResult> bind_agent_host_replied_;
  base::test::TestFuture<void> host_closed_;
  base::test::TestFuture<void> endpoint_closed_;
};

}  // namespace brave_vpn::v2

#endif  // BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_HELPER_TEST_FAKE_AGENT_PEER_H_
