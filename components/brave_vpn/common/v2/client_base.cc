/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_vpn/common/v2/client_base.h"

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "base/check.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/logging.h"
#include "base/task/task_traits.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "brave/components/brave_vpn/common/mojom/handshake.mojom.h"
#include "components/named_mojo_ipc_server/named_mojo_ipc_server_client_util.h"
#include "mojo/public/cpp/platform/platform_channel_endpoint.h"
#include "mojo/public/cpp/system/invitation.h"

namespace brave_vpn::v2 {
namespace {
// Back off policy for the connection to a server. The common first-time failure
// is "no server running", which an immediate retry will not fix. Jitter is
// load-bearing: one server serves many clients - the agent every profile of
// every browser instance the user has open, the helper every agent on the
// machine - and they fail together, so a server restart would otherwise be
// answered by all of them reconnecting in lockstep, repeatedly, on a schedule
// they all derived the same way.
constexpr net::BackoffEntry::Policy kBackoffPolicy = {
    .num_errors_to_ignore = 0,
    .initial_delay_ms = 1000,
    .multiply_factor = 1.5,
    .jitter_factor = 0.5,
    .maximum_backoff_ms = 60 * 1000,
    .entry_lifetime_ms = -1,
    .always_use_initial_delay = false,
};

// How long the server gets to finish the handshake: Initialize(), verifying the
// server, then binding the host, before the connection is treated as failed.
constexpr base::TimeDelta kHandshakeTimeout = base::Seconds(15);

// How long connecting may keep failing before a customer is told, for failures
// a retry could still fix.
constexpr base::TimeDelta kPersistentFailureThreshold = base::Seconds(30);

// How long a session has to last to count as evidence that connecting works.
constexpr base::TimeDelta kMinStableSession = base::Seconds(3);

bool IsRetryableError(ClientBase::Error error) {
  switch (error) {
    case ClientBase::Error::kServerUnreachable:
    case ClientBase::Error::kServerNotResponding:
    case ClientBase::Error::kServerUnstable:
    case ClientBase::Error::kClientUnverified:
      // All four describe a situation, not a verdict: the server may yet start,
      // stop wedging, stay up, or manage to verify this client.
      return true;
    case ClientBase::Error::kNoEndpoint:
    case ClientBase::Error::kClientRejected:
    case ClientBase::Error::kUnexpectedBehavior:
      // Settled for as long as this client and this server are both running.
      // Recovery needs the server replaced, or a reset from the owner.
      return false;
  }
}
}  // namespace

// static
std::string_view ClientBase::ErrorToString(Error error) {
  switch (error) {
    case Error::kNoEndpoint:
      return "no endpoint for this session";
    case Error::kServerUnreachable:
      return "server unreachable";
    case Error::kServerNotResponding:
      return "server not responding";
    case Error::kServerUnstable:
      return "server unstable";
    case Error::kClientUnverified:
      return "client could not be verified";
    case Error::kClientRejected:
      return "client rejected by the server";
    case Error::kUnexpectedBehavior:
      return "unexpected peer behavior";
  }
}

ClientBase::ClientBase(ServerNameProvider server_name_provider,
                       Connector connector,
                       const base::TickClock* tick_clock)
    : server_name_provider_(std::move(server_name_provider)),
      connector_(std::move(connector)),
      backoff_(&kBackoffPolicy, tick_clock) {
  CHECK(server_name_provider_);
  CHECK(connector_);
}

ClientBase::~ClientBase() = default;

void ClientBase::EnsureConnected() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  switch (state_) {
    case State::kConnecting:
    case State::kConnected:
    case State::kWaitingToRetry:
      break;
    case State::kUnavailable:
      VLOG(1) << "Server is unavailable to this client; not reconnecting";
      break;
    case State::kDisconnected:
      StartConnect();
      break;
  }
}

void ClientBase::Reset() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  const bool was_connected = state_ == State::kConnected;
  retry_timer_.Stop();
  weak_factory_.InvalidateWeakPtrs();
  ResetConnection();
  ClearFailureRun();
  state_ = State::kDisconnected;
  if (was_connected) {
    OnServerDisconnected();
  }
}

ClientBase::State ClientBase::state() const {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  return state_;
}

bool ClientBase::is_connected() const {
  return state() == State::kConnected;
}

// static
std::optional<ClientBase::Transport> ClientBase::ConnectToServer(
    const mojo::NamedPlatformChannel::Options& options,
    ServerProcessIdentity::AccountScope account_scope) {
  mojo::PlatformChannelEndpoint endpoint =
      named_mojo_ipc_server::ConnectToServer(options);
  if (!endpoint.is_valid()) {
    // The ordinary case on a cold start: nothing is listening yet.
    return std::nullopt;
  }
  // Capture the identity before accepting the invitation: that consumes the
  // endpoint and with it any chance of pinning the peer from the transport.
  Transport transport;
  transport.identity = ServerProcessIdentity::Create(endpoint, account_scope);
  transport.pipe =
      mojo::IncomingInvitation::AcceptIsolated(std::move(endpoint));
  if (!transport.pipe.is_valid()) {
    // Reached the server's channel but couldn't turn it into a connection,
    // which is not something a retry usually fixes. Logged here because this is
    // the only place that can tell the two failures apart.
    LOG(ERROR) << "Server did not accept an isolated invitation";
    return std::nullopt;
  }
  return transport;
}

base::OnceClosure ClientBase::GetProviderDisconnectHandler() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  return base::BindOnce(&ClientBase::OnProviderDisconnected,
                        weak_factory_.GetWeakPtr());
}

base::OnceClosure ClientBase::GetSessionPipeDisconnectHandler(
    std::string_view reason) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  return base::BindOnce(&ClientBase::OnSessionPipeDisconnected,
                        weak_factory_.GetWeakPtr(), std::string(reason));
}

// static
ClientBase::ConnectResult ClientBase::ConnectBlocking(
    ServerNameProvider server_name_provider,
    Connector connector) {
  std::optional<mojo::NamedPlatformChannel::ServerName> server_name =
      server_name_provider.Run();
  if (!server_name) {
    // Already logged by the resolver.
    return base::unexpected(ConnectFailure::kNoServerName);
  }
  std::optional<Transport> transport = connector.Run(*server_name);
  if (!transport || !transport->pipe.is_valid()) {
    return base::unexpected(ConnectFailure::kNoServerRunning);
  }
  return std::move(*transport);
}

void ClientBase::StartConnect() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  CHECK(!server_identity_);
  state_ = State::kConnecting;

  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE,
      {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
       base::TaskShutdownBehavior::CONTINUE_ON_SHUTDOWN},
      base::BindOnce(&ClientBase::ConnectBlocking, server_name_provider_,
                     connector_),
      base::BindOnce(&ClientBase::OnConnectBlockingCompleted,
                     weak_factory_.GetWeakPtr()));
}

void ClientBase::OnConnectBlockingCompleted(ConnectResult result) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  CHECK(state_ == State::kConnecting);

  if (!result.has_value()) {
    if (result.error() == ConnectFailure::kNoServerName) {
      // Terminal rather than retried: what the name is derived from is fixed
      // for the life of the process (for the agent: the session id, runtime
      // dir, and temp dir), so every later attempt would fail identically.
      EnterUnavailable(Error::kNoEndpoint);
      return;
    }
    TeardownAndRetry(Error::kServerUnreachable);
    ReportNotRunningIfNeeded();
    return;
  }

  // Reaching the server indicates that it is running, but only a session that
  // lasts is evidence that connecting works.
  not_running_reported_ = false;

  // The transport is up but the peer could not be pinned, so there is nothing
  // to verify the server against. Local and likely transient, hence retryable.
  server_identity_ = std::move(result->identity);
  if (!server_identity_) {
    VLOG(1) << "Could not capture the server's identity";
    TeardownAndRetry(Error::kServerNotResponding);
    return;
  }

  handshake_timer_.Start(FROM_HERE, kHandshakeTimeout,
                         base::BindOnce(&ClientBase::OnHandshakeTimeout,
                                        weak_factory_.GetWeakPtr()));

  BindProviderAndInitialize(std::move(result->pipe),
                            server_identity_->TakeSendHandle(),
                            base::BindOnce(&ClientBase::OnInitializeResult,
                                           weak_factory_.GetWeakPtr()));
}

void ClientBase::OnInitializeResult(mojom::InitializeResult result) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  CHECK(state_ == State::kConnecting);
  // The handshake timer deliberately keeps running: one budget covers both
  // Initialize() and binding the host. The refusal paths stop the timer
  // through a session reset call.

  // |result| comes off the wire from an unverified peer, so the branches decide
  // policy and never assert: no CHECKs on the value.
  switch (result) {
    case mojom::InitializeResult::kSuccess:
      break;

    case mojom::InitializeResult::kVersionMismatch:
      // Only answered where Initialize() carries a version. The server accepts
      // a range ending at the version it was built with, so this is usually a
      // client that updated ahead of the server it is talking to. Retrying
      // against this server cannot help; a replacement can.
      VLOG(1) << "Protocol version outside the server's accepted range";
      EnterUnavailable(Error::kClientRejected);
      return;

    case mojom::InitializeResult::kNotIdentified:
      // The server has no usable capture of this process: the accept-time one
      // expired, or its pid resolved to another process. Not a verdict about
      // this binary, and only a new connection can produce a fresh capture, so
      // retry rather than re-asking on this one.
      VLOG(1) << "Server could not identify the connection";
      TeardownAndRetry(Error::kClientUnverified);
      return;

    case mojom::InitializeResult::kRejected:
      // The server ran its peer check on us and said no. That verdict is about
      // this binary, which does not change while it runs, so back off entirely.
      VLOG(1) << "Server rejected the client";
      EnterUnavailable(Error::kClientRejected);
      return;

    case mojom::InitializeResult::kInconclusive:
      // The server could not determine whether this client is Brave: its image
      // was replaced mid-update, a signing cert rotated. Neither is a verdict
      // about this binary, and a fresh connection may well succeed.
      VLOG(1) << "Server could not verify the client";
      TeardownAndRetry(Error::kClientUnverified);
      return;

    case mojom::InitializeResult::kInvalidRequest:
      // The server scopes this to one Initialize() per connection, and this is
      // a connection we have just opened and called once, so either this is a
      // bug or the peer is not the server.
      VLOG(1) << "Server reports an invalid initialization request";
      EnterUnavailable(Error::kUnexpectedBehavior);
      return;
  }

  // Verify the server before handing it anything.
  server_identity_->Verify(base::BindOnce(
      &ClientBase::OnServerVerified, connection_weak_factory_.GetWeakPtr()));
}

void ClientBase::OnServerVerified(
    ServerProcessIdentity::VerificationResult result) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);

  // Unlike the Mojo handshake replies, this one is not carried by the provider
  // pipe, and it is cancelled by the weak pointer invalidation rather than by
  // dropping the remote. The check covers arriving in a state no longer
  // expecting it, which is a condition rather than an invariant.
  if (state_ != State::kConnecting) {
    return;
  }

  switch (result) {
    case ServerProcessIdentity::VerificationResult::kAccepted:
      break;

    case ServerProcessIdentity::VerificationResult::kRejected:
      // A verdict about the binary serving this connection, or the account it
      // runs as, neither of which changes while it runs.
      VLOG(1) << "Server failed verification";
      EnterUnavailable(Error::kUnexpectedBehavior);
      return;

    case ServerProcessIdentity::VerificationResult::kInconclusive:
      // No identity message, image replaced mid-update, cert rotated. Not a
      // verdict, so a fresh connection may succeed.
      VLOG(1) << "Server could not be verified";
      TeardownAndRetry(Error::kServerNotResponding);
      return;
  }

  BindHost(base::BindOnce(&ClientBase::OnBindHostResult,
                          weak_factory_.GetWeakPtr()));
}

void ClientBase::OnBindHostResult(mojom::BindHostResult result) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  CHECK(state_ == State::kConnecting);
  handshake_timer_.Stop();

  // This value came off the wire, so it decides policy but never invariants:
  // no CHECK on the branches.
  switch (result) {
    case mojom::BindHostResult::kSuccess:
      if (session_pipe_dropped_) {
        // Bound, but one of the pipes the session runs on is already gone.
        // Treat it as a failed attempt rather than publishing a host that
        // cannot deliver anything.
        VLOG(1) << "Server session pipe closed during handshake";
        TeardownAndRetry(Error::kServerUnstable);
        return;
      }
      state_ = State::kConnected;
      stable_session_timer_.Start(
          FROM_HERE, kMinStableSession,
          base::BindOnce(&ClientBase::OnSessionBecameStable,
                         weak_factory_.GetWeakPtr()));
      {
        base::WeakPtr<ClientBase> weak_this = weak_factory_.GetWeakPtr();
        OnServerConnected();
        // Observers in subclasses, if any, know about the session now, so let
        // the server's calls through. |weak_this| is null if one of them
        // destroyed the client from inside the notification. Reset()
        // invalidates the same factory, so the weak pointer would be null after
        // that too.
        if (weak_this) {
          ResumeSession();
        }
      }
      return;

    case mojom::BindHostResult::kUninitialized:
      VLOG(1) << "Server reports the connection is not initialized";
      EnterUnavailable(Error::kUnexpectedBehavior);
      return;

    case mojom::BindHostResult::kAlreadyBound:
      VLOG(1) << "Server reports a host is already bound to the connection";
      EnterUnavailable(Error::kUnexpectedBehavior);
      return;
  }
}

void ClientBase::OnHandshakeTimeout() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  // Every path that leaves kConnecting stops this timer through ResetSession(),
  // so a firing timer means the handshake is still in flight.
  CHECK(state_ == State::kConnecting);

  VLOG(1) << "Server did not answer the handshake";
  TeardownAndRetry(Error::kServerNotResponding);
}

void ClientBase::OnSessionBecameStable() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  ClearFailureRun();
  OnServerSessionStable();
}

void ClientBase::OnProviderDisconnected() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (state_ == State::kUnavailable) {
    // The server that refused us is gone. Its replacement is a different binary
    // with a potentially different answer, so this is not a failure to back off
    // from. Connect as if for the first time. This is how a client that
    // outlives a server update recovers without being restarted.
    ClearFailureRun();
    ResetConnection();
    state_ = State::kDisconnected;
    StartConnect();
    return;
  }
  VLOG(1) << "Provider pipe dropped";
  TeardownAndRetry(Error::kServerNotResponding);
}

void ClientBase::OnSessionPipeDisconnected(std::string_view reason) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (state_ == State::kConnecting) {
    // The reply decides the outcome, and the provider pipe's own handler covers
    // the case where no reply is coming.
    VLOG(1) << "Session pipe dropped during the handshake (" << reason << ")";
    session_pipe_dropped_ = true;
    return;
  }
  VLOG(1) << "Session pipe dropped: " << reason;
  TeardownAndRetry(Error::kServerNotResponding);
}

void ClientBase::TeardownAndRetry(Error error) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  CHECK(IsRetryableError(error));
  const bool was_connected = state_ == State::kConnected;
  // A session still inside its stability window is not evidence that
  // reconnecting will work; it is the signature of a server that cannot stay
  // up. A session that outlived the window already cleared the run itself.
  const bool was_unstable = was_connected && stable_session_timer_.IsRunning();
  if (error == Error::kServerNotResponding && was_unstable) {
    error = Error::kServerUnstable;
  }

  ResetConnection();
  if (!failure_run_timer_) {
    failure_run_timer_.emplace();
  }
  backoff_.InformOfRequest(/*succeeded=*/false);

  const base::TimeDelta delay = backoff_.GetTimeUntilRelease();
  VLOG(1) << "Server connection failed (" << ErrorToString(error)
          << "); retrying in " << delay;

  state_ = State::kWaitingToRetry;
  retry_timer_.Start(
      FROM_HERE, delay,
      base::BindOnce(&ClientBase::StartConnect, weak_factory_.GetWeakPtr()));

  if (was_connected) {
    OnServerDisconnected();
  }
  ReportErrorIfPersistent(error);
}

void ClientBase::EnterUnavailable(Error error) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  CHECK(!IsRetryableError(error));
  const bool was_connected = state_ == State::kConnected;

  retry_timer_.Stop();
  ResetSession();
  state_ = State::kUnavailable;
  VLOG(1) << "Server unavailable to this client: " << ErrorToString(error);

  if (was_connected) {
    OnServerDisconnected();
  }
  ReportError(error);
}

void ClientBase::ReportNotRunningIfNeeded() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (std::exchange(not_running_reported_, true)) {
    return;
  }
  OnServerNotRunning();
}

void ClientBase::ReportError(Error error) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  // A run that keeps failing for shifting reasons is still one piece of news;
  // only an escalation to something retrying cannot fix is worth repeating.
  if (reported_error_ &&
      (*reported_error_ == error || IsRetryableError(error))) {
    return;
  }
  reported_error_ = error;
  OnServerConnectionFailed(error);
}

void ClientBase::ReportErrorIfPersistent(Error error) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!failure_run_timer_ ||
      failure_run_timer_->Elapsed() < kPersistentFailureThreshold) {
    return;
  }
  ReportError(error);
}

void ClientBase::ClearFailureRun() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  backoff_.Reset();
  not_running_reported_ = false;
  failure_run_timer_.reset();
  reported_error_.reset();
}

void ClientBase::ResetSession() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  handshake_timer_.Stop();
  session_pipe_dropped_ = false;
  stable_session_timer_.Stop();
  ResetSessionPipes();
}

void ClientBase::ResetConnection() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  ResetSession();

  // Cancels everything still pointing at this attempt, including whatever comes
  // back from a thread pool.
  connection_weak_factory_.InvalidateWeakPtrs();

  server_identity_.reset();
  ResetProvider();
}

}  // namespace brave_vpn::v2
