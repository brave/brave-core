/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_SHARED_TEST_CLIENT_REGISTRY_TEST_ENVIRONMENT_H_
#define BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_SHARED_TEST_CLIENT_REGISTRY_TEST_ENVIRONMENT_H_

#include <memory>
#include <optional>
#include <vector>

#include "base/auto_reset.h"
#include "base/check.h"
#include "base/containers/flat_map.h"
#include "base/memory/scoped_refptr.h"
#include "base/process/process_handle.h"
#include "brave/components/brave_vpn/app/v2/shared/client_process_identity.h"
#include "components/named_mojo_ipc_server/connection_info.h"
#include "components/named_mojo_ipc_server/fake_ipc_server.h"
#include "components/named_mojo_ipc_server/ipc_server.h"
#include "mojo/public/cpp/bindings/receiver_set.h"

namespace brave_vpn::v2 {

// Plays the IPC server and the platform identity capture for a registry under
// test, so a test can open, dispatch and drop connections from any pid without
// a real endpoint. Installs the capture hook for its own lifetime, and must
// outlive every server it creates.
class ClientRegistryTestEnvironment {
 public:
  // |expected_user_scope|, if set, is checked on every capture.
  explicit ClientRegistryTestEnvironment(
      std::optional<ClientProcessIdentity::UserScope> expected_user_scope =
          std::nullopt);
  ~ClientRegistryTestEnvironment();

  ClientRegistryTestEnvironment(const ClientRegistryTestEnvironment&) = delete;
  ClientRegistryTestEnvironment& operator=(
      const ClientRegistryTestEnvironment&) = delete;

  // A distinct pid per connection unless a test says otherwise, so the common
  // case looks like separate client processes.
  static base::ProcessId PidForConnection(mojo::ReceiverId connection);

  // The server to hand the registry under test. Every server created here
  // reports to the same state, so a test may replace the registry.
  std::unique_ptr<named_mojo_ipc_server::IpcServer> CreateServer();

  const named_mojo_ipc_server::FakeIpcServer::TestState& server_state() const {
    return server_state_;
  }
  const named_mojo_ipc_server::ConnectionInfo& current_connection_info() const {
    CHECK(server_state_.current_connection_info);
    return *server_state_.current_connection_info;
  }

  // Mojo's ReceiverSet hands out ids from a monotonic counter and never reuses
  // them, so a dropped connection's id can never come back.
  mojo::ReceiverId NextConnectionId() { return ++last_connection_id_; }

  // Records which process |connection| belongs to. A connection with no pid
  // recorded reports the null pid.
  void SetConnectionPid(mojo::ReceiverId connection, base::ProcessId pid);
  bool HasConnectionPid(mojo::ReceiverId connection) const;

  // Points the fake server at |connection| and the capture at the pid that
  // connection belongs to, the way the real pair agree on both.
  void SetDispatchingConnection(mojo::ReceiverId connection);

  // An overload that explicitly sets the pid for the connection.
  void SetDispatchingConnection(mojo::ReceiverId connection,
                                base::ProcessId pid);

  // Reports a dropped connection the way NamedMojoIpcServer does: the
  // disconnecting receiver is current while the handler runs.
  void DisconnectConnection(mojo::ReceiverId connection);

  // What the next captures return.
  void set_capture_fails(bool fails) { capture_fails_ = fails; }
  void set_is_same_process(bool is_same_process) {
    is_same_process_ = is_same_process;
  }
  void set_verification_result(
      ClientProcessIdentity::VerificationResult result) {
    verification_result_ = result;
  }

  // The user scope of every capture so far, oldest first.
  const std::vector<ClientProcessIdentity::UserScope>& captured_user_scopes()
      const {
    return captured_user_scopes_;
  }

  void ClearCapturedUserScopes();

 private:
  scoped_refptr<ClientProcessIdentity> Capture(
      const named_mojo_ipc_server::ConnectionInfo& info,
      ClientProcessIdentity::UserScope user_scope);

  const std::optional<ClientProcessIdentity::UserScope> expected_user_scope_;
  named_mojo_ipc_server::FakeIpcServer::TestState server_state_;
  mojo::ReceiverId last_connection_id_ = 0;
  base::flat_map<mojo::ReceiverId, base::ProcessId> connection_pids_;
  base::ProcessId current_connection_pid_ = base::kNullProcessId;
  bool capture_fails_ = false;
  bool is_same_process_ = true;
  ClientProcessIdentity::VerificationResult verification_result_ =
      ClientProcessIdentity::VerificationResult::kAccepted;
  std::vector<ClientProcessIdentity::UserScope> captured_user_scopes_;

  // Last, so the hook is removed before anything it reads goes away.
  base::AutoReset<ClientProcessIdentityCaptureCallback> capture_callback_reset_;
};

}  // namespace brave_vpn::v2

#endif  // BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_SHARED_TEST_CLIENT_REGISTRY_TEST_ENVIRONMENT_H_
