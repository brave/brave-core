/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_vpn/browser/v2/agent/agent_client.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/task/thread_pool/thread_pool_instance.h"
#include "base/test/bind.h"
#include "base/test/task_environment.h"
#include "base/time/time.h"
#include "brave/components/brave_vpn/browser/v2/agent/test/fake_agent.h"
#include "brave/components/brave_vpn/common/mojom/browser_agent.mojom.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace brave_vpn::v2 {
namespace {
// Time span long enough to run out any retry the client can schedule, since the
// backoff is capped: used where a test asserts that nothing further happens.
constexpr base::TimeDelta kTimePastEveryRetry = base::Minutes(60);

// Time span enough for a queued task or two to run without reaching any timer.
constexpr base::TimeDelta kTimeBriefly = base::Milliseconds(10);

// Time spans of either side of the minimum stable session, which decides
// whether a dropped session ends a run of failures or counts as another failure
// in it.
constexpr base::TimeDelta kTimeShorterThanStableSession = base::Seconds(1);
constexpr base::TimeDelta kTimeLongerThanStableSession = base::Seconds(4);

class TestObserver : public AgentClient::Observer {
 public:
  void OnAgentConnected() override {
    ++connected_count_;
    if (on_connected_) {
      std::move(on_connected_).Run();
    }
    Notify();
  }

  void OnAgentSessionStable() override {
    ++session_stable_count_;
    Notify();
  }

  void OnAgentDisconnected() override {
    ++disconnected_count_;
    Notify();
  }

  void OnAgentConnectionFailed(AgentClient::Error error) override {
    ++failure_count_;
    last_connection_error_ = error;
    Notify();
  }

  void OnAgentNotRunning() override {
    ++not_running_count_;
    Notify();
  }

  // Set to a RunLoop's quit closure for the duration of a wait, so that any
  // notification ends it: a test that takes the wrong path then fails on an
  // assertion instead of running out the harness timeout.
  void set_on_notification(base::RepeatingClosure on_notification) {
    on_notification_ = std::move(on_notification);
  }

  // Runs once, from inside the next OnAgentConnected(): for a test that needs
  // to act while the client is still in the middle of announcing the session.
  void set_on_connected(base::OnceClosure on_connected) {
    on_connected_ = std::move(on_connected);
  }

  int connected_count() const { return connected_count_; }
  int session_stable_count() const { return session_stable_count_; }
  int disconnected_count() const { return disconnected_count_; }
  int failure_count() const { return failure_count_; }
  int not_running_count() const { return not_running_count_; }
  std::optional<AgentClient::Error> last_connection_error() const {
    return last_connection_error_;
  }

 private:
  void Notify() {
    if (on_notification_) {
      on_notification_.Run();
    }
  }

  int connected_count_ = 0;
  int disconnected_count_ = 0;
  int failure_count_ = 0;
  int session_stable_count_ = 0;
  int not_running_count_ = 0;
  std::optional<AgentClient::Error> last_connection_error_;
  base::RepeatingClosure on_notification_;
  base::OnceClosure on_connected_;
};

// Stands in for the service on the receiving end of the agent's calls. Records
// what arrived, and whether |observer| knew of a live session at that moment,
// which is the guarantee the client gives the endpoint it is constructed with.
class TestBrowserEndpoint : public mojom::BrowserEndpoint {
 public:
  explicit TestBrowserEndpoint(const TestObserver* observer)
      : observer_(observer) {}

  int call_count() const { return call_count_; }

  // Calls that arrived before OnAgentConnected() or after
  // OnAgentDisconnected().
  int calls_outside_session() const { return calls_outside_session_; }

  const std::vector<mojom::VpnConnectionState>& connection_states() const {
    return connection_states_;
  }

  // mojom::BrowserEndpoint:
  void OnConnectionStateChanged(
      mojom::VpnConnectionState state,
      const std::optional<std::string>& error_message) override {
    connection_states_.push_back(state);
    RecordCall();
  }
  void OnRegionSelectionChanged(
      mojom::VpnRegionSelectionPtr selection) override {
    RecordCall();
  }
  void OnAutoReconnectStateChanged(bool enabled) override { RecordCall(); }
  void OnSmartProxyRoutingStateChanged(bool enabled) override { RecordCall(); }
  void OnAllowLanTrafficStateChanged(bool enabled) override { RecordCall(); }
  void OnLastHostnameChanged(const std::string& hostname) override {
    RecordCall();
  }

 private:
  void RecordCall() {
    ++call_count_;
    if (observer_->connected_count() == observer_->disconnected_count()) {
      ++calls_outside_session_;
    }
  }

  const raw_ptr<const TestObserver> observer_;
  int call_count_ = 0;
  int calls_outside_session_ = 0;
  std::vector<mojom::VpnConnectionState> connection_states_;
};
}  // namespace

// The connection state machine is tested in unit tests of the ClientBaseTest
// fixture. These tests cover what AgentClient adds on top of it: the browser to
// agent pipes, its observers, and the browser host.
class AgentClientTest : public testing::Test {
 public:
  void SetUp() override { client_ = CreateClient(&observer_, &endpoint_); }

  void TearDown() override {
    if (client_) {
      client_->RemoveObserver(&observer_);
      client_.reset();
    }
    // The connector runs on the thread pool holding an unretained pointer to
    // |agent_|, and posts back here to bind the provider. Both have to have run
    // before either member is destroyed: flush the pool, then this sequence.
    // Safe to drain fully, because the client is already gone and nothing is
    // left to schedule more work.
    base::ThreadPoolInstance::Get()->FlushForTesting();
    task_environment_.FastForwardUntilNoTasksRemain();
  }

 protected:
  std::unique_ptr<AgentClient> CreateClient(TestObserver* observer,
                                            mojom::BrowserEndpoint* endpoint) {
    auto client = AgentClient::CreateForTesting(
        endpoint, agent_.GetServerNameProvider(), agent_.GetConnector(),
        task_environment_.GetMockTickClock());
    client->AddObserver(observer);
    return client;
  }

  // Runs until the next notification of any kind reaches |observer_|.
  void WaitForNotification() {
    observer_.set_on_notification(task_environment_.QuitClosure());
    task_environment_.RunUntilQuit();
    observer_.set_on_notification(base::RepeatingClosure());
  }

  void ConnectAndWait() {
    client_->EnsureConnected();
    WaitForNotification();
  }

  // Calls the browser the way the agent reports the tunnel's state, on the
  // newest session the agent holds.
  void AgentReportsConnectionState(mojom::VpnConnectionState state) {
    agent_.browser_endpoint()->OnConnectionStateChanged(state, std::nullopt);
  }

  // Advances just far enough for the scheduled retry to run and the connect it
  // starts to settle.
  void RunNextScheduledRetry() {
    const base::TimeDelta delay =
        task_environment_.NextMainThreadPendingTaskDelay();
    ASSERT_NE(delay, base::TimeDelta::Max());
    task_environment_.FastForwardBy(delay + kTimeBriefly);
  }

  base::test::TaskEnvironment task_environment_{
      base::test::TaskEnvironment::TimeSource::MOCK_TIME};
  FakeAgent agent_;
  TestObserver observer_;
  TestBrowserEndpoint endpoint_{&observer_};
  std::unique_ptr<AgentClient> client_;
};

TEST_F(AgentClientTest, HandshakeSucceeds) {
  ConnectAndWait();

  EXPECT_EQ(observer_.connected_count(), 1);
  EXPECT_EQ(observer_.not_running_count(), 0);
  EXPECT_EQ(observer_.failure_count(), 0);

  EXPECT_EQ(client_->state(), AgentClient::State::kConnected);
  EXPECT_TRUE(client_->is_connected());
  EXPECT_TRUE(client_->browser_host());

  EXPECT_EQ(agent_.connect_attempts(), 1);
  EXPECT_EQ(agent_.initialize_calls(), 1);
  EXPECT_EQ(agent_.last_protocol_version(), mojom::kProtocolVersion);
  EXPECT_EQ(agent_.bind_browser_host_calls(), 1);
  EXPECT_TRUE(agent_.has_browser_endpoint());
}

TEST_F(AgentClientTest, LosingSessionPipesWhileConnectedReconnects) {
  ConnectAndWait();

  agent_.DropSessionHandles();
  WaitForNotification();

  EXPECT_EQ(observer_.disconnected_count(), 1);
  EXPECT_FALSE(client_->browser_host());
  EXPECT_EQ(client_->state(), AgentClient::State::kWaitingToRetry);
}

// The host pipe is bound before the handshake completes, so the state is what
// gates access to it, not the remote.
TEST_F(AgentClientTest, HostIsNotPublishedBeforeItIsBound) {
  agent_.set_bind_browser_host_result(std::nullopt);
  client_->EnsureConnected();
  task_environment_.FastForwardBy(kTimeBriefly);

  ASSERT_TRUE(agent_.has_held_bind_browser_host_request());
  EXPECT_EQ(client_->state(), AgentClient::State::kConnecting);
  EXPECT_FALSE(client_->browser_host());
  EXPECT_EQ(observer_.connected_count(), 0);
}

TEST_F(AgentClientTest, UnreachableAgentIsRetriedUntilItAppears) {
  agent_.set_transport_fails(true);
  ConnectAndWait();

  EXPECT_EQ(observer_.not_running_count(), 1);
  EXPECT_EQ(client_->state(), AgentClient::State::kWaitingToRetry);
  EXPECT_FALSE(client_->browser_host());
  // Nothing was ever up, so there is no session loss to report.
  EXPECT_EQ(observer_.disconnected_count(), 0);

  agent_.set_transport_fails(false);
  task_environment_.FastForwardBy(kTimePastEveryRetry);

  EXPECT_GT(agent_.connect_attempts(), 1);
  EXPECT_EQ(client_->state(), AgentClient::State::kConnected);
  EXPECT_EQ(observer_.connected_count(), 1);

  // An outage that resolved on its own is not worth telling anyone about.
  EXPECT_EQ(observer_.failure_count(), 0);
}

TEST_F(AgentClientTest, ConnectionFailureReachesObservers) {
  agent_.set_initialize_result(mojom::InitializeResult::kRejected);
  ConnectAndWait();

  EXPECT_EQ(observer_.failure_count(), 1);
  EXPECT_EQ(observer_.last_connection_error(),
            AgentClient::Error::kClientRejected);
  EXPECT_EQ(observer_.connected_count(), 0);
  EXPECT_FALSE(client_->browser_host());
}

// The reason the provider pipe is held open in the terminal state: the verdict
// belongs to that agent binary, so its replacement gets a fresh answer. This is
// how a browser that updated ahead of a running agent recovers without being
// restarted.
TEST_F(AgentClientTest, RefusedClientReconnectsWhenAgentIsReplaced) {
  agent_.set_initialize_result(mojom::InitializeResult::kVersionMismatch);
  ConnectAndWait();
  ASSERT_EQ(client_->state(), AgentClient::State::kUnavailable);

  // The refusing agent exits and a newer one takes its place.
  agent_.set_initialize_result(mojom::InitializeResult::kSuccess);
  agent_.CloseAllConnections();
  WaitForNotification();

  EXPECT_EQ(observer_.connected_count(), 1);
  EXPECT_EQ(client_->state(), AgentClient::State::kConnected);
  EXPECT_TRUE(client_->browser_host());
}

// Acceptance is not evidence that connecting works; staying connected is.
TEST_F(AgentClientTest, SessionIsReportedStableOnlyAfterItLasted) {
  ConnectAndWait();
  ASSERT_EQ(observer_.connected_count(), 1);
  EXPECT_EQ(observer_.session_stable_count(), 0);

  task_environment_.FastForwardBy(kTimeShorterThanStableSession);
  EXPECT_EQ(observer_.session_stable_count(), 0);

  task_environment_.FastForwardBy(kTimeLongerThanStableSession);
  EXPECT_EQ(observer_.session_stable_count(), 1);
}

// The endpoint is paused until the handshake completes, so it cannot report its
// pipe closing; the host pipe is the one that has to notice the session is
// gone, before a successful bind would publish it.
TEST_F(AgentClientTest, HostPipeLossDuringHandshakeIsNoticed) {
  agent_.set_bind_browser_host_result(std::nullopt);
  client_->EnsureConnected();
  task_environment_.FastForwardBy(kTimeBriefly);
  ASSERT_TRUE(agent_.has_held_bind_browser_host_request());

  agent_.DropSessionHandles();
  task_environment_.FastForwardBy(kTimeBriefly);
  agent_.AnswerHeldBindBrowserHostRequest(mojom::BindHostResult::kSuccess);
  task_environment_.FastForwardBy(kTimeBriefly);

  EXPECT_EQ(observer_.connected_count(), 0);
}

// What the agent sends over a live session reaches the endpoint the client was
// constructed with, in the order it was sent.
TEST_F(AgentClientTest, AgentCallsReachTheEndpoint) {
  ConnectAndWait();
  ASSERT_EQ(client_->state(), AgentClient::State::kConnected);

  AgentReportsConnectionState(mojom::VpnConnectionState::kConnecting);
  AgentReportsConnectionState(mojom::VpnConnectionState::kConnected);
  task_environment_.FastForwardBy(kTimeBriefly);

  EXPECT_EQ(endpoint_.connection_states(),
            (std::vector<mojom::VpnConnectionState>{
                mojom::VpnConnectionState::kConnecting,
                mojom::VpnConnectionState::kConnected}));
  EXPECT_EQ(endpoint_.calls_outside_session(), 0);
}

// The real agent sends its current state before it answers BindBrowserHost(),
// and nothing orders the endpoint's pipe against the reply's anyway. The
// endpoint must hear none of it until observers know there is a session, and
// all of it afterwards.
TEST_F(AgentClientTest, AgentCallsSentBeforeBindReplyAreHeldUntilConnected) {
  agent_.set_bind_browser_host_result(std::nullopt);
  client_->EnsureConnected();
  task_environment_.FastForwardBy(kTimeBriefly);
  ASSERT_TRUE(agent_.has_held_bind_browser_host_request());

  AgentReportsConnectionState(mojom::VpnConnectionState::kConnecting);
  AgentReportsConnectionState(mojom::VpnConnectionState::kConnected);
  task_environment_.FastForwardBy(kTimeBriefly);
  ASSERT_EQ(client_->state(), AgentClient::State::kConnecting);
  EXPECT_EQ(endpoint_.call_count(), 0);

  agent_.AnswerHeldBindBrowserHostRequest(mojom::BindHostResult::kSuccess);
  task_environment_.FastForwardBy(kTimeBriefly);

  ASSERT_EQ(observer_.connected_count(), 1);
  EXPECT_EQ(endpoint_.connection_states(),
            (std::vector<mojom::VpnConnectionState>{
                mojom::VpnConnectionState::kConnecting,
                mojom::VpnConnectionState::kConnected}));
  EXPECT_EQ(endpoint_.calls_outside_session(), 0);
}

// Reset() ends the session on the spot: a call the agent has already sent, but
// the client has not dispatched yet, is not delivered afterwards.
TEST_F(AgentClientTest, AgentCallsAreNotDeliveredAfterReset) {
  ConnectAndWait();
  ASSERT_EQ(client_->state(), AgentClient::State::kConnected);

  AgentReportsConnectionState(mojom::VpnConnectionState::kConnected);
  client_->Reset();
  ASSERT_EQ(observer_.disconnected_count(), 1);

  task_environment_.FastForwardBy(kTimeBriefly);
  EXPECT_EQ(endpoint_.call_count(), 0);
}

// The endpoint is bound once per session, so a session that follows a lost one
// has to be served like the first.
TEST_F(AgentClientTest, EndpointIsServedAgainAfterReconnect) {
  ConnectAndWait();
  ASSERT_EQ(client_->state(), AgentClient::State::kConnected);

  agent_.CloseAllConnections();
  WaitForNotification();
  ASSERT_EQ(observer_.disconnected_count(), 1);
  RunNextScheduledRetry();
  ASSERT_EQ(client_->state(), AgentClient::State::kConnected);

  AgentReportsConnectionState(mojom::VpnConnectionState::kConnected);
  task_environment_.FastForwardBy(kTimeBriefly);

  EXPECT_EQ(endpoint_.call_count(), 1);
  EXPECT_EQ(endpoint_.calls_outside_session(), 0);
}

// Several clients per browser process is the expected arrangement, since the
// agent keys sessions by connection.
TEST_F(AgentClientTest, TwoClientsGetIndependentSessions) {
  TestObserver second_observer;
  TestBrowserEndpoint second_endpoint(&second_observer);
  std::unique_ptr<AgentClient> second_client =
      CreateClient(&second_observer, &second_endpoint);

  ConnectAndWait();
  second_client->EnsureConnected();
  task_environment_.FastForwardBy(kTimeBriefly);

  EXPECT_TRUE(client_->is_connected());
  EXPECT_TRUE(second_client->is_connected());
  EXPECT_EQ(agent_.connection_count(), 2u);
  EXPECT_EQ(agent_.session_count(), 2u);
  EXPECT_EQ(agent_.bind_browser_host_calls(), 2);

  // Each session calls back into its own client's endpoint. The newest one
  // the agent holds is the second client's.
  AgentReportsConnectionState(mojom::VpnConnectionState::kConnected);
  task_environment_.FastForwardBy(kTimeBriefly);
  EXPECT_EQ(second_endpoint.call_count(), 1);
  EXPECT_EQ(endpoint_.call_count(), 0);

  // One going away leaves the other alone.
  second_client->Reset();
  task_environment_.FastForwardBy(kTimeBriefly);
  EXPECT_TRUE(client_->is_connected());
  EXPECT_EQ(agent_.connection_count(), 1u);

  second_client->RemoveObserver(&second_observer);
}

TEST_F(AgentClientTest, DestroyedFromConnectedNotificationIsSafe) {
  agent_.set_bind_browser_host_result(std::nullopt);
  client_->EnsureConnected();
  task_environment_.FastForwardBy(kTimeBriefly);
  ASSERT_TRUE(agent_.has_held_bind_browser_host_request());

  // Something for the client to let through, were it to carry on.
  AgentReportsConnectionState(mojom::VpnConnectionState::kConnected);

  observer_.set_on_connected(
      base::BindLambdaForTesting([&] { client_.reset(); }));
  agent_.AnswerHeldBindBrowserHostRequest(mojom::BindHostResult::kSuccess);
  task_environment_.FastForwardBy(kTimeBriefly);

  EXPECT_EQ(observer_.connected_count(), 1);
  EXPECT_FALSE(client_);

  // Destruction is not a disconnection anyone is told about.
  EXPECT_EQ(observer_.disconnected_count(), 0);
  EXPECT_EQ(endpoint_.call_count(), 0);
}

}  // namespace brave_vpn::v2
