/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_vpn/app/v2/agent/browser_registry.h"

#include <stdint.h>

#include <memory>

#include "base/containers/flat_set.h"
#include "base/process/process_handle.h"
#include "base/test/task_environment.h"
#include "brave/components/brave_vpn/app/v2/agent/test/fake_browser_peer.h"
#include "brave/components/brave_vpn/app/v2/agent/test/fake_connection_manager.h"
#include "brave/components/brave_vpn/app/v2/shared/client_process_identity.h"
#include "brave/components/brave_vpn/app/v2/shared/test/client_registry_test_environment.h"
#include "brave/components/brave_vpn/common/mojom/browser_agent.mojom.h"
#include "mojo/public/cpp/bindings/receiver_set.h"
#include "mojo/public/cpp/platform/platform_handle.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace brave_vpn::v2 {

class BrowserRegistryTest : public testing::Test {
 protected:
  BrowserRegistryTest() {
    registry_ = BrowserRegistry::CreateForTesting(
        connection_manager_, registry_test_environment_.CreateServer());
  }

  brave_vpn::mojom::BrowserHostProvider* CallOnBrowserConnecting() {
    return registry_->OnBrowserConnecting(
        registry_test_environment_.current_connection_info());
  }

  void CallInitialize(FakeBrowserPeer& browser, uint32_t protocol_version) {
    registry_->InitializeBrowser(protocol_version, mojo::PlatformHandle(),
                                 browser.GetInitializeReplyCallback());
  }

  void CallBindBrowserHost(FakeBrowserPeer& browser) {
    registry_->BindBrowserHost(browser.BindEndpoint(), browser.BindHost(),
                               browser.GetBindHostReplyCallback());
  }

  mojo::ReceiverId NextConnectionId() {
    return registry_test_environment_.NextConnectionId();
  }

  // Drives the accept-time callback the real IPC server would make, which is
  // where the peer is captured. Nothing can authenticate without it.
  void SimulateConnect(mojo::ReceiverId connection, base::ProcessId pid) {
    registry_test_environment_.SetDispatchingConnection(connection, pid);
    EXPECT_TRUE(CallOnBrowserConnecting());
  }

  void StartInitialize(FakeBrowserPeer& browser,
                       mojo::ReceiverId connection,
                       uint32_t protocol_version,
                       bool simulate_connect = true) {
    if (simulate_connect &&
        !registry_test_environment_.HasConnectionPid(connection)) {
      SimulateConnect(
          connection,
          ClientRegistryTestEnvironment::PidForConnection(connection));
    } else {
      registry_test_environment_.SetDispatchingConnection(connection);
    }
    CallInitialize(browser, protocol_version);
  }

  mojom::InitializeResult Initialize(
      FakeBrowserPeer& browser,
      mojo::ReceiverId connection,
      uint32_t protocol_version = mojom::kProtocolVersion,
      bool simulate_connect = true) {
    StartInitialize(browser, connection, protocol_version, simulate_connect);
    const mojom::InitializeResult result = browser.WaitForInitializeReply();
    if (result == mojom::InitializeResult::kSuccess) {
      initialized_connections_.insert(connection);
    }
    return result;
  }

  // Brings |connection| to the point where it may ask for a host: accepted and
  // initialized, each at most once, since the registry allows one successful
  // Initialize() per connection. Initialize() carries the verification hop, so
  // this returns only once that verdict is in. A second attempt on the same
  // connection therefore only dispatches BindBrowserHost().
  void EnsureInitialized(FakeBrowserPeer& browser,
                         mojo::ReceiverId connection) {
    if (initialized_connections_.contains(connection)) {
      registry_test_environment_.SetDispatchingConnection(connection);
      return;
    }
    ASSERT_EQ(mojom::InitializeResult::kSuccess,
              Initialize(browser, connection));
  }

  void StartBindBrowserHost(FakeBrowserPeer& browser,
                            mojo::ReceiverId connection) {
    EnsureInitialized(browser, connection);
    CallBindBrowserHost(browser);
  }

  mojom::BindHostResult BindBrowserHost(FakeBrowserPeer& browser,
                                        mojo::ReceiverId connection) {
    StartBindBrowserHost(browser, connection);
    return browser.WaitForBindHostReply();
  }

  base::test::TaskEnvironment task_environment_;
  ClientRegistryTestEnvironment registry_test_environment_{
      ClientProcessIdentity::UserScope::kSameUser};
  base::flat_set<mojo::ReceiverId> initialized_connections_;
  FakeConnectionManager connection_manager_;
  std::unique_ptr<BrowserRegistry> registry_;
};

TEST_F(BrowserRegistryTest, StartsServingOnConstruction) {
  EXPECT_TRUE(registry_test_environment_.server_state().is_server_started);
  EXPECT_TRUE(registry_test_environment_.server_state().disconnect_handler);
}

TEST_F(BrowserRegistryTest, AcceptsBrowserAndBindsItsHost) {
  FakeBrowserPeer browser;

  EXPECT_EQ(mojom::BindHostResult::kSuccess,
            BindBrowserHost(browser, NextConnectionId()));

  // The host pipe answering a round trip proves it was bound, not just that the
  // reply said so.
  browser.FlushHost();
  EXPECT_TRUE(browser.host_connected());
}

TEST_F(BrowserRegistryTest, RefusesProtocolVersionAboveTheAgentsOwn) {
  for (const bool simulate_connect : {false, true}) {
    FakeBrowserPeer browser;
    // The version is settled before the peer is resolved and verified, so an
    // unaccepted connection gets the same answer as an accepted one.
    EXPECT_EQ(mojom::InitializeResult::kVersionMismatch,
              Initialize(browser, NextConnectionId(),
                         mojom::kProtocolVersion + 1, simulate_connect));
  }
}

TEST_F(BrowserRegistryTest, RefusesProtocolVersionBelowTheSupportedFloor) {
  const mojo::ReceiverId connection = NextConnectionId();
  FakeBrowserPeer browser;

  // Zero is below any floor the agent can declare.
  EXPECT_EQ(mojom::InitializeResult::kVersionMismatch,
            Initialize(browser, connection, /*protocol_version=*/0));

  // A refusal must leave nothing behind: the same connection can still
  // initialize and authenticate afterwards.
  FakeBrowserPeer retry;
  EXPECT_EQ(mojom::BindHostResult::kSuccess,
            BindBrowserHost(retry, connection));
}

TEST_F(BrowserRegistryTest, DroppingHostEndsSessionAndAllowsRebinding) {
  const mojo::ReceiverId connection = NextConnectionId();
  FakeBrowserPeer first;
  ASSERT_EQ(mojom::BindHostResult::kSuccess,
            BindBrowserHost(first, connection));
  first.WatchEndpoint();

  first.DropHost();

  // Tearing the session down closes the endpoint the agent was calling back on.
  EXPECT_TRUE(first.WaitForEndpointClosed());

  // The connection itself is still up, so it may authenticate again.
  FakeBrowserPeer second;
  EXPECT_EQ(mojom::BindHostResult::kSuccess,
            BindBrowserHost(second, connection));
}

TEST_F(BrowserRegistryTest, DroppingEndpointEndsSessionAndAllowsRebinding) {
  const mojo::ReceiverId connection = NextConnectionId();
  FakeBrowserPeer first;
  ASSERT_EQ(mojom::BindHostResult::kSuccess,
            BindBrowserHost(first, connection));
  first.WatchHost();

  first.DropEndpoint();

  EXPECT_TRUE(first.WaitForHostClosed());

  FakeBrowserPeer second;
  EXPECT_EQ(mojom::BindHostResult::kSuccess,
            BindBrowserHost(second, connection));
}

// Shutdown tears down live sessions, which is how a browser learns the agent is
// gone rather than being left with a host that answers nothing.
TEST_F(BrowserRegistryTest, DestroyedWithLiveSessionClosesIt) {
  FakeBrowserPeer browser;
  ASSERT_EQ(mojom::BindHostResult::kSuccess,
            BindBrowserHost(browser, NextConnectionId()));
  browser.WatchEndpoint();

  registry_.reset();

  EXPECT_TRUE(browser.WaitForEndpointClosed());
}

// A peer that cannot be pinned is refused before it ever reaches
// BindBrowserHost(): returning null from the accept callback is what refuses
// the connection.
TEST_F(BrowserRegistryTest, RefusesConnectionWhosePeerCannotBeCaptured) {
  registry_test_environment_.set_capture_fails(true);
  registry_test_environment_.SetDispatchingConnection(NextConnectionId());
  EXPECT_FALSE(CallOnBrowserConnecting());
}

// Every bound browser observes the one shared manager, so a single change
// reaches all of them.
TEST_F(BrowserRegistryTest, StateChangeReachesEveryBoundBrowser) {
  FakeBrowserPeer first;
  FakeBrowserPeer second;
  ASSERT_EQ(mojom::BindHostResult::kSuccess,
            BindBrowserHost(first, NextConnectionId()));
  ASSERT_EQ(mojom::BindHostResult::kSuccess,
            BindBrowserHost(second, NextConnectionId()));

  connection_manager_.UpdateConnectionState(
      mojom::VpnConnectionState::kConnecting, std::nullopt);

  // The first update each receives is the initial state sent on binding.
  for (FakeBrowserPeer* browser : {&first, &second}) {
    ASSERT_TRUE(browser->endpoint().WaitForConnectionStateUpdates(2));
    EXPECT_EQ(mojom::VpnConnectionState::kConnecting,
              browser->endpoint().connection_state_updates()[1].state);
  }
}

}  // namespace brave_vpn::v2
