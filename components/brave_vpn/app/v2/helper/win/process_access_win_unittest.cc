/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_vpn/app/v2/helper/win/process_access_win.h"

#include <windows.h>

#include <optional>
#include <vector>

#include "base/logging.h"
#include "base/win/access_token.h"
#include "base/win/security_descriptor.h"
#include "base/win/sid.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace brave_vpn::v2 {
namespace {
// AccessCheck() needs the generic mapping of the object type, and there is no
// SecurityObjectType for processes. This is the mapping Windows uses for them.
constexpr GENERIC_MAPPING kProcessGenericMapping = {
    .GenericRead =
        STANDARD_RIGHTS_READ | PROCESS_VM_READ | PROCESS_QUERY_INFORMATION,
    .GenericWrite = STANDARD_RIGHTS_WRITE | PROCESS_CREATE_PROCESS |
                    PROCESS_CREATE_THREAD | PROCESS_VM_OPERATION |
                    PROCESS_VM_WRITE | PROCESS_DUP_HANDLE | PROCESS_TERMINATE |
                    PROCESS_SET_QUOTA | PROCESS_SET_INFORMATION |
                    PROCESS_SUSPEND_RESUME,
    .GenericExecute = STANDARD_RIGHTS_EXECUTE | SYNCHRONIZE |
                      PROCESS_QUERY_LIMITED_INFORMATION,
    .GenericAll = PROCESS_ALL_ACCESS,
};

// An impersonation token that is granted only what the DACL grants to
// INTERACTIVE. A restricted token passes an access check only where its
// restricted SIDs pass as well, so the user's own entries in the DACL don't
// count, as they don't for an agent opening a SYSTEM process. That holds
// whether or not the test runs in an interactive session.
std::optional<base::win::AccessToken> CreateInteractiveOnlyToken() {
  std::optional<base::win::AccessToken> token =
      base::win::AccessToken::FromCurrentProcess(/*impersonation=*/false,
                                                 TOKEN_DUPLICATE);
  if (!token) {
    return std::nullopt;
  }
  const std::vector<base::win::Sid> restricted_sids =
      base::win::Sid::FromKnownSidVector(
          {base::win::WellKnownSid::kInteractive});
  std::optional<base::win::AccessToken> restricted = token->CreateRestricted(
      /*flags=*/0, /*sids_to_disable=*/{}, /*privileges_to_delete=*/{},
      restricted_sids, TOKEN_DUPLICATE);
  if (!restricted) {
    return std::nullopt;
  }
  // AccessCheck() takes an impersonation token.
  return restricted->DuplicateImpersonation();
}
}  // namespace

// Runs against the test's own process, which only gains the grant. Its default
// DACL names the user, SYSTEM and the logon session, never INTERACTIVE, so the
// query check below fails unless the grant was made.
TEST(ProcessAccessWinTest, InteractiveUsersMayOnlyQueryTheProcess) {
  ASSERT_TRUE(AllowAgentsToQueryHelperProcess());

  // AccessCheck() needs the owner and the group as well as the DACL.
  std::optional<base::win::SecurityDescriptor> security_descriptor =
      base::win::SecurityDescriptor::FromHandle(
          ::GetCurrentProcess(), base::win::SecurityObjectType::kKernel,
          OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION |
              DACL_SECURITY_INFORMATION);
  ASSERT_TRUE(security_descriptor);
  std::optional<base::win::AccessToken> token = CreateInteractiveOnlyToken();
  ASSERT_TRUE(token);

  const std::optional<base::win::AccessCheckResult> query =
      security_descriptor->AccessCheck(
          *token, PROCESS_QUERY_LIMITED_INFORMATION, kProcessGenericMapping);
  ASSERT_TRUE(query) << logging::SystemErrorCodeToString(::GetLastError());
  EXPECT_TRUE(query->access_status);

  // Nothing beyond that: reading the helper's memory stays denied.
  const std::optional<base::win::AccessCheckResult> read =
      security_descriptor->AccessCheck(*token, PROCESS_VM_READ,
                                       kProcessGenericMapping);
  ASSERT_TRUE(read) << logging::SystemErrorCodeToString(::GetLastError());
  EXPECT_FALSE(read->access_status);
}

}  // namespace brave_vpn::v2
