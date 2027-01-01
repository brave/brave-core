/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_VPN_COMMON_V2_CLIENT_BASE_H_
#define BRAVE_COMPONENTS_BRAVE_VPN_COMMON_V2_CLIENT_BASE_H_

#include <memory>
#include <optional>
#include <string_view>

#include "base/functional/callback.h"
#include "base/memory/weak_ptr.h"
#include "base/sequence_checker.h"
#include "base/time/tick_clock.h"
#include "base/timer/elapsed_timer.h"
#include "base/timer/timer.h"
#include "base/types/expected.h"
#include "brave/components/brave_vpn/common/buildflags/buildflags.h"
#include "brave/components/brave_vpn/common/mojom/handshake.mojom-forward.h"
#include "brave/components/brave_vpn/common/v2/server_process_identity.h"
#include "mojo/public/cpp/platform/named_platform_channel.h"
#include "mojo/public/cpp/platform/platform_handle.h"
#include "mojo/public/cpp/system/message_pipe.h"
#include "net/base/backoff_entry.h"

static_assert(BUILDFLAG(ENABLE_BRAVE_VPN_V2_APPS));

namespace brave_vpn::v2 {

// The client end of a VPN IPC host provider contract: owns one connection to a
// server's named IPC endpoint, drives the handshake every such contract shares,
// and keeps the connection up. A subclass owns the typed pipes of its contract,
// which only it can speak, and passes notifications on to its observers. This
// class decides when to connect, what each answer means, and when to stop.
//
// The handshake runs in this order: Initialize() on the provider, which hands
// over the identity channel; verifying the server; binding the host. The server
// is handed nothing before it is verified.
//
// One server serves many clients, which all see it go away at the same time.
// So connecting is lazy and failure is routine: a failed connect or a dropped
// pipe is retried with exponential backoff and jitter.
//
// Constructed on a sequence, and every method must then be called on that
// sequence.
class ClientBase {
 public:
  enum class State {
    // Not connected means nothing bound and no attempt scheduled; this is the
    // initial state, and also the state after a reset.
    kDisconnected,
    // Transport connect or handshake in flight.
    kConnecting,
    // The server accepted the connection; the host is bound and valid.
    kConnected,
    // Transient failure; a retry is on the timer.
    kWaitingToRetry,
    // No attempt is scheduled, because the last one failed in a way that
    // retrying cannot change: either the server refused the client, or there
    // is no server name to connect to at all. In the first case the provider
    // pipe is still held and this state is left on its own when that server
    // process exits; in the second nothing is held and only a reset leaves.
    kUnavailable,
  };

  // The enum defines the reasons why the connection is unusable, in terms a
  // person can be told something about. Reported once the answer is settled:
  // immediately when the error is non-retryable, and after a persistent period
  // of continuous failure when it is retryable.
  enum class Error {
    // There is no endpoint to connect to at all: no server name could be built
    // for this session; for a VPN agent process on Linux that means no GUI
    // session. Non-retryable.
    kNoEndpoint,
    // Nothing is listening on the endpoint and it has stayed that way, whether
    // because the server was never started or because it started and never took
    // the endpoint. Retryable.
    kServerUnreachable,
    // Something is listening but never completes the handshake: a server that
    // started but is wedged, or another process holding the server's endpoint
    // name, or the client cannot verify a server process. Retryable.
    kServerNotResponding,
    // Sessions keep being established and then lost again almost immediately,
    // likely a server process crashes on startup. Retryable.
    kServerUnstable,
    // The server repeatedly could not verify this client. Could be transient -
    // an image replaced mid-update, a rotated signing cert, an expired capture
    // - so only a run of them is worth reporting. Retryable.
    kClientUnverified,
    // The server refused this client, or its protocol version. The verdict is
    // about this binary, which does not change while it runs. Non-retryable.
    kClientRejected,
    // The server failed this client's verification, or answered in a way the
    // real server would not have: it reports a host already bound, or refuses
    // to bind one on a connection it has just accepted. Either a bug or the
    // peer is not the VPN IPC server process. Non-retryable.
    kUnexpectedBehavior,
  };

  // One established transport: the pipe the server's provider is bound to, and
  // the capture of the process serving it. Both are produced off sequence,
  // because pinning the peer needs the transport endpoint before Mojo consumes
  // it. An invalid |pipe| means the transport could not be established; a null
  // |identity| means it was, but the peer could not be pinned.
  struct Transport {
    mojo::ScopedMessagePipeHandle pipe;
    std::unique_ptr<ServerProcessIdentity> identity;
  };

  // Resolves the server's name; runs on a blocking sequence.
  using ServerNameProvider = base::RepeatingCallback<
      std::optional<mojo::NamedPlatformChannel::ServerName>()>;

  // Establishes the transport to the server listening on |server_name| and
  // captures the identity of the process serving it; runs on a blocking
  // sequence.
  using Connector = base::RepeatingCallback<std::optional<Transport>(
      const mojo::NamedPlatformChannel::ServerName&)>;

  static std::string_view ErrorToString(Error error);

  virtual ~ClientBase();

  ClientBase(const ClientBase&) = delete;
  ClientBase& operator=(const ClientBase&) = delete;

  // Starts connecting if nothing is in flight, connected, or already scheduled.
  // Idempotent and safe to call from every entry point that needs the server.
  // In the "unavailable" state it does nothing: that state either recovers by
  // itself or needs a reset, and calling again cannot help either way.
  void EnsureConnected();

  // Drops the connection, cancels any scheduled retry, clears the backoff and
  // any terminal state, and returns to the "disconnected" state. Calls
  // OnServerDisconnected() if a session was live.
  void Reset();

  State state() const;
  bool is_connected() const;

 protected:
  using InitializeCallback = base::OnceCallback<void(mojom::InitializeResult)>;
  using BindHostCallback = base::OnceCallback<void(mojom::BindHostResult)>;

  // |tick_clock| overrides the backoff's clock when non-null.
  ClientBase(ServerNameProvider server_name_provider,
             Connector connector,
             const base::TickClock* tick_clock);

  // The production connector which establishes the transport to the server
  // |options| names, and captures the identity of the process serving it, which
  // verification then holds to |account_scope|.
  static std::optional<Transport> ConnectToServer(
      const mojo::NamedPlatformChannel::Options& options,
      ServerProcessIdentity::AccountScope account_scope);

  // Disconnect handlers for the subclass to install on the pipes it owns.
  // |reason| is only logged.
  base::OnceClosure GetProviderDisconnectHandler();
  base::OnceClosure GetSessionPipeDisconnectHandler(std::string_view reason);

  // Binds the provider remote to |pipe|, installs the provider disconnect
  // handler on it, and calls the provider's Initialize() with
  // |identity_channel|, answering |callback|.
  virtual void BindProviderAndInitialize(mojo::ScopedMessagePipeHandle pipe,
                                         mojo::PlatformHandle identity_channel,
                                         InitializeCallback callback) = 0;

  // Binds a new host remote and a new endpoint receiver, installs the session
  // pipe disconnect handler on both, and passes them to the provider's host
  // binding call, answering |callback|. The endpoint receiver must stay paused
  // until ResumeSession().
  virtual void BindHost(BindHostCallback callback) = 0;

  // Lets the server's calls through to the endpoint. Called once observers know
  // about the session.
  virtual void ResumeSession() = 0;

  // Drops the host remote and the endpoint receiver.
  virtual void ResetSessionPipes() = 0;

  // Drops the provider remote, and the transport with it.
  virtual void ResetProvider() = 0;

  // The handshake succeeded; the host is now usable.
  virtual void OnServerConnected() {}
  // The session has lasted long enough to count as working. Distinct from
  // OnServerConnected(), which a server that crashes on startup reaches on
  // every cycle.
  virtual void OnServerSessionStable() {}
  // A previously connected session went away, and the host with it.
  virtual void OnServerDisconnected() {}
  // The server is not reachable at all. The client retries on its own, while
  // the owner may start the server. Once per run of failures.
  virtual void OnServerNotRunning() {}
  // Connecting has failed in a way worth telling a customer about: either
  // retrying cannot change it, or retrying has been going on long enough that
  // it clearly is not working. Once per run of failures, and again only when
  // the answer escalates to one retrying cannot change.
  virtual void OnServerConnectionFailed(Error error) {}

  SEQUENCE_CHECKER(sequence_checker_);

 private:
  enum class ConnectFailure {
    // No valid server name could be obtained (e.g. no GUI session on Linux, or
    // a path too long for sockaddr_un); cannot be fixed by the owner, so this
    // is a fatal non-retryable failure.
    kNoServerName,
    // There is a valid server name, but nothing listening on it: the server is
    // likely not running, and the owner should start it; this is a transient
    // error, so retrying is appropriate.
    kNoServerRunning,
  };
  using ConnectResult = base::expected<Transport, ConnectFailure>;

  // Resolves the server name and connects, both blocking. Static because it
  // runs off-sequence, where |this| must not be touched.
  static ConnectResult ConnectBlocking(ServerNameProvider server_name_provider,
                                       Connector connector);

  void StartConnect();
  void OnConnectBlockingCompleted(ConnectResult result);
  void OnInitializeResult(mojom::InitializeResult result);
  void OnServerVerified(ServerProcessIdentity::VerificationResult result);
  void OnBindHostResult(mojom::BindHostResult result);
  void OnHandshakeTimeout();
  void OnSessionBecameStable();
  void OnSessionPipeDisconnected(std::string_view reason);
  void OnProviderDisconnected();
  void TeardownAndRetry(Error error);
  void EnterUnavailable(Error error);
  void ReportNotRunningIfNeeded();
  void ReportError(Error error);
  void ReportErrorIfPersistent(Error error);
  void ClearFailureRun();
  void ResetSession();
  void ResetConnection();

  const ServerNameProvider server_name_provider_;
  const Connector connector_;
  State state_ = State::kDisconnected;
  net::BackoffEntry backoff_;
  std::optional<base::ElapsedTimer> failure_run_timer_;
  std::optional<Error> reported_error_;
  bool not_running_reported_ = false;
  bool session_pipe_dropped_ = false;
  std::unique_ptr<ServerProcessIdentity> server_identity_;
  base::OneShotTimer handshake_timer_;
  base::OneShotTimer retry_timer_;
  base::OneShotTimer stable_session_timer_;
  base::WeakPtrFactory<ClientBase> weak_factory_{this};
  // Callbacks belonging to one connection attempt rather than to the entire
  // object; reset in ResetConnection().
  base::WeakPtrFactory<ClientBase> connection_weak_factory_{this};
};

}  // namespace brave_vpn::v2

#endif  // BRAVE_COMPONENTS_BRAVE_VPN_COMMON_V2_CLIENT_BASE_H_
