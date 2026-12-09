/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_SHARED_CLIENT_PROCESS_IDENTITY_H_
#define BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_SHARED_CLIENT_PROCESS_IDENTITY_H_

#include <cstdint>
#include <string>

#include "base/auto_reset.h"
#include "base/functional/callback.h"
#include "base/memory/ref_counted.h"
#include "base/memory/scoped_refptr.h"
#include "base/process/process_handle.h"
#include "build/build_config.h"

#if BUILDFLAG(IS_WIN)
#include "base/process/process.h"
#elif BUILDFLAG(IS_MAC)
#include <mach/message.h>
#elif BUILDFLAG(IS_LINUX)
#include "base/files/scoped_file.h"
#endif

namespace named_mojo_ipc_server {
struct ConnectionInfo;
}  // namespace named_mojo_ipc_server

namespace brave_vpn::v2 {

// ClientProcessIdentity is a reference to the process on the far end of one
// mojo connection, taken while that connection is being accepted. All member
// functions are cheap and non-blocking; the expensive part of verification is
// posted to a thread pool and reported via a callback.
//
// Refcounted as its ownership is genuinely shared: one accept-time capture is
// reachable from a registry's pid-keyed capture map and from every connection
// that resolved against it, and those connections outlive the capture.
class ClientProcessIdentity : public base::RefCounted<ClientProcessIdentity> {
 public:
  enum class VerificationResult {
    // Verified as Brave client process.
    kAccepted,
    // Verified as NOT a Brave client process: a verdict about the binary, which
    // does not change while it runs.
    kRejected,
    // Could not tell: image replaced mid-update, cert rotated, etc. A later
    // attempt may succeed, so this must never be treated as a rejection.
    kInconclusive,
  };

  enum class UserScope {
    // Only capture peers running as this user and, on Windows, in this session.
    kSameUser,
    // Capture peers of any user, in any session. The process the capture pins
    // must still run as the user that connected on Linux, and be in the session
    // that connected on Windows.
    kAnyUser,
  };

  using VerificationRequestCallback = base::OnceCallback<VerificationResult()>;
  using VerificationResponseCallback =
      base::OnceCallback<void(VerificationResult)>;

  // Creates a ClientProcessIdentity for the peer described by |info| by
  // invoking the capture function. Returns null if the capture fails. The
  // capture function can be overriden in tests by
  // SetClientProcessIdentityCaptureCallbackForTesting().
  // |user_scope| says which users the capture accepts.
  static scoped_refptr<ClientProcessIdentity> Create(
      const named_mojo_ipc_server::ConnectionInfo& info,
      UserScope user_scope);

  ClientProcessIdentity(const ClientProcessIdentity&) = delete;
  ClientProcessIdentity& operator=(const ClientProcessIdentity&) = delete;

  // The peer's pid. Only meaningful as a lookup key: a pid is not an identity,
  // and one read at dispatch time may already name a different process than the
  // one that connected.
  base::ProcessId pid() const { return pid_; }

  // Informational string for logging: a pid, a timestamp, etc.; no sensitive
  // information.
  virtual std::string GetDescription() const;

  // True if |other| names the same process instance, not merely the same pid.
  // Used to notice that a cached identity went stale because its pid was
  // recycled by an unrelated process.
  virtual bool IsSameProcess(const ClientProcessIdentity& other) const;

  // Posts an expensive part of verification to a thread pool with all the
  // necessary platform-specific arguments, and calls |callback| with the
  // result. |callback| is never invoked synchronously, and always runs on the
  // sequence that called Verify(), which must therefore have a current default
  // task runner. Safe to call more than once, and on any number of identities
  // concurrently. Dispatch-time captures carry full platform data too, since
  // the server keeps the connection's ConnectionInfo; they are compared against
  // the accept-time one rather than verified.
  virtual void Verify(VerificationResponseCallback callback) const;

 protected:
  friend class base::RefCounted<ClientProcessIdentity>;

  // PlatformData is what pins one process instance, beyond its pid.
  struct PlatformData {
#if BUILDFLAG(IS_WIN)
    // Held open so the pid cannot be reused while this identity is alive.
    // Braced since Process's default constructor is explicit.
    base::Process process{};
    // Raw FILETIME creation time (100 ns intervals since 1601-01-01 UTC).
    uint64_t creation_time = 0;
#elif BUILDFLAG(IS_MAC)
    // Carries pid and pidversion; also the race-free handle for code-signing
    // checks during verification.
    audit_token_t audit_token = {};
#elif BUILDFLAG(IS_LINUX)
    // Refers to the original process even if its pid number is later reused.
    base::ScopedFD pidfd;
    // Clock ticks since boot. Fixed for the life of the process and independent
    // of the wall clock.
    uint64_t start_time_ticks = 0;
#else
#error "ClientProcessIdentity is not supported on this platform"
#endif
  };

  // Captures a ClientProcessIdentity for the peer described by |info|, with
  // platform-specific data, or returns null if the peer cannot be pinned, or,
  // under UserScope::kSameUser, is not running as this user or is running in
  // a different Windows session.
  static scoped_refptr<ClientProcessIdentity> Capture(
      const named_mojo_ipc_server::ConnectionInfo& info,
      UserScope user_scope);

  ClientProcessIdentity(base::ProcessId pid, PlatformData platform_data);
  virtual ~ClientProcessIdentity();

  // Returns a closure carrying copies of the platform data the blocking
  // verification needs, so it can run without touching the object.
  VerificationRequestCallback BindVerificationRequest() const;

  const base::ProcessId pid_;
  const PlatformData platform_data_;
};

using ClientProcessIdentityCaptureCallback =
    base::RepeatingCallback<scoped_refptr<ClientProcessIdentity>(
        const named_mojo_ipc_server::ConnectionInfo& info,
        ClientProcessIdentity::UserScope user_scope)>;

[[nodiscard]] base::AutoReset<ClientProcessIdentityCaptureCallback>
SetClientProcessIdentityCaptureCallbackForTesting(  // IN-TEST
    ClientProcessIdentityCaptureCallback callback);

}  // namespace brave_vpn::v2

#endif  // BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_SHARED_CLIENT_PROCESS_IDENTITY_H_
