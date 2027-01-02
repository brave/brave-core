/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_vpn/common/v2/server_process_identity.h"

#include <windows.h>

#include <memory>
#include <utility>

#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/memory/ptr_util.h"
#include "base/notimplemented.h"
#include "base/process/process.h"
#include "mojo/public/cpp/platform/named_platform_channel.h"
#include "mojo/public/cpp/platform/platform_channel_endpoint.h"
#include "mojo/public/cpp/platform/platform_handle.h"

namespace brave_vpn::v2 {
namespace {
ServerProcessIdentity::VerificationResult VerifyImpl(
    ServerProcessIdentity::AccountScope account_scope,
    base::Process process,
    bool is_server_privileged) {
  if (!process.IsValid()) {
    return ServerProcessIdentity::VerificationResult::kInconclusive;
  }

  if (account_scope ==
          ServerProcessIdentity::AccountScope::kPrivilegedAccount &&
      !is_server_privileged) {
    VLOG(1) << "Server pipe is not owned by SYSTEM or Administrators";
    return ServerProcessIdentity::VerificationResult::kRejected;
  }

  // TODO(https://github.com/brave/brave-browser/issues/54633)
  // Implement the verification step on Windows.
  NOTIMPLEMENTED_LOG_ONCE()
      << "Identity verification is not yet implemented on Windows";
  return ServerProcessIdentity::VerificationResult::kAccepted;
}
}  // namespace

// static
std::unique_ptr<ServerProcessIdentity> ServerProcessIdentity::Create(
    const mojo::PlatformChannelEndpoint& endpoint,
    AccountScope account_scope) {
  if (!endpoint.is_valid()) {
    return nullptr;
  }

  const HANDLE pipe = endpoint.platform_handle().GetHandle().get();
  ULONG server_pid = 0;
  if (!::GetNamedPipeServerProcessId(pipe, &server_pid)) {
    VLOG(1) << "Could not read the server's pid from the pipe";
    return nullptr;
  }

  // Pin the process: a pid on its own is not an identity, and holding a handle
  // is what stops it being recycled under us between here and verification.
  base::Process process =
      base::Process::OpenWithAccess(static_cast<base::ProcessId>(server_pid),
                                    PROCESS_QUERY_LIMITED_INFORMATION);
  if (!process.IsValid()) {
    VLOG(1) << "Could not open the server process " << server_pid;
    return nullptr;
  }

  // A user process usually cannot open a privileged process's token, so the
  // account is read off the pipe instead. The owner identifies the server only
  // because the server's pipe denies other users FILE_CREATE_PIPE_INSTANCE, so
  // every instance of it was created by the owner's side.
  const bool is_server_privileged =
      mojo::NamedPlatformChannel::IsPipeOwnerPrivileged(pipe);

  return base::WrapUnique(new ServerProcessIdentity(
      account_scope, std::move(process), is_server_privileged));
}

ServerProcessIdentity::ServerProcessIdentity(AccountScope account_scope,
                                             base::Process process,
                                             bool is_server_privileged)
    : account_scope_(account_scope),
      process_(std::move(process)),
      is_server_privileged_(is_server_privileged) {}

ServerProcessIdentity::VerificationRequestCallback
ServerProcessIdentity::BindVerificationRequest() {
  return base::BindOnce(&VerifyImpl, account_scope_, std::move(process_),
                        is_server_privileged_);
}

}  // namespace brave_vpn::v2
