/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_vpn/app/v2/shared/test/client_registry_test_environment.h"

#include <memory>

#include "base/functional/bind.h"
#include "base/test/bind.h"
#include "brave/components/brave_vpn/app/v2/shared/test/fake_client_process_identity.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace brave_vpn::v2 {

ClientRegistryTestEnvironment::ClientRegistryTestEnvironment(
    std::optional<ClientProcessIdentity::UserScope> expected_user_scope)
    : expected_user_scope_(expected_user_scope),
      capture_callback_reset_(SetClientProcessIdentityCaptureCallbackForTesting(
          base::BindRepeating(&ClientRegistryTestEnvironment::Capture,
                              base::Unretained(this)))) {}

ClientRegistryTestEnvironment::~ClientRegistryTestEnvironment() = default;

// static
base::ProcessId ClientRegistryTestEnvironment::PidForConnection(
    mojo::ReceiverId connection) {
  return static_cast<base::ProcessId>(1000 + connection);
}

std::unique_ptr<named_mojo_ipc_server::IpcServer>
ClientRegistryTestEnvironment::CreateServer() {
  return std::make_unique<named_mojo_ipc_server::FakeIpcServer>(&server_state_);
}

void ClientRegistryTestEnvironment::SetConnectionPid(
    mojo::ReceiverId connection,
    base::ProcessId pid) {
  connection_pids_[connection] = pid;
}

bool ClientRegistryTestEnvironment::HasConnectionPid(
    mojo::ReceiverId connection) const {
  return connection_pids_.contains(connection);
}

void ClientRegistryTestEnvironment::SetDispatchingConnection(
    mojo::ReceiverId connection) {
  server_state_.current_receiver = connection;
  server_state_.current_connection_info =
      std::make_unique<named_mojo_ipc_server::ConnectionInfo>();
  const auto it = connection_pids_.find(connection);
  current_connection_pid_ =
      it == connection_pids_.end() ? base::kNullProcessId : it->second;
}

void ClientRegistryTestEnvironment::SetDispatchingConnection(
    mojo::ReceiverId connection,
    base::ProcessId pid) {
  server_state_.current_receiver = connection;
  server_state_.current_connection_info =
      std::make_unique<named_mojo_ipc_server::ConnectionInfo>();
  connection_pids_[connection] = current_connection_pid_ = pid;
}

void ClientRegistryTestEnvironment::DisconnectConnection(
    mojo::ReceiverId connection) {
  server_state_.current_receiver = connection;
  server_state_.disconnect_handler.Run();
}

void ClientRegistryTestEnvironment::ClearCapturedUserScopes() {
  captured_user_scopes_.clear();
}

scoped_refptr<ClientProcessIdentity> ClientRegistryTestEnvironment::Capture(
    const named_mojo_ipc_server::ConnectionInfo&,
    ClientProcessIdentity::UserScope user_scope) {
  if (expected_user_scope_) {
    EXPECT_EQ(*expected_user_scope_, user_scope);
  }
  captured_user_scopes_.push_back(user_scope);
  if (capture_fails_) {
    return nullptr;
  }
  // Read when verification runs rather than now, so a test may change the
  // verdict after the capture was taken.
  return base::MakeRefCounted<FakeClientProcessIdentity>(
      current_connection_pid_,
      base::BindLambdaForTesting([this] { return verification_result_; }),
      is_same_process_);
}

}  // namespace brave_vpn::v2
