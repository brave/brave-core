/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_vpn/app/v2/helper/test/fake_agent_peer.h"

#include "base/check.h"
#include "mojo/public/cpp/platform/platform_channel_endpoint.h"

namespace brave_vpn::v2 {

FakeAgentPeer::FakeAgentPeer() = default;

FakeAgentPeer::~FakeAgentPeer() = default;

mojo::PendingRemote<mojom::AgentEndpoint> FakeAgentPeer::BindEndpoint() {
  return endpoint_receiver_.BindNewPipeAndPassRemote();
}

mojo::PendingReceiver<mojom::AgentHost> FakeAgentPeer::BindHost() {
  return host_remote_.BindNewPipeAndPassReceiver();
}

mojo::PlatformHandle FakeAgentPeer::BindIdentityChannel() {
  mojo::PlatformChannelEndpoint endpoint =
      identity_channel_.TakeLocalEndpoint();
  CHECK(endpoint.is_valid()) << "Identity channel already taken";
  return endpoint.TakePlatformHandle();
}

base::OnceCallback<void(mojom::InitializeResult)>
FakeAgentPeer::GetInitializeReplyCallback() {
  return initialize_replied_.GetCallback();
}

base::OnceCallback<void(mojom::BindHostResult)>
FakeAgentPeer::GetBindAgentHostReplyCallback() {
  return bind_agent_host_replied_.GetCallback();
}

bool FakeAgentPeer::has_initialize_reply() const {
  return initialize_replied_.IsReady();
}

bool FakeAgentPeer::has_bind_agent_host_reply() const {
  return bind_agent_host_replied_.IsReady();
}

mojom::InitializeResult FakeAgentPeer::WaitForInitializeReply() {
  return initialize_replied_.Get();
}

mojom::BindHostResult FakeAgentPeer::WaitForBindAgentHostReply() {
  return bind_agent_host_replied_.Get();
}

void FakeAgentPeer::WatchHost() {
  host_remote_.set_disconnect_handler(host_closed_.GetCallback());
}

void FakeAgentPeer::WatchEndpoint() {
  endpoint_receiver_.set_disconnect_handler(endpoint_closed_.GetCallback());
}

bool FakeAgentPeer::WaitForHostClosed() {
  return host_closed_.Wait();
}

bool FakeAgentPeer::WaitForEndpointClosed() {
  return endpoint_closed_.Wait();
}

bool FakeAgentPeer::host_closed() const {
  return host_closed_.IsReady();
}

bool FakeAgentPeer::endpoint_closed() const {
  return endpoint_closed_.IsReady();
}

void FakeAgentPeer::DropHost() {
  host_remote_.reset();
}

void FakeAgentPeer::DropEndpoint() {
  endpoint_receiver_.reset();
}

void FakeAgentPeer::FlushHost() {
  host_remote_.FlushForTesting();
}

bool FakeAgentPeer::host_connected() const {
  return host_remote_.is_connected();
}

}  // namespace brave_vpn::v2
