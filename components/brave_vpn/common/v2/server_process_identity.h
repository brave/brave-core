/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_VPN_COMMON_V2_SERVER_PROCESS_IDENTITY_H_
#define BRAVE_COMPONENTS_BRAVE_VPN_COMMON_V2_SERVER_PROCESS_IDENTITY_H_

#include <memory>

#include "base/functional/callback.h"
#include "base/process/process.h"
#include "base/process/process_handle.h"
#include "base/time/time.h"
#include "brave/components/brave_vpn/common/buildflags/buildflags.h"
#include "build/build_config.h"
#include "mojo/public/cpp/platform/platform_channel_endpoint.h"
#include "mojo/public/cpp/platform/platform_handle.h"

static_assert(BUILDFLAG(ENABLE_BRAVE_VPN_V2_APPS));

namespace brave_vpn::v2 {

// ServerProcessIdentity is a reference to the process serving one connection to
// a named IPC server, taken while that connection is being established. All
// member functions are cheap and non-blocking, and the expensive part of
// verification is posted to a thread pool and reported via a callback.
//
// How the peer is pinned differs by platform, which is why capture happens on
// the connecting sequence while the transport endpoint is still intact:
//  - Windows and Linux: read the server's process from the endpoint, before
//    mojo consumes it to accept the invitation.
//  - macOS: there is no way to ask who holds a Mach port's receive right, and a
//    peer's audit token only ever arrives stamped by the kernel on a message.
//    So the client creates an identity channel here, hands the send right to
//    the server in Initialize(), and reads the token off the reply.
class ServerProcessIdentity {
 public:
  // The account the server has to run as, checked on top of verification.
  enum class AccountScope {
    // An account only the OS and administrators control: root on Linux and
    // macOS, SYSTEM or Administrators on Windows. The helper runs as one.
    kPrivilegedAccount,
    // Any account. The agent runs as the user it serves.
    kAnyAccount,
  };

  enum class VerificationResult {
    // Verified as the Brave VPN server the client expects.
    kAccepted,
    // Verified as NOT the Brave VPN server the client expects: a verdict about
    // the binary, or the account it runs as, neither of which changes while it
    // runs.
    kRejected,
    // Could not tell: image replaced mid-update, cert rotated, no identity
    // message arrived. A later attempt may succeed, so this must
    // never be treated as a rejection.
    kInconclusive,
  };

  using VerificationRequestCallback = base::OnceCallback<VerificationResult()>;
  using VerificationResponseCallback =
      base::OnceCallback<void(VerificationResult)>;

  // Captures the identity of the server reachable through |endpoint|, or
  // returns null if the peer cannot be pinned. Runs on the connecting sequence,
  // before mojo consumes |endpoint|; may block depending on a platform.
  // |account_scope| is a pass-through parameter, and is enforced at the
  // verification step.
  static std::unique_ptr<ServerProcessIdentity> Create(
      const mojo::PlatformChannelEndpoint& endpoint,
      AccountScope account_scope);

  virtual ~ServerProcessIdentity();

  ServerProcessIdentity(const ServerProcessIdentity&) = delete;
  ServerProcessIdentity& operator=(const ServerProcessIdentity&) = delete;

  // The send channel handle to hand the server in Initialize(), on platforms
  // where the server has to speak before it can be identified at all. An
  // invalid handle everywhere else, which tells the server this client is not
  // asking to verify it. May only be called once.
  mojo::PlatformHandle TakeSendHandle();

  // Posts an expensive part of verification to a thread pool with all the
  // platform-specific arguments it needs, and calls |callback| with the result.
  // |callback| is never invoked synchronously, and always runs on the sequence
  // that called Verify(), which must therefore have a current default task
  // runner. May only be called once: on macOS the verification consumes the
  // identity channel, which carries a single message.
  virtual void Verify(VerificationResponseCallback callback);

 protected:
#if BUILDFLAG(IS_WIN)
  ServerProcessIdentity(AccountScope account_scope,
                        base::Process process,
                        bool is_server_privileged);
#elif BUILDFLAG(IS_LINUX)
  ServerProcessIdentity(AccountScope account_scope,
                        base::ProcessId pid,
                        base::Time creation_time,
                        bool is_server_privileged);
#elif BUILDFLAG(IS_MAC)
  ServerProcessIdentity(AccountScope account_scope,
                        mojo::PlatformHandle receive_handle,
                        mojo::PlatformHandle send_handle);
#endif  // BUILDFLAG(IS_MAC)

  // Returns a closure carrying copies of the platform data the blocking
  // verification needs, so it can run without touching the object. Consumes
  // what it takes, so this may only be called once.
  VerificationRequestCallback BindVerificationRequest();

  const AccountScope account_scope_;
#if BUILDFLAG(IS_WIN)
  base::Process process_;
  const bool is_server_privileged_;
#elif BUILDFLAG(IS_LINUX)
  const base::ProcessId pid_;
  const base::Time creation_time_;
  const bool is_server_privileged_;
#elif BUILDFLAG(IS_MAC)
  mojo::PlatformHandle receive_handle_;
#endif  // BUILDFLAG(IS_MAC)
  mojo::PlatformHandle send_handle_;
};

}  // namespace brave_vpn::v2

#endif  // BRAVE_COMPONENTS_BRAVE_VPN_COMMON_V2_SERVER_PROCESS_IDENTITY_H_
