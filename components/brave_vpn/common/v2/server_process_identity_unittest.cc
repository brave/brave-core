/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_vpn/common/v2/server_process_identity.h"

#include <memory>
#include <optional>

#include "base/check.h"
#include "base/test/task_environment.h"
#include "base/test/test_future.h"
#include "build/build_config.h"
#include "mojo/public/cpp/platform/platform_channel.h"
#include "testing/gtest/include/gtest/gtest.h"

#if BUILDFLAG(IS_WIN)
#include "base/win/access_token.h"
#include "base/win/sid.h"
#else  // BUILDFLAG(IS_WIN)
#include <unistd.h>
#endif  // BUILDFLAG(IS_WIN)

#if BUILDFLAG(IS_MAC)
#include "brave/components/brave_vpn/common/v2/identity_channel_mac.h"
#endif  // BUILDFLAG(IS_MAC)

namespace brave_vpn::v2 {
namespace {
using AccountScope = ServerProcessIdentity::AccountScope;
using VerificationResult = ServerProcessIdentity::VerificationResult;

// Whether the test process runs as a kPrivilegedAccount-accepted account.
bool IsTestProcessPrivileged() {
#if BUILDFLAG(IS_WIN)
  // A pipe takes its owner from the creating token's default owner, which is
  // Administrators for an elevated administrator.
  const std::optional<base::win::AccessToken> token =
      base::win::AccessToken::FromCurrentProcess();
  CHECK(token);
  const base::win::Sid owner = token->Owner();
  return owner == base::win::Sid(base::win::WellKnownSid::kLocalSystem) ||
         owner ==
             base::win::Sid(base::win::WellKnownSid::kBuiltinAdministrators);
#else   // BUILDFLAG(IS_WIN)
  return ::geteuid() == 0;
#endif  // BUILDFLAG(IS_WIN)
}
}  // namespace

// The server is this test process, on the other end of a channel it created.
class ServerProcessIdentityTest : public testing::Test {
 protected:
  VerificationResult CaptureAndVerify(AccountScope account_scope,
                                      bool send_identity_message = true) {
    mojo::PlatformChannel channel;
    std::unique_ptr<ServerProcessIdentity> identity =
        ServerProcessIdentity::Create(channel.remote_endpoint(), account_scope);
    CHECK(identity);
#if BUILDFLAG(IS_MAC)
    // What the server does in Initialize() when handed the channel.
    if (send_identity_message) {
      SendIdentityMessage(identity->TakeSendHandle());
    }
#endif  // BUILDFLAG(IS_MAC)
    base::test::TestFuture<VerificationResult> result;
    identity->Verify(result.GetCallback());
    return result.Get();
  }

  base::test::TaskEnvironment task_environment_;
};

TEST_F(ServerProcessIdentityTest, AnyAccountAcceptsProcess) {
  EXPECT_EQ(VerificationResult::kAccepted,
            CaptureAndVerify(AccountScope::kAnyAccount));
}

TEST_F(ServerProcessIdentityTest, PrivilegedAccountRejectsUnprivilegedProcess) {
  if (IsTestProcessPrivileged()) {
    GTEST_SKIP() << "The test process runs privileged";
  }
  EXPECT_EQ(VerificationResult::kRejected,
            CaptureAndVerify(AccountScope::kPrivilegedAccount));
}

TEST_F(ServerProcessIdentityTest, PrivilegedAccountAcceptsPrivilegedProcess) {
  if (!IsTestProcessPrivileged()) {
    GTEST_SKIP() << "The test process does not run privileged";
  }
  EXPECT_EQ(VerificationResult::kAccepted,
            CaptureAndVerify(AccountScope::kPrivilegedAccount));
}

#if BUILDFLAG(IS_MAC)
// Without the server's message there is no account to check.
TEST_F(ServerProcessIdentityTest, MissingIdentityMessageIsInconclusive) {
  for (const AccountScope account_scope :
       {AccountScope::kAnyAccount, AccountScope::kPrivilegedAccount}) {
    EXPECT_EQ(VerificationResult::kInconclusive,
              CaptureAndVerify(account_scope, /*send_identity_message=*/false));
  }
}
#endif  // BUILDFLAG(IS_MAC)

}  // namespace brave_vpn::v2
