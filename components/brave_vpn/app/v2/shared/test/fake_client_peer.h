/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_SHARED_TEST_FAKE_CLIENT_PEER_H_
#define BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_SHARED_TEST_FAKE_CLIENT_PEER_H_

#include "base/check.h"
#include "base/functional/callback.h"
#include "base/test/test_future.h"
#include "brave/components/brave_vpn/common/mojom/handshake.mojom.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "mojo/public/cpp/platform/platform_channel.h"
#include "mojo/public/cpp/platform/platform_channel_endpoint.h"
#include "mojo/public/cpp/platform/platform_handle.h"

namespace brave_vpn::v2 {

// The client's half of one session: it holds the |Host| remote and serves the
// |Endpoint| the server calls back on, implemented by |EndpointImpl|.
template <typename Endpoint, typename Host, typename EndpointImpl>
class FakeClientPeer {
 public:
  FakeClientPeer() = default;
  ~FakeClientPeer() = default;

  FakeClientPeer(const FakeClientPeer&) = delete;
  FakeClientPeer& operator=(const FakeClientPeer&) = delete;

  // Handles to pass into a Bind*Host request. Each may only be called once.
  mojo::PendingRemote<Endpoint> BindEndpoint() {
    return endpoint_receiver_.BindNewPipeAndPassRemote();
  }
  mojo::PendingReceiver<Host> BindHost() {
    return host_remote_.BindNewPipeAndPassReceiver();
  }

  EndpointImpl& endpoint() { return endpoint_impl_; }
  Host* host() { return host_remote_.get(); }

  // The channel to pass into an Initialize request, as the client handing over
  // something for the server to answer on. A valid handle whose other end this
  // object keeps open, so it stays distinguishable from the null handle a
  // client sends when it is not asking to verify the server. May only be called
  // once.
  mojo::PlatformHandle BindIdentityChannel() {
    mojo::PlatformChannelEndpoint local_endpoint =
        identity_channel_.TakeLocalEndpoint();
    CHECK(local_endpoint.is_valid()) << "Identity channel already taken";
    return local_endpoint.TakePlatformHandle();
  }

  // Reply callbacks for requests, plus their answers. WaitFor*Reply() runs the
  // sequence until the answer arrives.
  base::OnceCallback<void(mojom::InitializeResult)>
  GetInitializeReplyCallback() {
    return initialize_replied_.GetCallback();
  }
  base::OnceCallback<void(mojom::BindHostResult)> GetBindHostReplyCallback() {
    return bind_host_replied_.GetCallback();
  }
  bool has_initialize_reply() const { return initialize_replied_.IsReady(); }
  bool has_bind_host_reply() const { return bind_host_replied_.IsReady(); }
  mojom::InitializeResult WaitForInitializeReply() {
    return initialize_replied_.Get();
  }
  mojom::BindHostResult WaitForBindHostReply() {
    return bind_host_replied_.Get();
  }

  // Watch for the server closing its end of either pipe, which is what a
  // destroyed session looks like from here. Call after the pipes are bound.
  void WatchHost() {
    host_remote_.set_disconnect_handler(host_closed_.GetCallback());
  }
  void WatchEndpoint() {
    endpoint_receiver_.set_disconnect_handler(endpoint_closed_.GetCallback());
  }

  // Run the sequence until the server closes the corresponding pipe.
  [[nodiscard]] bool WaitForHostClosed() { return host_closed_.Wait(); }
  [[nodiscard]] bool WaitForEndpointClosed() { return endpoint_closed_.Wait(); }

  // Whether the server has already closed its end. Only meaningful after the
  // matching Watch call, and paired with a barrier such as FlushHost() when
  // asserting that it has *not* happened.
  bool host_closed() const { return host_closed_.IsReady(); }
  bool endpoint_closed() const { return endpoint_closed_.IsReady(); }

  // Closes this side of a pipe, as a client dropping it would.
  void DropHost() { host_remote_.reset(); }
  void DropEndpoint() { endpoint_receiver_.reset(); }

  // Round trip through the server's |Host| receiver: returns once the server
  // has processed everything already queued on that pipe.
  void FlushHost() { host_remote_.FlushForTesting(); }

  bool host_connected() const { return host_remote_.is_connected(); }

 private:
  EndpointImpl endpoint_impl_;
  mojo::Receiver<Endpoint> endpoint_receiver_{&endpoint_impl_};
  mojo::Remote<Host> host_remote_;
  mojo::PlatformChannel identity_channel_;

  base::test::TestFuture<mojom::InitializeResult> initialize_replied_;
  base::test::TestFuture<mojom::BindHostResult> bind_host_replied_;
  base::test::TestFuture<void> host_closed_;
  base::test::TestFuture<void> endpoint_closed_;
};

}  // namespace brave_vpn::v2

#endif  // BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_SHARED_TEST_FAKE_CLIENT_PEER_H_
