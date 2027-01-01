/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_vpn/common/v2/server_process_identity.h"

#include <bsm/libbsm.h>

#include <memory>
#include <optional>
#include <utility>

#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/memory/ptr_util.h"
#include "base/notimplemented.h"
#include "brave/components/brave_vpn/common/v2/identity_channel_mac.h"
#include "mojo/public/cpp/platform/platform_channel_endpoint.h"

namespace brave_vpn::v2 {
namespace {
ServerProcessIdentity::VerificationResult VerifyImpl(
    ServerProcessIdentity::AccountScope account_scope,
    mojo::PlatformHandle receive_handle) {
  const std::optional<audit_token_t> audit_token =
      ReadIdentityMessage(std::move(receive_handle));
  if (!audit_token) {
    // No message, or not the message this contract describes. Not a verdict
    // about the peer: a later connection may well get one.
    return ServerProcessIdentity::VerificationResult::kInconclusive;
  }

  // The kernel stamped the token when the server sent the message, so this is
  // the account it was running as then.
  if (account_scope ==
          ServerProcessIdentity::AccountScope::kPrivilegedAccount &&
      audit_token_to_euid(*audit_token) != 0) {
    VLOG(1) << "Server is not running as root";
    return ServerProcessIdentity::VerificationResult::kRejected;
  }

  // TODO(https://github.com/brave/brave-browser/issues/54634)
  // Implement the verification step on macOS.
  NOTIMPLEMENTED_LOG_ONCE()
      << "Identity verification is not yet implemented on macOS";
  return ServerProcessIdentity::VerificationResult::kAccepted;
}
}  // namespace

// static
std::unique_ptr<ServerProcessIdentity> ServerProcessIdentity::Create(
    const mojo::PlatformChannelEndpoint& /*endpoint*/,
    AccountScope account_scope) {
  // |endpoint| is deliberately unused: on macOS the peer of a Mach port cannot
  // be queried, so the identity comes from a message the server sends on a
  // channel created here rather than from the transport itself.
  std::optional<IdentityChannel> channel = CreateIdentityChannel();
  if (!channel) {
    return nullptr;
  }
  return base::WrapUnique(new ServerProcessIdentity(
      account_scope, std::move(channel->receive_handle),
      std::move(channel->send_handle)));
}

ServerProcessIdentity::ServerProcessIdentity(
    AccountScope account_scope,
    mojo::PlatformHandle receive_handle,
    mojo::PlatformHandle send_handle)
    : account_scope_(account_scope),
      receive_handle_(std::move(receive_handle)),
      send_handle_(std::move(send_handle)) {}

ServerProcessIdentity::VerificationRequestCallback
ServerProcessIdentity::BindVerificationRequest() {
  return base::BindOnce(&VerifyImpl, account_scope_,
                        std::move(receive_handle_));
}

}  // namespace brave_vpn::v2
