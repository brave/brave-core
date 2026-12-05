/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_SHARED_CLIENT_REGISTRY_BASE_H_
#define BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_SHARED_CLIENT_REGISTRY_BASE_H_

#include <memory>

#include "base/functional/callback.h"
#include "base/functional/function_ref.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/process/process_handle.h"
#include "base/sequence_checker.h"
#include "base/timer/elapsed_timer.h"
#include "brave/components/brave_vpn/app/v2/shared/client_process_identity.h"
#include "brave/components/brave_vpn/common/mojom/handshake.mojom-forward.h"
#include "components/named_mojo_ipc_server/connection_info.h"
#include "components/named_mojo_ipc_server/ipc_server.h"
#include "mojo/public/cpp/bindings/receiver_set.h"
#include "mojo/public/cpp/platform/platform_handle.h"
#include "third_party/abseil-cpp/absl/container/flat_hash_map.h"

namespace brave_vpn::v2 {

class ClientSessionBase;

// Owns the IPC server and every client connection on it, plus the
// authentication policy the unauthenticated surface delegates to. Sessions are
// keyed by the host provider receiver id, which identifies the connection: one
// authenticated host per connection at a time. Subclasses own the provider the
// IPC server hands each connection, and forward its calls here.
//
// Authentication state is split across two maps:
//
// |peers_| is keyed by pid and holds the accept-time capture of each connecting
// client process. The capture pins the process, so verification inspects the
// process that connected rather than whatever holds its pid later. Entries are
// dropped on timeout, on a reused pid, or on a mismatch at dispatch. They are
// never dropped on success, because sibling profile connections from the same
// process resolve through them.
//
// |connections_| is keyed by receiver id and holds per-connection state,
// including a reference to that same accept-time capture. An entry is created
// during client initialization call and lives until its connection goes away,
// so it outlives the |peers_| entry and lets a client re-bind a host after the
// capture expires. Values are heap-allocated because authentication and
// verification functions work with pointers into the map.
class ClientRegistryBase {
 public:
  ClientRegistryBase(const ClientRegistryBase&) = delete;
  ClientRegistryBase& operator=(const ClientRegistryBase&) = delete;
  virtual ~ClientRegistryBase();

 protected:
  // Makes a session for a connection that may bind a host. The session must run
  // |disconnect_handler| when either of its pipes drops.
  using CreateSessionFunction =
      base::FunctionRef<std::unique_ptr<ClientSessionBase>(
          base::OnceClosure disconnect_handler)>;

  // |host_server| hands each connection the subclass's provider. |user_scope|
  // says which users the accept-time capture accepts.
  ClientRegistryBase(
      std::unique_ptr<named_mojo_ipc_server::IpcServer> host_server,
      ClientProcessIdentity::UserScope user_scope);

  // Wires up and starts the host server. Subclasses call it from their
  // constructors, once the provider exists.
  void StartHostServer();

  // Drops every connection and destroys the host server. Subclasses call it
  // from their destructors, since the provider is destroyed before this class
  // and must outlive the server.
  void StopHostServer();

  // Accept-time policy: cheap, non-blocking checks only; false refuses the
  // connection.
  [[nodiscard]] bool AcceptClient(
      const named_mojo_ipc_server::ConnectionInfo& info);

  // Verifies the peer of the connection currently being dispatched, and answers
  // |identity_channel| once that succeeds. |is_version_supported| runs only on
  // a connection's first call, before the peer is resolved. Called
  // synchronously from the provider's Initialize(), so it may read dispatch
  // state (peer info, current receiver). |callback| is always run, from a
  // posted task, unless this registry is destroyed while verification is
  // pending; its pipe is closed by then.
  void InitializeClient(
      mojo::PlatformHandle identity_channel,
      base::FunctionRef<bool()> is_version_supported,
      base::OnceCallback<void(mojom::InitializeResult)> callback);

  // Binds a host for the connection currently being dispatched, if it completed
  // Initialize() and has no host bound; |create_session| runs only then. Called
  // synchronously from the provider's host binding call, so it may read
  // dispatch state. |callback| is always run, from a posted task.
  void BindClientHost(CreateSessionFunction create_session,
                      base::OnceCallback<void(mojom::BindHostResult)> callback);

 private:
  // Enum describing whether a connection's peer has been verified.
  enum class ConnectionState {
    // Resolved against an accept-time capture, with verification in flight or
    // about to start. Also where a connection whose verification was refused
    // stays: nothing on this connection can move it on from here.
    kIdentified,
    // Verified. May bind a host, and may bind another one after dropping the
    // first: the verdict belongs to the connection, not to the session.
    kVerified,
  };

  // Per-connection state, keyed by host provider receiver id.
  struct Connection {
    ConnectionState state = ConnectionState::kIdentified;
    scoped_refptr<ClientProcessIdentity> identity;
    std::unique_ptr<ClientSessionBase> host_session;
  };

  // A peer captured at accept time. Keyed by pid, so two connections from one
  // process share an identity.
  struct Peer {
    scoped_refptr<ClientProcessIdentity> identity;
    base::ElapsedTimer time_since_capture;
  };

  // Everything InitializeClient() must carry across the verification hop, since
  // none of it can be re-read from dispatch state afterwards.
  struct PendingInit {
    mojo::ReceiverId receiver_id = 0;
    mojo::PlatformHandle identity_channel;
    base::OnceCallback<void(mojom::InitializeResult)> reply;
  };

  // Returns the accept-time capture belonging to the connection described by
  // |info|, or null if there is none to verify against. Called from
  // InitializeClient(), before any connection entry exists. Drops the capture
  // it looked at when that capture has expired or belongs to another process.
  scoped_refptr<ClientProcessIdentity> ResolvePeer(
      const named_mojo_ipc_server::ConnectionInfo& info);

  // Second half of InitializeClient(): marks the connection verified and
  // answers the identity channel.
  void OnPeerVerified(PendingInit pending,
                      ClientProcessIdentity::VerificationResult result);

  // Drops expired entries, releasing the process references they pin.
  void RemoveExpiredPeers();

  void OnHostProviderDisconnected();
  void OnHostDisconnected(mojo::ReceiverId id);

  SEQUENCE_CHECKER(sequence_checker_);

  const ClientProcessIdentity::UserScope user_scope_;
  std::unique_ptr<named_mojo_ipc_server::IpcServer> host_server_;
  absl::flat_hash_map<base::ProcessId, Peer> peers_;
  absl::flat_hash_map<mojo::ReceiverId, std::unique_ptr<Connection>>
      connections_;
  base::WeakPtrFactory<ClientRegistryBase> weak_factory_{this};
};

}  // namespace brave_vpn::v2

#endif  // BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_SHARED_CLIENT_REGISTRY_BASE_H_
