/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_vpn/common/v2/client_base.h"

#include <atomic>
#include <memory>
#include <optional>
#include <utility>

#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/location.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool/thread_pool_instance.h"
#include "base/test/bind.h"
#include "base/test/task_environment.h"
#include "base/time/tick_clock.h"
#include "base/time/time.h"
#include "brave/components/brave_vpn/common/mojom/handshake.mojom.h"
#include "brave/components/brave_vpn/common/v2/server_process_identity.h"
#include "brave/components/brave_vpn/common/v2/test/fake_server_process_identity.h"
#include "mojo/public/cpp/platform/named_platform_channel.h"
#include "mojo/public/cpp/platform/platform_handle.h"
#include "mojo/public/cpp/system/message_pipe.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace brave_vpn::v2 {
namespace {
// Time span long enough to run out any retry the client can schedule, since the
// backoff is capped: used where a test asserts that nothing further happens.
constexpr base::TimeDelta kTimePastEveryRetry = base::Minutes(60);

// Time span enough for a queued task or two to run without reaching any timer.
constexpr base::TimeDelta kTimeBriefly = base::Milliseconds(10);

// Time span between the first and second retry windows, to assert that the
// backoff is growing.
constexpr base::TimeDelta kTimeBetweenRetryWindows = base::Seconds(10);

// Time span in which the failing client is still under the persistent
// threshold.
constexpr base::TimeDelta kTimeBeforePersistentFailure = base::Seconds(20);

// Time spans of either side of the minimum stable session, which decides
// whether a dropped session ends a run of failures or counts as another failure
// in it.
constexpr base::TimeDelta kTimeShorterThanStableSession = base::Seconds(1);
constexpr base::TimeDelta kTimeLongerThanStableSession = base::Seconds(4);

// A first retry delay is at most the backoff's initial delay, so anything
// higher than this can only come from a run of failures that wasn't cleared.
constexpr base::TimeDelta kLongestFirstRetryDelay = base::Seconds(1);

// Stands in for the transport, which a production Connector establishes off
// sequence. Everything here is read there, hence the atomics.
class FakeConnector {
 public:
  ClientBase::ServerNameProvider GetServerNameProvider() {
    return base::BindRepeating(&FakeConnector::GetServerName,
                               base::Unretained(this));
  }

  ClientBase::Connector GetConnector() {
    return base::BindRepeating(&FakeConnector::Connect, base::Unretained(this));
  }

  // "false" models a session the server cannot be reached in on any attempt.
  void set_server_name_available(bool available) {
    server_name_available_.store(available);
  }

  // "true" models a server that is not running.
  void set_transport_fails(bool fails) { transport_fails_.store(fails); }

  // What verifying the server answers, or null to model a transport that comes
  // up with no identity to verify against.
  void set_identity_result(
      std::optional<ServerProcessIdentity::VerificationResult> result) {
    identity_result_.store(result);
  }

  // Attempts to establish the transport, failed ones included.
  int connect_attempts() const { return connect_attempts_.load(); }

 private:
  std::optional<mojo::NamedPlatformChannel::ServerName> GetServerName() {
    if (!server_name_available_.load()) {
      return std::nullopt;
    }
    return mojo::NamedPlatformChannel::ServerNameFromUTF8("fake-server");
  }

  std::optional<ClientBase::Transport> Connect(
      const mojo::NamedPlatformChannel::ServerName& server_name) {
    connect_attempts_.fetch_add(1);
    if (transport_fails_.load()) {
      return std::nullopt;
    }
    ClientBase::Transport transport;
    if (const std::optional<ServerProcessIdentity::VerificationResult> result =
            identity_result_.load()) {
      transport.identity = std::make_unique<FakeServerProcessIdentity>(*result);
    }
    // Only has to be valid: StubClient never reads from it.
    mojo::MessagePipe pipe;
    transport.pipe = std::move(pipe.handle1);
    return transport;
  }

  std::atomic<bool> server_name_available_{true};
  std::atomic<bool> transport_fails_{false};
  std::atomic<std::optional<ServerProcessIdentity::VerificationResult>>
      identity_result_{ServerProcessIdentity::VerificationResult::kAccepted};
  std::atomic<int> connect_attempts_{0};
};

// The smallest ClientBase subclass, and the server's side of the handshake
// with it. Speaks no contract: it keeps what each hook hands over, answers the
// handshake as configured, and lets a test drop the pipes. Answers and dropped
// pipes arrive as posted tasks, as Mojo delivers them, and none is delivered
// once the pipe it came on has been reset, as with a reset remote.
class StubClient : public ClientBase {
 public:
  class Observer {
   public:
    virtual ~Observer() = default;

    virtual void OnConnected() = 0;
    virtual void OnSessionStable() = 0;
    virtual void OnDisconnected() = 0;
    virtual void OnNotRunning() = 0;
    virtual void OnConnectionFailed(Error error) = 0;
    virtual void OnSessionResumed() = 0;
  };

  // |observer| must outlive the client.
  StubClient(Observer* observer,
             ServerNameProvider server_name_provider,
             Connector connector,
             const base::TickClock* tick_clock)
      : ClientBase(std::move(server_name_provider),
                   std::move(connector),
                   tick_clock),
        observer_(observer) {}

  // The answer to Initialize(), or nullopt to withhold it. Defaults to
  // kSuccess.
  void set_initialize_result(std::optional<mojom::InitializeResult> result) {
    initialize_result_ = result;
  }

  // The answer to binding the host, or nullopt to withhold it. Defaults to
  // kSuccess.
  void set_bind_host_result(std::optional<mojom::BindHostResult> result) {
    bind_host_result_ = result;
  }

  // Answers a binding withheld by set_bind_host_result(std::nullopt).
  void AnswerHeldBindHost(mojom::BindHostResult result) {
    Post(&StubClient::DeliverBindHost, provider_generation_, result);
  }

  // The server drops the session without exiting.
  void ServerDropsSession() {
    Post(&StubClient::DeliverSessionDisconnect, session_generation_);
  }

  // The server exits: the session pipes go, then the provider. One task, so
  // nothing is left queued once the client has torn the connection down.
  void ServerExits() {
    Post(&StubClient::DeliverServerExit, session_generation_,
         provider_generation_);
  }

  bool has_held_initialize() const { return !initialize_callback_.is_null(); }
  bool has_held_bind_host() const { return !bind_host_callback_.is_null(); }
  bool has_provider() const { return provider_pipe_.is_valid(); }
  bool has_session() const { return has_session_; }
  int initialize_calls() const { return initialize_calls_; }
  int bind_host_calls() const { return bind_host_calls_; }

 private:
  template <typename... Args>
  void Post(void (StubClient::*method)(int, Args...),
            int generation,
            Args... args) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(method, weak_factory_.GetWeakPtr(),
                                  generation, args...));
  }

  // Each runs what it delivers last, as that may destroy this object.
  void DeliverInitialize(int generation, mojom::InitializeResult result) {
    if (generation == provider_generation_ && initialize_callback_) {
      std::move(initialize_callback_).Run(result);
    }
  }

  void DeliverBindHost(int generation, mojom::BindHostResult result) {
    if (generation == provider_generation_ && bind_host_callback_) {
      std::move(bind_host_callback_).Run(result);
    }
  }

  void DeliverProviderDisconnect(int generation) {
    if (generation == provider_generation_ && provider_disconnect_handler_) {
      std::move(provider_disconnect_handler_).Run();
    }
  }

  void DeliverSessionDisconnect(int generation) {
    if (generation == session_generation_ && session_disconnect_handler_) {
      std::move(session_disconnect_handler_).Run();
    }
  }

  void DeliverServerExit(int session_generation, int provider_generation) {
    base::WeakPtr<StubClient> weak_this = weak_factory_.GetWeakPtr();
    DeliverSessionDisconnect(session_generation);
    if (weak_this) {
      DeliverProviderDisconnect(provider_generation);
    }
  }

  // ClientBase overrides:
  void BindProviderAndInitialize(mojo::ScopedMessagePipeHandle pipe,
                                 mojo::PlatformHandle identity_channel,
                                 InitializeCallback callback) override {
    ++initialize_calls_;
    provider_pipe_ = std::move(pipe);
    provider_disconnect_handler_ = GetProviderDisconnectHandler();
    initialize_callback_ = std::move(callback);
    if (initialize_result_) {
      Post(&StubClient::DeliverInitialize, provider_generation_,
           *initialize_result_);
    }
  }

  void BindHost(BindHostCallback callback) override {
    ++bind_host_calls_;
    has_session_ = true;
    session_disconnect_handler_ =
        GetSessionPipeDisconnectHandler("session pipe closed");
    bind_host_callback_ = std::move(callback);
    if (bind_host_result_) {
      Post(&StubClient::DeliverBindHost, provider_generation_,
           *bind_host_result_);
    }
  }

  void ResumeSession() override { observer_->OnSessionResumed(); }

  void ResetSessionPipes() override {
    ++session_generation_;
    has_session_ = false;
    session_disconnect_handler_.Reset();
  }

  void ResetProvider() override {
    ++provider_generation_;
    provider_pipe_.reset();
    provider_disconnect_handler_.Reset();
    initialize_callback_.Reset();
    bind_host_callback_.Reset();
  }

  // May destroy this object, so nothing is touched afterwards.
  void OnServerConnected() override { observer_->OnConnected(); }
  void OnServerSessionStable() override { observer_->OnSessionStable(); }
  void OnServerDisconnected() override { observer_->OnDisconnected(); }
  void OnServerNotRunning() override { observer_->OnNotRunning(); }
  void OnServerConnectionFailed(Error error) override {
    observer_->OnConnectionFailed(error);
  }

  std::optional<mojom::InitializeResult> initialize_result_ =
      mojom::InitializeResult::kSuccess;
  std::optional<mojom::BindHostResult> bind_host_result_ =
      mojom::BindHostResult::kSuccess;
  mojo::ScopedMessagePipeHandle provider_pipe_;
  base::OnceClosure provider_disconnect_handler_;
  base::OnceClosure session_disconnect_handler_;
  InitializeCallback initialize_callback_;
  BindHostCallback bind_host_callback_;
  // Bumped by each reset: what was posted for the reset pipe gets dropped.
  int provider_generation_ = 0;
  int session_generation_ = 0;
  bool has_session_ = false;
  int initialize_calls_ = 0;
  int bind_host_calls_ = 0;
  const raw_ptr<Observer> observer_;
  base::WeakPtrFactory<StubClient> weak_factory_{this};
};

class TestObserver : public StubClient::Observer {
 public:
  void OnConnected() override {
    ++connected_count_;
    if (on_connected_) {
      std::move(on_connected_).Run();
    }
    Notify();
  }

  void OnSessionStable() override {
    ++session_stable_count_;
    Notify();
  }

  void OnDisconnected() override {
    ++disconnected_count_;
    Notify();
  }

  void OnConnectionFailed(ClientBase::Error error) override {
    ++failure_count_;
    last_connection_error_ = error;
    Notify();
  }

  void OnNotRunning() override {
    ++not_running_count_;
    Notify();
  }

  // Not a ClientBase notification, so it doesn't end a wait.
  void OnSessionResumed() override {
    ++resumed_count_;
    if (connected_count_ == disconnected_count_) {
      ++resumed_outside_session_;
    }
  }

  // Set to a RunLoop's quit closure for the duration of a wait, so that any
  // notification ends it: a test that takes the wrong path then fails on an
  // assertion instead of running out the harness timeout.
  void set_on_notification(base::RepeatingClosure on_notification) {
    on_notification_ = std::move(on_notification);
  }

  // Runs once, from inside the next OnConnected(): for a test that needs
  // to act while the client is still in the middle of announcing the session.
  void set_on_connected(base::OnceClosure on_connected) {
    on_connected_ = std::move(on_connected);
  }

  int connected_count() const { return connected_count_; }
  int session_stable_count() const { return session_stable_count_; }
  int disconnected_count() const { return disconnected_count_; }
  int failure_count() const { return failure_count_; }
  int not_running_count() const { return not_running_count_; }
  int resumed_count() const { return resumed_count_; }
  // Resumes that came before OnConnected() or after OnDisconnected().
  int resumed_outside_session() const { return resumed_outside_session_; }
  std::optional<ClientBase::Error> last_connection_error() const {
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
  int resumed_count_ = 0;
  int resumed_outside_session_ = 0;
  std::optional<ClientBase::Error> last_connection_error_;
  base::RepeatingClosure on_notification_;
  base::OnceClosure on_connected_;
};
}  // namespace

class ClientBaseTest : public testing::Test {
 public:
  void SetUp() override { client_ = CreateClient(&observer_); }

  void TearDown() override {
    client_.reset();
    // The connector runs on the thread pool holding an unretained pointer to
    // |connector_|, so it has to have run before that member is destroyed.
    // Safe to drain fully, because the client is already gone and nothing is
    // left to schedule more work.
    base::ThreadPoolInstance::Get()->FlushForTesting();
    task_environment_.FastForwardUntilNoTasksRemain();
  }

 protected:
  std::unique_ptr<StubClient> CreateClient(TestObserver* observer) {
    return std::make_unique<StubClient>(
        observer, connector_.GetServerNameProvider(), connector_.GetConnector(),
        task_environment_.GetMockTickClock());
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

  // Advances just far enough for the scheduled retry to run and the connect it
  // starts to settle.
  void RunNextScheduledRetry() {
    const base::TimeDelta delay =
        task_environment_.NextMainThreadPendingTaskDelay();
    ASSERT_NE(delay, base::TimeDelta::Max());
    task_environment_.FastForwardBy(delay + kTimeBriefly);
  }

  // Every refusal is terminal in the same way, whatever the server's reason and
  // whichever call it came from.
  void ExpectRefusalIsTerminal(mojom::InitializeResult result,
                               ClientBase::Error expected_error) {
    client_->set_initialize_result(result);
    ExpectTerminalRefusalAfterConnect(expected_error);
  }

  void ExpectRefusalIsTerminal(mojom::BindHostResult result,
                               ClientBase::Error expected_error) {
    client_->set_bind_host_result(result);
    ExpectTerminalRefusalAfterConnect(expected_error);
  }

  void ExpectRefusalIsTerminal(ServerProcessIdentity::VerificationResult result,
                               ClientBase::Error expected_error) {
    connector_.set_identity_result(result);
    ExpectTerminalRefusalAfterConnect(expected_error);
  }

  void ExpectTerminalRefusalAfterConnect(ClientBase::Error expected_error) {
    ConnectAndWait();

    EXPECT_EQ(observer_.failure_count(), 1);
    EXPECT_EQ(observer_.last_connection_error(), expected_error);
    EXPECT_EQ(observer_.connected_count(), 0);
    EXPECT_EQ(client_->state(), ClientBase::State::kUnavailable);

    // No retry, however long we wait or however often we ask.
    const int attempts = connector_.connect_attempts();
    client_->EnsureConnected();
    task_environment_.FastForwardBy(kTimePastEveryRetry);
    EXPECT_EQ(connector_.connect_attempts(), attempts);
    EXPECT_EQ(client_->state(), ClientBase::State::kUnavailable);
  }

  base::test::TaskEnvironment task_environment_{
      base::test::TaskEnvironment::TimeSource::MOCK_TIME};
  FakeConnector connector_;
  TestObserver observer_;
  std::unique_ptr<StubClient> client_;
};

// Constructing a client must not reach for the server: a client is created
// well ahead of being needed.
TEST_F(ClientBaseTest, InitiallyIdle) {
  EXPECT_EQ(client_->state(), ClientBase::State::kDisconnected);
  EXPECT_EQ(connector_.connect_attempts(), 0);
}

TEST_F(ClientBaseTest, HandshakeSucceeds) {
  ConnectAndWait();

  EXPECT_EQ(observer_.connected_count(), 1);
  EXPECT_EQ(observer_.not_running_count(), 0);
  EXPECT_EQ(observer_.failure_count(), 0);

  EXPECT_EQ(client_->state(), ClientBase::State::kConnected);
  EXPECT_TRUE(client_->is_connected());

  EXPECT_EQ(connector_.connect_attempts(), 1);
  EXPECT_EQ(client_->initialize_calls(), 1);
  EXPECT_EQ(client_->bind_host_calls(), 1);
  EXPECT_TRUE(client_->has_session());
}

TEST_F(ClientBaseTest, EnsureConnectedIsIdempotent) {
  client_->EnsureConnected();
  client_->EnsureConnected();
  client_->EnsureConnected();
  WaitForNotification();

  EXPECT_EQ(observer_.connected_count(), 1);
  EXPECT_EQ(connector_.connect_attempts(), 1);
  EXPECT_EQ(client_->initialize_calls(), 1);
  EXPECT_EQ(client_->bind_host_calls(), 1);
}

TEST_F(ClientBaseTest, LosingSessionPipesWhileConnectedReconnects) {
  ConnectAndWait();

  client_->ServerDropsSession();
  WaitForNotification();

  EXPECT_EQ(observer_.disconnected_count(), 1);
  EXPECT_EQ(client_->state(), ClientBase::State::kWaitingToRetry);
}

// The host pipe is bound before the handshake completes, so the state is what
// tells a subclass whether the host is usable, not the pipe.
TEST_F(ClientBaseTest, NothingIsAnnouncedBeforeTheHostIsBound) {
  client_->set_bind_host_result(std::nullopt);
  client_->EnsureConnected();
  task_environment_.FastForwardBy(kTimeBriefly);

  ASSERT_TRUE(client_->has_held_bind_host());
  EXPECT_EQ(client_->state(), ClientBase::State::kConnecting);
  EXPECT_EQ(observer_.connected_count(), 0);
}

TEST_F(ClientBaseTest, UnreachableServerIsRetriedUntilItAppears) {
  connector_.set_transport_fails(true);
  ConnectAndWait();

  EXPECT_EQ(observer_.not_running_count(), 1);
  EXPECT_EQ(client_->state(), ClientBase::State::kWaitingToRetry);
  // Nothing was ever up, so there is no session loss to report.
  EXPECT_EQ(observer_.disconnected_count(), 0);

  connector_.set_transport_fails(false);
  task_environment_.FastForwardBy(kTimePastEveryRetry);

  EXPECT_GT(connector_.connect_attempts(), 1);
  EXPECT_EQ(client_->state(), ClientBase::State::kConnected);
  EXPECT_EQ(observer_.connected_count(), 1);

  // An outage that resolved on its own is not worth telling anyone about.
  EXPECT_EQ(observer_.failure_count(), 0);
}

// The owner reacts to this by trying to start the server, so it has to be one
// notification per run of failures rather than one per attempt.
TEST_F(ClientBaseTest, NotRunningIsNotifiedOncePerRunOfFailures) {
  connector_.set_transport_fails(true);
  ConnectAndWait();
  ASSERT_EQ(observer_.not_running_count(), 1);

  task_environment_.FastForwardBy(kTimePastEveryRetry);
  ASSERT_GT(connector_.connect_attempts(), 2);
  EXPECT_EQ(observer_.not_running_count(), 1);

  // A success ends the run; the next failure after it is a new one.
  connector_.set_transport_fails(false);
  task_environment_.FastForwardBy(kTimePastEveryRetry);
  ASSERT_EQ(client_->state(), ClientBase::State::kConnected);

  connector_.set_transport_fails(true);
  client_->ServerExits();
  task_environment_.FastForwardBy(kTimePastEveryRetry);

  EXPECT_EQ(observer_.session_stable_count(), 1);
  EXPECT_EQ(observer_.not_running_count(), 2);
}

// Reaching the server answers an outstanding launch request, even if the
// session it established is too short to end the run of failures. Otherwise a
// server that dies right after connecting would be started once and then left
// alone for the rest of the run.
TEST_F(ClientBaseTest, ShortSessionStillAllowsAnotherLaunchRequest) {
  connector_.set_transport_fails(true);
  ConnectAndWait();
  ASSERT_EQ(observer_.not_running_count(), 1);

  connector_.set_transport_fails(false);
  RunNextScheduledRetry();
  ASSERT_EQ(client_->state(), ClientBase::State::kConnected);

  task_environment_.FastForwardBy(kTimeShorterThanStableSession);
  connector_.set_transport_fails(true);
  client_->ServerExits();
  task_environment_.FastForwardBy(kTimePastEveryRetry);

  EXPECT_EQ(observer_.session_stable_count(), 0);
  EXPECT_EQ(observer_.not_running_count(), 2);
}

TEST_F(ClientBaseTest, RetryDelayGrowsWhileFailing) {
  connector_.set_transport_fails(true);
  ConnectAndWait();

  const int before_first_window = connector_.connect_attempts();
  task_environment_.FastForwardBy(kTimeBetweenRetryWindows);
  const int first_window = connector_.connect_attempts() - before_first_window;

  task_environment_.FastForwardBy(kTimeBetweenRetryWindows);
  const int second_window =
      connector_.connect_attempts() - first_window - before_first_window;

  EXPECT_GT(first_window, 0);
  EXPECT_GT(first_window, second_window);
}

// A run of failures ends once a session has lasted kMinStableSession, so a ramp
// climbed before connecting is not inherited by the failures that follow it.
// The drop is not what clears it: one that came sooner would've counted as
// another failure in the same run.
TEST_F(ClientBaseTest, ConnectedSessionResetsTheBackoff) {
  // Climb the ramp first, so that inheriting it would be visible.
  connector_.set_transport_fails(true);
  ConnectAndWait();
  task_environment_.FastForwardBy(kTimePastEveryRetry);
  ASSERT_GT(connector_.connect_attempts(), 2);

  connector_.set_transport_fails(false);
  task_environment_.FastForwardBy(kTimePastEveryRetry);
  ASSERT_EQ(client_->state(), ClientBase::State::kConnected);

  // Drop the session and make the next attempt fail, so the client stops in
  // kWaitingToRetry with a delay we can time.
  connector_.set_transport_fails(true);
  client_->ServerExits();
  WaitForNotification();
  ASSERT_EQ(observer_.disconnected_count(), 1);
  ASSERT_EQ(client_->state(), ClientBase::State::kWaitingToRetry);

  // Well under the capped delay the old ramp had reached, but over the first
  // delay of a fresh one.
  const int attempts = connector_.connect_attempts();
  task_environment_.FastForwardBy(base::Seconds(2));
  EXPECT_GT(connector_.connect_attempts(), attempts);
}

// A session that ran for a while and then dropped is not evidence that
// reconnecting will fail, so each drop starts the ramp over.
TEST_F(ClientBaseTest, StableSessionsKeepTheBackoffAtItsFirstDelay) {
  ConnectAndWait();
  ASSERT_EQ(client_->state(), ClientBase::State::kConnected);

  for (int i = 0; i < 3; ++i) {
    task_environment_.FastForwardBy(kTimeLongerThanStableSession);
    client_->ServerExits();
    WaitForNotification();
    ASSERT_EQ(client_->state(), ClientBase::State::kWaitingToRetry)
        << "drop " << i;

    EXPECT_LE(task_environment_.NextMainThreadPendingTaskDelay(),
              kLongestFirstRetryDelay)
        << "drop " << i;

    RunNextScheduledRetry();
    ASSERT_EQ(client_->state(), ClientBase::State::kConnected)
        << "reconnect " << i;
  }
}

// The opposite case, and the one a server that crashes on startup produces:
// sessions that die immediately are part of the run of failures rather than
// evidence against it. Were they to clear it, the client would reconnect on
// the initial delay forever and never report anything.
TEST_F(ClientBaseTest, ShortSessionsDoNotResetTheBackoff) {
  ConnectAndWait();
  ASSERT_EQ(client_->state(), ClientBase::State::kConnected);

  constexpr int kShortSessions = 5;
  for (int i = 0; i < kShortSessions; ++i) {
    task_environment_.FastForwardBy(kTimeShorterThanStableSession);
    client_->ServerExits();
    WaitForNotification();
    ASSERT_EQ(client_->state(), ClientBase::State::kWaitingToRetry)
        << "drop " << i;

    if (i + 1 == kShortSessions) {
      break;
    }
    RunNextScheduledRetry();
    ASSERT_EQ(client_->state(), ClientBase::State::kConnected)
        << "reconnect " << i;
  }

  // Five failures in one run puts the next delay well past a first delay,
  // whose ceiling is the backoff's initial delay.
  EXPECT_GT(task_environment_.NextMainThreadPendingTaskDelay(),
            kLongestFirstRetryDelay);

  // Every session died inside its window, so none of them ever counted.
  EXPECT_EQ(observer_.session_stable_count(), 0);
}

// A session lost inside a crash loop's stability window is a server that cannot
// stay up rather than one that went quiet, so that is the verdict the customer
// gets, even though what the client observed was a dropped pipe.
TEST_F(ClientBaseTest, CrashLoopIsReportedAsUnstable) {
  ConnectAndWait();
  ASSERT_EQ(client_->state(), ClientBase::State::kConnected);

  constexpr int kShortSessions = 30;
  int cycles = 0;
  for (; cycles < kShortSessions; ++cycles) {
    task_environment_.FastForwardBy(kTimeShorterThanStableSession);
    client_->ServerExits();
    WaitForNotification();
    ASSERT_EQ(client_->state(), ClientBase::State::kWaitingToRetry)
        << "drop " << cycles;

    if (observer_.failure_count() > 0) {
      break;
    }
    RunNextScheduledRetry();
    ASSERT_EQ(client_->state(), ClientBase::State::kConnected)
        << "reconnect " << cycles;
  }
  ASSERT_LT(cycles, kShortSessions) << "the run of failures was never reported";

  EXPECT_EQ(observer_.failure_count(), 1);
  EXPECT_EQ(observer_.last_connection_error(),
            ClientBase::Error::kServerUnstable);
  // Every session died inside its window, so none of them ever counted.
  EXPECT_EQ(observer_.session_stable_count(), 0);
}

TEST_F(ClientBaseTest, VersionMismatchIsTerminal) {
  ExpectRefusalIsTerminal(mojom::InitializeResult::kVersionMismatch,
                          ClientBase::Error::kClientRejected);
}

TEST_F(ClientBaseTest, RejectionIsTerminal) {
  ExpectRefusalIsTerminal(mojom::InitializeResult::kRejected,
                          ClientBase::Error::kClientRejected);
}

TEST_F(ClientBaseTest, InvalidRequestIsTerminal) {
  ExpectRefusalIsTerminal(mojom::InitializeResult::kInvalidRequest,
                          ClientBase::Error::kUnexpectedBehavior);
}

TEST_F(ClientBaseTest, UninitializedIsTerminal) {
  ExpectRefusalIsTerminal(mojom::BindHostResult::kUninitialized,
                          ClientBase::Error::kUnexpectedBehavior);
}

TEST_F(ClientBaseTest, AlreadyBoundIsTerminal) {
  ExpectRefusalIsTerminal(mojom::BindHostResult::kAlreadyBound,
                          ClientBase::Error::kUnexpectedBehavior);
}

TEST_F(ClientBaseTest, ServerRejectedIsTerminal) {
  ExpectRefusalIsTerminal(ServerProcessIdentity::VerificationResult::kRejected,
                          ClientBase::Error::kUnexpectedBehavior);
}

// The reason the provider pipe is held open in the terminal state: the verdict
// belongs to that server binary, so its replacement gets a fresh answer. This
// is how a client that updated ahead of a running server recovers without being
// restarted.
TEST_F(ClientBaseTest, RefusedClientReconnectsWhenServerIsReplaced) {
  client_->set_initialize_result(mojom::InitializeResult::kVersionMismatch);
  ConnectAndWait();
  ASSERT_EQ(client_->state(), ClientBase::State::kUnavailable);

  // The refusing server exits and a newer one takes its place.
  client_->set_initialize_result(mojom::InitializeResult::kSuccess);
  client_->ServerExits();
  WaitForNotification();

  EXPECT_EQ(observer_.connected_count(), 1);
  EXPECT_EQ(client_->state(), ClientBase::State::kConnected);
}

TEST_F(ClientBaseTest, NoServerNameIsTerminalUntilReset) {
  connector_.set_server_name_available(false);
  ConnectAndWait();

  EXPECT_EQ(observer_.failure_count(), 1);
  // Not an auth result: there was no server to hear from.
  EXPECT_EQ(observer_.last_connection_error(), ClientBase::Error::kNoEndpoint);
  EXPECT_EQ(client_->state(), ClientBase::State::kUnavailable);
  EXPECT_EQ(connector_.connect_attempts(), 0);

  task_environment_.FastForwardBy(kTimePastEveryRetry);
  EXPECT_EQ(connector_.connect_attempts(), 0);

  // Reset() is the only way out, and there is nothing holding the state open.
  client_->Reset();
  EXPECT_EQ(client_->state(), ClientBase::State::kDisconnected);

  connector_.set_server_name_available(true);
  ConnectAndWait();
  EXPECT_EQ(client_->state(), ClientBase::State::kConnected);
}

// Retryable errors are reported only once a run of them has lasted long
// enough to stop looking like a blip, and then only once.
TEST_F(ClientBaseTest, PersistentFailureIsReportedOncePerRun) {
  connector_.set_transport_fails(true);
  ConnectAndWait();

  // Several failures, but not yet long enough to be a verdict.
  task_environment_.FastForwardBy(kTimeBeforePersistentFailure);
  ASSERT_GT(connector_.connect_attempts(), 1);
  EXPECT_EQ(observer_.failure_count(), 0);

  task_environment_.FastForwardBy(kTimePastEveryRetry);
  ASSERT_EQ(observer_.failure_count(), 1);
  EXPECT_EQ(observer_.last_connection_error(),
            ClientBase::Error::kServerUnreachable);
  // Reporting is not a state change: the client is still trying.
  EXPECT_EQ(client_->state(), ClientBase::State::kWaitingToRetry);

  // However long the run goes on, it is the same news.
  task_environment_.FastForwardBy(kTimePastEveryRetry);
  EXPECT_EQ(observer_.failure_count(), 1);

  // A success ends the run, so the next one is reportable again.
  connector_.set_transport_fails(false);
  task_environment_.FastForwardBy(kTimePastEveryRetry);
  ASSERT_EQ(client_->state(), ClientBase::State::kConnected);

  connector_.set_transport_fails(true);
  client_->ServerExits();
  task_environment_.FastForwardBy(kTimePastEveryRetry);
  EXPECT_EQ(observer_.failure_count(), 2);
}

// The case nothing else reports: a peer holds the endpoint and never answers.
// The transport connects, so the server is never treated as missing and no
// launch is asked for - correctly, since starting the server cannot take an
// endpoint another process is already holding.
TEST_F(ClientBaseTest, SilentPeerIsReportedWithoutBeingTreatedAsMissing) {
  client_->set_bind_host_result(std::nullopt);
  client_->EnsureConnected();
  task_environment_.FastForwardBy(kTimeBriefly);
  ASSERT_EQ(client_->state(), ClientBase::State::kConnecting);

  task_environment_.FastForwardBy(kTimePastEveryRetry);

  ASSERT_EQ(observer_.failure_count(), 1);
  EXPECT_EQ(observer_.last_connection_error(),
            ClientBase::Error::kServerNotResponding);
  EXPECT_EQ(observer_.not_running_count(), 0);
  EXPECT_EQ(observer_.connected_count(), 0);
  EXPECT_GT(connector_.connect_attempts(), 1);
}

// An inconclusive verdict is retried rather than treated as a refusal, but a
// run of them still has to surface.
TEST_F(ClientBaseTest, RepeatedInconclusiveResultsAreReportedAndRetried) {
  client_->set_initialize_result(mojom::InitializeResult::kInconclusive);
  ConnectAndWait();
  task_environment_.FastForwardBy(kTimePastEveryRetry);

  ASSERT_EQ(observer_.failure_count(), 1);
  EXPECT_EQ(observer_.last_connection_error(),
            ClientBase::Error::kClientUnverified);
  EXPECT_EQ(client_->state(), ClientBase::State::kWaitingToRetry);
  EXPECT_GT(connector_.connect_attempts(), 1);
}

// A refused Initialize() has to stop the handshake, not merely colour its
// result: asking for a host afterwards is what the server answers with
// kUninitialized.
TEST_F(ClientBaseTest, HostIsNotRequestedWhenInitializeIsRefused) {
  client_->set_initialize_result(mojom::InitializeResult::kVersionMismatch);
  ConnectAndWait();
  ASSERT_EQ(client_->state(), ClientBase::State::kUnavailable);

  EXPECT_EQ(client_->initialize_calls(), 1);
  EXPECT_EQ(client_->bind_host_calls(), 0);
  EXPECT_FALSE(client_->has_session());
}

// Verification runs between the two handshake calls, and a server that fails
// it is never handed an endpoint.
TEST_F(ClientBaseTest, HostIsNotRequestedWhenServerVerificationFails) {
  connector_.set_identity_result(
      ServerProcessIdentity::VerificationResult::kRejected);
  ConnectAndWait();
  ASSERT_EQ(client_->state(), ClientBase::State::kUnavailable);

  EXPECT_EQ(client_->initialize_calls(), 1);
  EXPECT_EQ(client_->bind_host_calls(), 0);
  EXPECT_FALSE(client_->has_session());
}

// Being unable to identify the connection is not a verdict about this binary,
// and only a new connection can produce a fresh capture, so it is retried
// rather than treated as a refusal. A run of them still has to surface.
TEST_F(ClientBaseTest, RepeatedNotIdentifiedResultsAreReportedAndRetried) {
  client_->set_initialize_result(mojom::InitializeResult::kNotIdentified);
  ConnectAndWait();
  task_environment_.FastForwardBy(kTimePastEveryRetry);

  ASSERT_EQ(observer_.failure_count(), 1);
  EXPECT_EQ(observer_.last_connection_error(),
            ClientBase::Error::kClientUnverified);
  EXPECT_EQ(client_->state(), ClientBase::State::kWaitingToRetry);
  EXPECT_GT(connector_.connect_attempts(), 1);
}

// No identity message, an image replaced mid-update, a rotated cert: not a
// verdict, so it is retried. A run of them still has to surface.
TEST_F(ClientBaseTest, RepeatedInconclusiveServerVerificationIsRetried) {
  connector_.set_identity_result(
      ServerProcessIdentity::VerificationResult::kInconclusive);
  ConnectAndWait();
  task_environment_.FastForwardBy(kTimePastEveryRetry);

  ASSERT_EQ(observer_.failure_count(), 1);
  EXPECT_EQ(observer_.last_connection_error(),
            ClientBase::Error::kServerNotResponding);
  EXPECT_EQ(client_->state(), ClientBase::State::kWaitingToRetry);
  EXPECT_GT(connector_.connect_attempts(), 1);
}

// The transport comes up but the peer cannot be pinned, so there is nothing to
// verify against and the handshake never starts. Local and likely transient,
// so it is retried, and it recovers on its own once capture works again.
TEST_F(ClientBaseTest, IdentityCaptureFailureIsRetried) {
  connector_.set_identity_result(std::nullopt);
  ConnectAndWait();
  task_environment_.FastForwardBy(kTimePastEveryRetry);

  ASSERT_EQ(observer_.failure_count(), 1);
  EXPECT_EQ(observer_.last_connection_error(),
            ClientBase::Error::kServerNotResponding);
  EXPECT_GT(connector_.connect_attempts(), 1);
  // The distinguishing assertion: this path fails before Initialize() is sent.
  EXPECT_EQ(client_->initialize_calls(), 0);

  connector_.set_identity_result(
      ServerProcessIdentity::VerificationResult::kAccepted);
  task_environment_.FastForwardBy(kTimePastEveryRetry);
  EXPECT_EQ(client_->state(), ClientBase::State::kConnected);
}

// The handshake timeout covers Initialize() too, so a peer that takes the
// connection and never answers the first call is treated the same as one that
// goes quiet on the second.
TEST_F(ClientBaseTest, SilentInitializeIsReportedAsNotResponding) {
  client_->set_initialize_result(std::nullopt);
  client_->EnsureConnected();
  task_environment_.FastForwardBy(kTimeBriefly);
  ASSERT_TRUE(client_->has_held_initialize());
  ASSERT_EQ(client_->state(), ClientBase::State::kConnecting);
  EXPECT_EQ(client_->bind_host_calls(), 0);

  task_environment_.FastForwardBy(kTimePastEveryRetry);

  ASSERT_EQ(observer_.failure_count(), 1);
  EXPECT_EQ(observer_.last_connection_error(),
            ClientBase::Error::kServerNotResponding);
  EXPECT_EQ(observer_.not_running_count(), 0);
  EXPECT_EQ(observer_.connected_count(), 0);
  EXPECT_GT(connector_.connect_attempts(), 1);
}

TEST_F(ClientBaseTest, ResetClearsTheReportedError) {
  connector_.set_transport_fails(true);
  ConnectAndWait();
  task_environment_.FastForwardBy(kTimePastEveryRetry);
  ASSERT_EQ(observer_.failure_count(), 1);

  client_->Reset();
  client_->EnsureConnected();
  task_environment_.FastForwardBy(kTimePastEveryRetry);

  EXPECT_EQ(observer_.failure_count(), 2);
}

// Acceptance is not evidence that connecting works; staying connected is.
TEST_F(ClientBaseTest, SessionIsReportedStableOnlyAfterItLasted) {
  ConnectAndWait();
  ASSERT_EQ(observer_.connected_count(), 1);
  EXPECT_EQ(observer_.session_stable_count(), 0);

  task_environment_.FastForwardBy(kTimeShorterThanStableSession);
  EXPECT_EQ(observer_.session_stable_count(), 0);

  task_environment_.FastForwardBy(kTimeLongerThanStableSession);
  EXPECT_EQ(observer_.session_stable_count(), 1);
}

TEST_F(ClientBaseTest, SessionLostBeforeStabilityIsNeverReportedStable) {
  ConnectAndWait();
  task_environment_.FastForwardBy(kTimeShorterThanStableSession);

  // Nothing to reconnect to, so the client cannot quietly establish a second
  // session that would become stable on its own.
  connector_.set_transport_fails(true);
  client_->ServerExits();
  WaitForNotification();
  ASSERT_EQ(client_->state(), ClientBase::State::kWaitingToRetry);

  task_environment_.FastForwardBy(kTimePastEveryRetry);
  EXPECT_EQ(observer_.session_stable_count(), 0);
}

// A run of failures that shifts between retryable reasons is still one piece
// of news. Reporting each turn would churn whatever the owner puts in front of
// the customer - a server crash loop alternates on every cycle.
TEST_F(ClientBaseTest, ShiftingRetryableReasonsAreReportedOnce) {
  connector_.set_transport_fails(true);
  ConnectAndWait();
  task_environment_.FastForwardBy(kTimePastEveryRetry);
  ASSERT_EQ(observer_.failure_count(), 1);
  ASSERT_EQ(observer_.last_connection_error(),
            ClientBase::Error::kServerUnreachable);

  // The server spins up, but now holds the connection without answering: a
  // different retryable reason within the same run.
  connector_.set_transport_fails(false);
  client_->set_initialize_result(std::nullopt);
  task_environment_.FastForwardBy(kTimePastEveryRetry);

  ASSERT_EQ(observer_.connected_count(), 0);
  EXPECT_EQ(observer_.failure_count(), 1);
  EXPECT_EQ(observer_.last_connection_error(),
            ClientBase::Error::kServerUnreachable);
}

// A verdict retrying cannot change has to reach the customer even though
// something already has, because the advice it carries is different.
TEST_F(ClientBaseTest, EscalationToTerminalReasonIsStillReported) {
  connector_.set_transport_fails(true);
  ConnectAndWait();
  task_environment_.FastForwardBy(kTimePastEveryRetry);
  ASSERT_EQ(observer_.failure_count(), 1);
  ASSERT_EQ(observer_.last_connection_error(),
            ClientBase::Error::kServerUnreachable);

  connector_.set_transport_fails(false);
  client_->set_initialize_result(mojom::InitializeResult::kRejected);
  task_environment_.FastForwardBy(kTimePastEveryRetry);

  EXPECT_EQ(observer_.failure_count(), 2);
  EXPECT_EQ(observer_.last_connection_error(),
            ClientBase::Error::kClientRejected);
  EXPECT_EQ(client_->state(), ClientBase::State::kUnavailable);
}

// A verdict belongs to the server binary that gave it, so losing that server
// clears the run and its replacement is asked afresh. If the replacement
// refuses too, that is news again rather than a repeat: the previous answer
// was about a process that no longer exists.
TEST_F(ClientBaseTest, ReplacementServerRefusingAgainIsReported) {
  client_->set_initialize_result(mojom::InitializeResult::kRejected);
  ConnectAndWait();
  ASSERT_EQ(observer_.failure_count(), 1);

  client_->ServerExits();
  task_environment_.FastForwardBy(kTimePastEveryRetry);

  ASSERT_GT(connector_.connect_attempts(), 1);
  EXPECT_EQ(observer_.failure_count(), 2);
  EXPECT_EQ(observer_.last_connection_error(),
            ClientBase::Error::kClientRejected);
  EXPECT_EQ(client_->state(), ClientBase::State::kUnavailable);
}

// The bind reply travels on the provider pipe while the session runs on two
// others, with no ordering between them. A success that lands after the session
// pipes are gone must not publish a host that cannot deliver anything.
TEST_F(ClientBaseTest, SuccessfulBindOnDeadSessionIsNotPublished) {
  client_->set_bind_host_result(std::nullopt);
  client_->EnsureConnected();
  task_environment_.FastForwardBy(kTimeBriefly);
  ASSERT_TRUE(client_->has_held_bind_host());

  // The session pipe closes before the reply comes in.
  client_->ServerDropsSession();
  task_environment_.FastForwardBy(kTimeBriefly);
  client_->AnswerHeldBindHost(mojom::BindHostResult::kSuccess);
  task_environment_.FastForwardBy(kTimeBriefly);

  EXPECT_EQ(observer_.connected_count(), 0);
  EXPECT_EQ(client_->state(), ClientBase::State::kWaitingToRetry);
}

// A bind arriving on a dead session is scored the same way a session lost
// inside its stability window is, so once the run has lasted long enough that
// is the verdict reported.
TEST_F(ClientBaseTest, RepeatedBindOnDeadSessionIsReportedAsUnstable) {
  client_->set_bind_host_result(std::nullopt);
  client_->EnsureConnected();
  task_environment_.FastForwardBy(kTimeBriefly);

  constexpr int kMaxSessions = 30;
  int races = 0;
  for (; races < kMaxSessions; ++races) {
    ASSERT_TRUE(client_->has_held_bind_host()) << "race " << races;
    client_->ServerDropsSession();
    task_environment_.FastForwardBy(kTimeBriefly);
    client_->AnswerHeldBindHost(mojom::BindHostResult::kSuccess);
    task_environment_.FastForwardBy(kTimeBriefly);
    ASSERT_EQ(client_->state(), ClientBase::State::kWaitingToRetry)
        << "race " << races;

    if (observer_.failure_count() > 0) {
      break;
    }
    RunNextScheduledRetry();
    ASSERT_EQ(client_->state(), ClientBase::State::kConnecting)
        << "reconnect " << races;
  }
  ASSERT_LT(races, kMaxSessions) << "the run of failures was never reported";

  EXPECT_EQ(observer_.failure_count(), 1);
  EXPECT_EQ(observer_.last_connection_error(),
            ClientBase::Error::kServerUnstable);
  // No host was ever published, so there was nothing to lose either.
  EXPECT_EQ(observer_.connected_count(), 0);
  EXPECT_EQ(observer_.disconnected_count(), 0);
}

// The endpoint must hear nothing from a session until observers know about it,
// even though a server may call it before answering the host binding.
TEST_F(ClientBaseTest, SessionIsResumedOnlyOnceAnnounced) {
  client_->set_bind_host_result(std::nullopt);
  client_->EnsureConnected();
  task_environment_.FastForwardBy(kTimeBriefly);
  ASSERT_TRUE(client_->has_held_bind_host());
  EXPECT_EQ(observer_.resumed_count(), 0);

  client_->AnswerHeldBindHost(mojom::BindHostResult::kSuccess);
  task_environment_.FastForwardBy(kTimeBriefly);

  ASSERT_EQ(observer_.connected_count(), 1);
  EXPECT_EQ(observer_.resumed_count(), 1);
  EXPECT_EQ(observer_.resumed_outside_session(), 0);
}

// A session that never finishes its handshake was never announced, so its
// endpoint is never let through, then or later.
TEST_F(ClientBaseTest, SessionThatNeverCompletesIsNeverResumed) {
  client_->set_bind_host_result(std::nullopt);
  client_->EnsureConnected();
  task_environment_.FastForwardBy(kTimeBriefly);
  ASSERT_TRUE(client_->has_held_bind_host());

  // The server exits before answering, and does not come back.
  connector_.set_transport_fails(true);
  client_->ServerExits();
  task_environment_.FastForwardBy(kTimePastEveryRetry);

  EXPECT_EQ(observer_.connected_count(), 0);
  EXPECT_EQ(observer_.resumed_count(), 0);
}

// The endpoint is bound once per session, so a session that follows a lost one
// has to be let through like the first.
TEST_F(ClientBaseTest, SessionIsResumedAgainAfterReconnect) {
  ConnectAndWait();
  ASSERT_EQ(client_->state(), ClientBase::State::kConnected);

  client_->ServerExits();
  WaitForNotification();
  ASSERT_EQ(observer_.disconnected_count(), 1);
  RunNextScheduledRetry();
  ASSERT_EQ(client_->state(), ClientBase::State::kConnected);

  EXPECT_EQ(observer_.resumed_count(), 2);
  EXPECT_EQ(observer_.resumed_outside_session(), 0);
}

TEST_F(ClientBaseTest, ResetWhileConnectingIsSafe) {
  client_->EnsureConnected();
  client_->Reset();

  base::ThreadPoolInstance::Get()->FlushForTesting();
  task_environment_.FastForwardBy(kTimeBriefly);

  EXPECT_EQ(client_->state(), ClientBase::State::kDisconnected);
  EXPECT_EQ(observer_.connected_count(), 0);
  EXPECT_EQ(observer_.disconnected_count(), 0);

  ConnectAndWait();
  EXPECT_EQ(client_->state(), ClientBase::State::kConnected);
}

TEST_F(ClientBaseTest, ResetWhileConnectedNotifiesAndSchedulesNothing) {
  ConnectAndWait();
  ASSERT_EQ(client_->state(), ClientBase::State::kConnected);

  client_->Reset();

  EXPECT_EQ(observer_.disconnected_count(), 1);
  EXPECT_EQ(client_->state(), ClientBase::State::kDisconnected);
  EXPECT_FALSE(client_->has_session());
  EXPECT_FALSE(client_->has_provider());

  const int attempts = connector_.connect_attempts();
  task_environment_.FastForwardBy(kTimePastEveryRetry);
  EXPECT_EQ(connector_.connect_attempts(), attempts);
}

// Initialize() is the long call, since the server verifies the client inside
// it, so a reset while it is outstanding has to leave nothing behind.
TEST_F(ClientBaseTest, ResetWhileInitializePendingIsSafe) {
  client_->set_initialize_result(std::nullopt);
  client_->EnsureConnected();
  task_environment_.FastForwardBy(kTimeBriefly);
  ASSERT_TRUE(client_->has_held_initialize());

  client_->Reset();

  client_->set_initialize_result(mojom::InitializeResult::kSuccess);
  client_->ServerExits();
  task_environment_.FastForwardBy(kTimePastEveryRetry);

  EXPECT_EQ(client_->state(), ClientBase::State::kDisconnected);
  EXPECT_EQ(observer_.connected_count(), 0);
  EXPECT_EQ(observer_.failure_count(), 0);
}

TEST_F(ClientBaseTest, DestroyedFromConnectedNotificationIsSafe) {
  client_->set_bind_host_result(std::nullopt);
  client_->EnsureConnected();
  task_environment_.FastForwardBy(kTimeBriefly);
  ASSERT_TRUE(client_->has_held_bind_host());

  observer_.set_on_connected(
      base::BindLambdaForTesting([&] { client_.reset(); }));
  client_->AnswerHeldBindHost(mojom::BindHostResult::kSuccess);
  task_environment_.FastForwardBy(kTimeBriefly);

  EXPECT_EQ(observer_.connected_count(), 1);
  EXPECT_FALSE(client_);

  // Destruction is not a disconnection anyone is told about.
  EXPECT_EQ(observer_.disconnected_count(), 0);
  // Nor is anything let through on its behalf.
  EXPECT_EQ(observer_.resumed_count(), 0);
}

}  // namespace brave_vpn::v2
