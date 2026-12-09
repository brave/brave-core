/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_vpn/app/v2/shared/client_registry_base.h"

#include <memory>
#include <utility>
#include <vector>

#include "base/check.h"
#include "base/containers/flat_set.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/process/process_handle.h"
#include "base/test/task_environment.h"
#include "base/test/test_future.h"
#include "base/time/time.h"
#include "brave/components/brave_vpn/app/v2/shared/client_process_identity.h"
#include "brave/components/brave_vpn/app/v2/shared/client_session_base.h"
#include "brave/components/brave_vpn/app/v2/shared/test/client_registry_test_environment.h"
#include "brave/components/brave_vpn/common/mojom/handshake.mojom.h"
#include "mojo/public/cpp/bindings/receiver_set.h"
#include "mojo/public/cpp/platform/platform_handle.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace brave_vpn::v2 {
namespace {
// Stands in for a host session. Running a handler from
// MakePipeDisconnectHandler() is what a pipe does when it closes, so the
// session needs no pipes; it reports its destruction instead.
class TestClientSession final : public ClientSessionBase {
 public:
  TestClientSession(base::OnceClosure disconnect_handler,
                    base::OnceClosure on_destroyed)
      : ClientSessionBase(std::move(disconnect_handler)),
        on_destroyed_(std::move(on_destroyed)) {}

  ~TestClientSession() override { std::move(on_destroyed_).Run(); }

  // Does what one of the session's pipes closing does. May destroy this.
  void SimulatePipeClosed() { MakePipeDisconnectHandler().Run(); }

 private:
  base::OnceClosure on_destroyed_;
};

// The client's half of one connection: the replies it gets, and the session
// the registry made for it, if any.
class TestClient {
 public:
  TestClient() = default;
  ~TestClient() = default;

  TestClient(const TestClient&) = delete;
  TestClient& operator=(const TestClient&) = delete;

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

  // What the registry runs to make this client's session. The session reports
  // its destruction through a weak pointer, since it may outlive this object.
  std::unique_ptr<ClientSessionBase> CreateSession(
      base::OnceClosure disconnect_handler) {
    CHECK(!session_created_) << "One session per client";
    session_created_ = true;
    auto session = std::make_unique<TestClientSession>(
        std::move(disconnect_handler),
        base::BindOnce(&TestClient::OnSessionDestroyed,
                       weak_factory_.GetWeakPtr()));
    session_ = session.get();
    return session;
  }

  // Whether the registry made a session for this client, and whether it has
  // destroyed it since. The registry destroys sessions synchronously, so no
  // waiting is needed.
  bool session_created() const { return session_created_; }
  bool session_destroyed() const { return session_created_ && !session_; }

  // Closes one of the session's pipes, as a client dropping it would.
  void DropSessionPipe() {
    CHECK(session_);
    session_->SimulatePipeClosed();
  }

 private:
  void OnSessionDestroyed() { session_ = nullptr; }

  base::test::TestFuture<mojom::InitializeResult> initialize_replied_;
  base::test::TestFuture<mojom::BindHostResult> bind_host_replied_;
  bool session_created_ = false;
  raw_ptr<TestClientSession> session_ = nullptr;
  base::WeakPtrFactory<TestClient> weak_factory_{this};
};

// Exposes the protected API, and starts and stops serving the way a subclass
// must.
class TestClientRegistry final : public ClientRegistryBase {
 public:
  TestClientRegistry(
      std::unique_ptr<named_mojo_ipc_server::IpcServer> host_server,
      ClientProcessIdentity::UserScope user_scope)
      : ClientRegistryBase(std::move(host_server), user_scope) {
    StartHostServer();
  }

  ~TestClientRegistry() override { StopHostServer(); }

  using ClientRegistryBase::AcceptClient;
  using ClientRegistryBase::BindClientHost;
  using ClientRegistryBase::InitializeClient;
};
}  // namespace

class ClientRegistryBaseTest : public testing::Test {
 protected:
  ClientRegistryBaseTest() {
    registry_ = CreateRegistry(ClientProcessIdentity::UserScope::kSameUser);
  }

  std::unique_ptr<TestClientRegistry> CreateRegistry(
      ClientProcessIdentity::UserScope user_scope) {
    return std::make_unique<TestClientRegistry>(
        registry_test_environment_.CreateServer(), user_scope);
  }

  bool CallAcceptClient() {
    return registry_->AcceptClient(
        registry_test_environment_.current_connection_info());
  }

  void CallInitialize(TestClient& client) {
    registry_->InitializeClient(
        mojo::PlatformHandle(),
        [this] {
          ++version_checks_;
          return version_supported_;
        },
        client.GetInitializeReplyCallback());
  }

  void CallBindHost(TestClient& client) {
    registry_->BindClientHost(
        [&client](base::OnceClosure disconnect_handler) {
          return client.CreateSession(std::move(disconnect_handler));
        },
        client.GetBindHostReplyCallback());
  }

  mojo::ReceiverId NextConnectionId() {
    return registry_test_environment_.NextConnectionId();
  }

  // Drives the accept-time callback the real IPC server would make, which is
  // where the peer is captured. Nothing can authenticate without it.
  void SimulateConnect(mojo::ReceiverId connection, base::ProcessId pid) {
    registry_test_environment_.SetDispatchingConnection(connection, pid);
    EXPECT_TRUE(CallAcceptClient());
  }

  void StartInitialize(TestClient& client,
                       mojo::ReceiverId connection,
                       bool simulate_connect = true) {
    if (simulate_connect &&
        !registry_test_environment_.HasConnectionPid(connection)) {
      SimulateConnect(
          connection,
          ClientRegistryTestEnvironment::PidForConnection(connection));
    } else {
      registry_test_environment_.SetDispatchingConnection(connection);
    }
    CallInitialize(client);
  }

  mojom::InitializeResult Initialize(TestClient& client,
                                     mojo::ReceiverId connection,
                                     bool simulate_connect = true) {
    StartInitialize(client, connection, simulate_connect);
    const mojom::InitializeResult result = client.WaitForInitializeReply();
    if (result == mojom::InitializeResult::kSuccess) {
      initialized_connections_.insert(connection);
    }
    return result;
  }

  // Brings |connection| to the point where it may ask for a host: accepted and
  // initialized, each at most once, since the registry allows one successful
  // Initialize() per connection. Initialize() carries the verification hop, so
  // this returns only once that verdict is in. A second attempt on the same
  // connection therefore only dispatches the host binding call.
  void EnsureInitialized(TestClient& client, mojo::ReceiverId connection) {
    if (initialized_connections_.contains(connection)) {
      registry_test_environment_.SetDispatchingConnection(connection);
      return;
    }
    ASSERT_EQ(mojom::InitializeResult::kSuccess,
              Initialize(client, connection));
  }

  void StartBindHost(TestClient& client, mojo::ReceiverId connection) {
    EnsureInitialized(client, connection);
    CallBindHost(client);
  }

  mojom::BindHostResult BindHost(TestClient& client,
                                 mojo::ReceiverId connection) {
    StartBindHost(client, connection);
    return client.WaitForBindHostReply();
  }

  base::test::TaskEnvironment task_environment_{
      base::test::TaskEnvironment::TimeSource::MOCK_TIME};
  ClientRegistryTestEnvironment registry_test_environment_;
  base::flat_set<mojo::ReceiverId> initialized_connections_;
  bool version_supported_ = true;
  int version_checks_ = 0;
  std::unique_ptr<TestClientRegistry> registry_;
};

TEST_F(ClientRegistryBaseTest, StartsServingWhenStarted) {
  EXPECT_TRUE(registry_test_environment_.server_state().is_server_started);
  EXPECT_TRUE(registry_test_environment_.server_state().disconnect_handler);
}

TEST_F(ClientRegistryBaseTest, AcceptsClientAndBindsItsHost) {
  TestClient client;

  EXPECT_EQ(mojom::BindHostResult::kSuccess,
            BindHost(client, NextConnectionId()));
  EXPECT_TRUE(client.session_created());
  EXPECT_FALSE(client.session_destroyed());
}

// Both captures, at accept time and at dispatch, use the scope the subclass
// chose.
TEST_F(ClientRegistryBaseTest, CapturesUnderItsUserScope) {
  for (const ClientProcessIdentity::UserScope user_scope :
       {ClientProcessIdentity::UserScope::kSameUser,
        ClientProcessIdentity::UserScope::kAnyUser}) {
    registry_.reset();
    registry_ = CreateRegistry(user_scope);
    registry_test_environment_.ClearCapturedUserScopes();

    TestClient client;
    ASSERT_EQ(mojom::InitializeResult::kSuccess,
              Initialize(client, NextConnectionId()));

    EXPECT_EQ(
        std::vector<ClientProcessIdentity::UserScope>({user_scope, user_scope}),
        registry_test_environment_.captured_user_scopes());
  }
}

TEST_F(ClientRegistryBaseTest, RefusesUnsupportedVersion) {
  version_supported_ = false;
  for (const bool simulate_connect : {false, true}) {
    TestClient client;
    // The version is settled before the peer is resolved and verified, so an
    // unaccepted connection gets the same answer as an accepted one.
    EXPECT_EQ(mojom::InitializeResult::kVersionMismatch,
              Initialize(client, NextConnectionId(), simulate_connect));
  }
}

TEST_F(ClientRegistryBaseTest, RefusedVersionLeavesNothingBehind) {
  const mojo::ReceiverId connection = NextConnectionId();
  TestClient client;
  version_supported_ = false;
  EXPECT_EQ(mojom::InitializeResult::kVersionMismatch,
            Initialize(client, connection));

  // A refusal must leave nothing behind: the same connection can still
  // initialize and authenticate afterwards.
  version_supported_ = true;
  TestClient retry;
  EXPECT_EQ(mojom::BindHostResult::kSuccess, BindHost(retry, connection));
}

// The version is only asked about on a connection's first call, so a second
// call is refused as such whatever version it carries.
TEST_F(ClientRegistryBaseTest, RefusesSecondInitializeWithoutCheckingVersion) {
  const mojo::ReceiverId connection = NextConnectionId();
  TestClient first;
  ASSERT_EQ(mojom::InitializeResult::kSuccess, Initialize(first, connection));
  ASSERT_EQ(1, version_checks_);

  version_supported_ = false;
  TestClient second;
  registry_test_environment_.SetDispatchingConnection(connection);
  CallInitialize(second);
  EXPECT_EQ(mojom::InitializeResult::kInvalidRequest,
            second.WaitForInitializeReply());
  EXPECT_EQ(1, version_checks_);
}

// Nothing exists to bind against until Initialize() succeeds, and the client
// has to be told which of the two calls it got wrong.
TEST_F(ClientRegistryBaseTest, RefusesHostBeforeInitialize) {
  const mojo::ReceiverId connection = NextConnectionId();
  SimulateConnect(connection,
                  ClientRegistryTestEnvironment::PidForConnection(connection));

  TestClient client;
  registry_test_environment_.SetDispatchingConnection(connection);
  CallBindHost(client);
  EXPECT_EQ(mojom::BindHostResult::kUninitialized,
            client.WaitForBindHostReply());
  EXPECT_FALSE(client.session_created());

  // The connection is still usable: a refusal is about the call, not the peer.
  TestClient retry;
  EXPECT_EQ(mojom::BindHostResult::kSuccess, BindHost(retry, connection));
}

// Initialize() refused before verification starts leaves no entry behind, so a
// client that ignores the result and asks for a host is told the connection is
// uninitialized rather than being bound against nothing.
TEST_F(ClientRegistryBaseTest, RefusesHostAfterFailedInitialize) {
  const mojo::ReceiverId connection = NextConnectionId();
  TestClient client;
  ASSERT_EQ(mojom::InitializeResult::kNotIdentified,
            Initialize(client, connection, /*simulate_connect=*/false));

  CallBindHost(client);
  EXPECT_EQ(mojom::BindHostResult::kUninitialized,
            client.WaitForBindHostReply());
}

// One successful Initialize() per connection. Nothing about a connection's peer
// can change while it lives, so a second call is a bug or not our client.
TEST_F(ClientRegistryBaseTest, RefusesSecondInitialize) {
  const mojo::ReceiverId connection = NextConnectionId();
  TestClient first;
  ASSERT_EQ(mojom::InitializeResult::kSuccess, Initialize(first, connection));

  TestClient second;
  registry_test_environment_.SetDispatchingConnection(connection);
  CallInitialize(second);
  EXPECT_EQ(mojom::InitializeResult::kInvalidRequest,
            second.WaitForInitializeReply());

  // The refusal does not disturb what the connection already has.
  EXPECT_EQ(mojom::BindHostResult::kSuccess, BindHost(first, connection));
}

// The entry exists from the moment verification starts, which is what stops a
// peer asking again and making the server verify it twice on one connection.
TEST_F(ClientRegistryBaseTest, RefusesSecondInitializeWhileVerifying) {
  const mojo::ReceiverId connection = NextConnectionId();
  TestClient first;
  StartInitialize(first, connection);
  ASSERT_FALSE(first.has_initialize_reply());

  TestClient second;
  registry_test_environment_.SetDispatchingConnection(connection);
  CallInitialize(second);
  EXPECT_EQ(mojom::InitializeResult::kInvalidRequest,
            second.WaitForInitializeReply());

  // The first attempt is unaffected by the refused one.
  EXPECT_EQ(mojom::InitializeResult::kSuccess, first.WaitForInitializeReply());
}

// The gate on the host binding call is the verdict, not the existence of an
// entry: a connection whose verification is still in flight has an entry and
// must not get a host.
TEST_F(ClientRegistryBaseTest, RefusesHostWhileVerifying) {
  const mojo::ReceiverId connection = NextConnectionId();
  TestClient client;
  StartInitialize(client, connection);
  ASSERT_FALSE(client.has_initialize_reply());

  TestClient early;
  registry_test_environment_.SetDispatchingConnection(connection);
  CallBindHost(early);
  EXPECT_EQ(mojom::BindHostResult::kUninitialized,
            early.WaitForBindHostReply());

  // Once verified, the same connection binds normally.
  ASSERT_EQ(mojom::InitializeResult::kSuccess, client.WaitForInitializeReply());
  TestClient late;
  registry_test_environment_.SetDispatchingConnection(connection);
  CallBindHost(late);
  EXPECT_EQ(mojom::BindHostResult::kSuccess, late.WaitForBindHostReply());
}

TEST_F(ClientRegistryBaseTest, RefusesSecondHostWhileOneIsBound) {
  const mojo::ReceiverId connection = NextConnectionId();
  TestClient first;
  ASSERT_EQ(mojom::BindHostResult::kSuccess, BindHost(first, connection));

  TestClient second;
  EXPECT_EQ(mojom::BindHostResult::kAlreadyBound, BindHost(second, connection));
  EXPECT_FALSE(second.session_created());
  EXPECT_FALSE(first.session_destroyed());
}

// The gate is the bound session, not the reply having reached the client: the
// host exists from the moment the first request is dispatched.
TEST_F(ClientRegistryBaseTest, RefusesSecondHostWhileFirstIsStillInFlight) {
  const mojo::ReceiverId connection = NextConnectionId();
  TestClient first;
  StartBindHost(first, connection);
  ASSERT_FALSE(first.has_bind_host_reply());

  TestClient second;
  EXPECT_EQ(mojom::BindHostResult::kAlreadyBound, BindHost(second, connection));

  // The first request's reply still arrives, unaffected by the refused one.
  EXPECT_EQ(mojom::BindHostResult::kSuccess, first.WaitForBindHostReply());
}

TEST_F(ClientRegistryBaseTest,
       DroppingSessionPipeEndsSessionAndAllowsRebinding) {
  const mojo::ReceiverId connection = NextConnectionId();
  TestClient first;
  ASSERT_EQ(mojom::BindHostResult::kSuccess, BindHost(first, connection));

  first.DropSessionPipe();

  EXPECT_TRUE(first.session_destroyed());

  // The connection itself is still up, so it may authenticate again.
  TestClient second;
  EXPECT_EQ(mojom::BindHostResult::kSuccess, BindHost(second, connection));
}

// The host is created before its reply is posted, so a pipe that drops in
// between must still tear the session down.
TEST_F(ClientRegistryBaseTest, DroppingSessionPipeBeforeReplyEndsSession) {
  const mojo::ReceiverId connection = NextConnectionId();
  TestClient first;
  StartBindHost(first, connection);
  ASSERT_FALSE(first.has_bind_host_reply());

  first.DropSessionPipe();

  EXPECT_EQ(mojom::BindHostResult::kSuccess, first.WaitForBindHostReply());
  EXPECT_TRUE(first.session_destroyed());

  // The session did not outlive the pipe, so the connection can bind again.
  TestClient second;
  EXPECT_EQ(mojom::BindHostResult::kSuccess, BindHost(second, connection));
}

TEST_F(ClientRegistryBaseTest, ConnectionDropTearsDownItsSession) {
  const mojo::ReceiverId connection = NextConnectionId();
  TestClient client;
  ASSERT_EQ(mojom::BindHostResult::kSuccess, BindHost(client, connection));

  registry_test_environment_.DisconnectConnection(connection);

  EXPECT_TRUE(client.session_destroyed());

  // Erasing during the disconnect handler must leave the registry able to serve
  // new connections. This cannot assert the dropped id itself is gone, since
  // ReceiverSet never reuses ids; the session_destroyed() assertion is that
  // evidence.
  TestClient next_client;
  EXPECT_EQ(mojom::BindHostResult::kSuccess,
            BindHost(next_client, NextConnectionId()));
}

// A connection that goes away mid-verification must still have its Initialize()
// answered, rather than leaving a mojo reply callback unrun.
TEST_F(ClientRegistryBaseTest, ConnectionDropDuringVerificationAnswersRequest) {
  const mojo::ReceiverId connection = NextConnectionId();
  TestClient client;
  StartInitialize(client, connection);
  ASSERT_FALSE(client.has_initialize_reply());

  registry_test_environment_.DisconnectConnection(connection);

  EXPECT_EQ(mojom::InitializeResult::kInconclusive,
            client.WaitForInitializeReply());

  // Nothing was left behind for the next connection.
  TestClient next;
  EXPECT_EQ(mojom::BindHostResult::kSuccess,
            BindHost(next, NextConnectionId()));
}

// Shutdown while a peer is being verified drops the request instead of
// answering it, which is what the weak pointer on the verification hop is for.
TEST_F(ClientRegistryBaseTest, DestroyedWhileVerificationPendingIsSafe) {
  TestClient client;
  StartInitialize(client, NextConnectionId());

  registry_.reset();

  // The verification reply is already queued, so the sequence has to run for
  // the weak pointer to get its chance to cancel it. Without this the
  // assertion on has_initialize_reply() would hold even if it did not.
  task_environment_.FastForwardUntilNoTasksRemain();

  EXPECT_FALSE(client.has_initialize_reply());
}

// Shutdown tears down live sessions, which is how a client learns the server
// is gone rather than being left with a host that answers nothing.
TEST_F(ClientRegistryBaseTest, DestroyedWithLiveSessionDestroysIt) {
  TestClient client;
  ASSERT_EQ(mojom::BindHostResult::kSuccess,
            BindHost(client, NextConnectionId()));

  registry_.reset();

  EXPECT_TRUE(client.session_destroyed());
}

TEST_F(ClientRegistryBaseTest, KeepsOneSessionPerConnection) {
  const mojo::ReceiverId first_connection = NextConnectionId();
  const mojo::ReceiverId second_connection = NextConnectionId();
  TestClient first;
  TestClient second;
  ASSERT_EQ(mojom::BindHostResult::kSuccess, BindHost(first, first_connection));
  ASSERT_EQ(mojom::BindHostResult::kSuccess,
            BindHost(second, second_connection));

  registry_test_environment_.DisconnectConnection(first_connection);
  ASSERT_TRUE(first.session_destroyed());

  // Only the dropped connection's session goes away.
  EXPECT_FALSE(second.session_destroyed());
}

// A peer that cannot be pinned is refused before it ever reaches the host
// binding call: refusing at accept time is what refuses the connection.
TEST_F(ClientRegistryBaseTest, RefusesConnectionWhosePeerCannotBeCaptured) {
  registry_test_environment_.set_capture_fails(true);
  registry_test_environment_.SetDispatchingConnection(NextConnectionId());
  EXPECT_FALSE(CallAcceptClient());
}

// An Initialize() on a connection the server never accepted has no peer to
// verify. That is not a verdict about the caller, so it must be the retryable
// answer rather than a rejection.
TEST_F(ClientRegistryBaseTest, RefusesClientWithNoCaptureForItsConnection) {
  TestClient client;
  EXPECT_EQ(mojom::InitializeResult::kNotIdentified,
            Initialize(client, NextConnectionId(),
                       /*simulate_connect=*/false));
}

// The dispatch-time capture is how the peer's pid is read, so a capture that
// fails there leaves nothing to resolve against. This is the branch a broken
// platform implementation hits first.
TEST_F(ClientRegistryBaseTest,
       RefusesClientWhosePeerCannotBeCapturedAtDispatch) {
  const mojo::ReceiverId connection = NextConnectionId();
  SimulateConnect(connection,
                  ClientRegistryTestEnvironment::PidForConnection(connection));

  registry_test_environment_.set_capture_fails(true);
  TestClient client;
  EXPECT_EQ(mojom::InitializeResult::kNotIdentified,
            Initialize(client, connection));
}

// The capture is only good for a bounded window, so a connection that sits
// silent past it can no longer initialize.
TEST_F(ClientRegistryBaseTest, RefusesClientAfterItsCaptureExpires) {
  const mojo::ReceiverId connection = NextConnectionId();
  SimulateConnect(connection,
                  ClientRegistryTestEnvironment::PidForConnection(connection));

  task_environment_.FastForwardBy(base::Minutes(5));

  TestClient client;
  EXPECT_EQ(mojom::InitializeResult::kNotIdentified,
            Initialize(client, connection));
}

// A browser process holds one connection per profile and they arrive together,
// so every one of them has to resolve against the capture, not just whichever
// dispatches first. Both verifications are also in flight at once.
TEST_F(ClientRegistryBaseTest, AcceptsSiblingConnectionsFromOneProcess) {
  constexpr base::ProcessId kSharedPid{12345};
  const mojo::ReceiverId first_connection = NextConnectionId();
  const mojo::ReceiverId second_connection = NextConnectionId();

  // Both connections are accepted before either initializes.
  SimulateConnect(first_connection, kSharedPid);
  SimulateConnect(second_connection, kSharedPid);

  TestClient first;
  TestClient second;
  StartInitialize(first, first_connection);
  StartInitialize(second, second_connection);
  ASSERT_FALSE(first.has_initialize_reply());
  ASSERT_FALSE(second.has_initialize_reply());

  EXPECT_EQ(mojom::InitializeResult::kSuccess, first.WaitForInitializeReply());
  EXPECT_EQ(mojom::InitializeResult::kSuccess, second.WaitForInitializeReply());
}

// A capture belongs to the process it was taken for, so a connection reporting
// a different process must not resolve against it.
TEST_F(ClientRegistryBaseTest, DoesNotResolveAgainstAnotherProcessCapture) {
  const mojo::ReceiverId captured = NextConnectionId();
  SimulateConnect(captured, /*pid=*/1);

  // A connection that never went through the accept callback, reporting a pid
  // the registry holds no capture for.
  const mojo::ReceiverId uncaptured = NextConnectionId();
  registry_test_environment_.SetConnectionPid(uncaptured, 2);

  TestClient client;
  EXPECT_EQ(mojom::InitializeResult::kNotIdentified,
            Initialize(client, uncaptured, /*simulate_connect=*/false));

  // The captured connection is unaffected.
  TestClient other;
  EXPECT_EQ(mojom::BindHostResult::kSuccess, BindHost(other, captured));
}

// A pid says which entry to look at; it does not say the entry describes the
// same process. When the two disagree the request must be refused rather than
// verified against a capture that was taken for someone else.
TEST_F(ClientRegistryBaseTest, RefusesClientWhosePidWasRecycled) {
  const mojo::ReceiverId connection = NextConnectionId();

  registry_test_environment_.set_is_same_process(false);
  SimulateConnect(connection,
                  ClientRegistryTestEnvironment::PidForConnection(connection));

  TestClient client;
  EXPECT_EQ(mojom::InitializeResult::kNotIdentified,
            Initialize(client, connection));
}

// The mismatched capture is dropped, so the process that really holds the pid
// now can connect and authenticate on a capture of its own.
TEST_F(ClientRegistryBaseTest, RecapturesAfterPidWasRecycled) {
  constexpr base::ProcessId kSharedPid{12345};

  registry_test_environment_.set_is_same_process(false);
  const mojo::ReceiverId stale_connection = NextConnectionId();
  SimulateConnect(stale_connection, kSharedPid);
  TestClient stale;
  ASSERT_EQ(mojom::InitializeResult::kNotIdentified,
            Initialize(stale, stale_connection));

  registry_test_environment_.set_is_same_process(true);
  const mojo::ReceiverId fresh_connection = NextConnectionId();
  SimulateConnect(fresh_connection, kSharedPid);
  TestClient fresh;
  EXPECT_EQ(mojom::BindHostResult::kSuccess, BindHost(fresh, fresh_connection));
}

// Once a connection has authenticated, its identity belongs to the connection
// rather than to the accept-time capture, so re-binding a host still works long
// after that capture would have expired.
TEST_F(ClientRegistryBaseTest, AllowsRebindingAfterTheCaptureExpires) {
  const mojo::ReceiverId connection = NextConnectionId();
  TestClient first;
  ASSERT_EQ(mojom::BindHostResult::kSuccess, BindHost(first, connection));

  first.DropSessionPipe();
  task_environment_.FastForwardBy(base::Minutes(5));

  // The verdict belongs to the connection, so a rebind must not consult it
  // again: this would refuse if it did.
  registry_test_environment_.set_verification_result(
      ClientProcessIdentity::VerificationResult::kRejected);

  TestClient second;
  EXPECT_EQ(mojom::BindHostResult::kSuccess, BindHost(second, connection));
}

// Dropping the connection drops its identity with it, so the new connection
// with the same receiver id cannot resolve against it and must initialize on a
// fresh capture (which we intentionally leave out). This is not supposed to
// happen in practice, since ReceiverSet never reuses ids, but it is a safety
// check.
TEST_F(ClientRegistryBaseTest, ForgetsIdentityWhenTheConnectionGoesAway) {
  const mojo::ReceiverId connection = NextConnectionId();
  TestClient first;
  ASSERT_EQ(mojom::BindHostResult::kSuccess, BindHost(first, connection));

  registry_test_environment_.DisconnectConnection(connection);
  task_environment_.FastForwardBy(base::Minutes(5));

  TestClient second;
  EXPECT_EQ(mojom::InitializeResult::kNotIdentified,
            Initialize(second, connection, /*simulate_connect=*/false));
}

// A verdict that the peer is not our client reaches the client as a rejection
// on Initialize(), before it has handed over any session handles.
TEST_F(ClientRegistryBaseTest, RejectsClientThatFailsVerification) {
  registry_test_environment_.set_verification_result(
      ClientProcessIdentity::VerificationResult::kRejected);

  TestClient client;
  EXPECT_EQ(mojom::InitializeResult::kRejected,
            Initialize(client, NextConnectionId()));
}

// Not being able to tell must never read as a rejection: it reaches the client
// as the retryable answer, which is what keeps a client whose image was
// replaced mid-update from going permanently unavailable.
TEST_F(ClientRegistryBaseTest, ReportsInconclusiveVerificationAsRetryable) {
  registry_test_environment_.set_verification_result(
      ClientProcessIdentity::VerificationResult::kInconclusive);

  TestClient client;
  EXPECT_EQ(mojom::InitializeResult::kInconclusive,
            Initialize(client, NextConnectionId()));
}

// A verification refusal spends the connection. The entry stays behind on
// purpose: without it, a peer could re-call Initialize() and make the server
// verify it again and again on one connection.
TEST_F(ClientRegistryBaseTest, FailedVerificationSpendsTheConnection) {
  registry_test_environment_.set_verification_result(
      ClientProcessIdentity::VerificationResult::kRejected);

  const mojo::ReceiverId connection = NextConnectionId();
  TestClient first;
  ASSERT_EQ(mojom::InitializeResult::kRejected, Initialize(first, connection));

  registry_test_environment_.set_verification_result(
      ClientProcessIdentity::VerificationResult::kAccepted);

  // Asking again on the same connection is refused whatever the verdict would
  // now be, and no host can be bound either.
  TestClient second;
  registry_test_environment_.SetDispatchingConnection(connection);
  CallInitialize(second);
  EXPECT_EQ(mojom::InitializeResult::kInvalidRequest,
            second.WaitForInitializeReply());

  TestClient third;
  registry_test_environment_.SetDispatchingConnection(connection);
  CallBindHost(third);
  EXPECT_EQ(mojom::BindHostResult::kUninitialized,
            third.WaitForBindHostReply());
}

// A capture that has expired must not hold a later connection from the same
// process to its old deadline.
TEST_F(ClientRegistryBaseTest, ReconnectingAfterExpiryGetsFreshCapture) {
  constexpr base::ProcessId kSharedPid{12345};

  const mojo::ReceiverId first_connection = NextConnectionId();
  SimulateConnect(first_connection, kSharedPid);

  task_environment_.FastForwardBy(base::Minutes(5));

  const mojo::ReceiverId second_connection = NextConnectionId();
  SimulateConnect(second_connection, kSharedPid);

  TestClient client;
  EXPECT_EQ(mojom::BindHostResult::kSuccess,
            BindHost(client, second_connection));
}

}  // namespace brave_vpn::v2
