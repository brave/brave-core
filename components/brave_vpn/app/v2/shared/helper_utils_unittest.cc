/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_vpn/app/v2/shared/helper_utils.h"

#include <string>

#include "base/files/file_path.h"
#include "base/strings/string_util.h"
#include "build/build_config.h"
#include "mojo/public/cpp/platform/named_platform_channel.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace brave_vpn::v2 {

// The agent and the helper call this independently and must agree, so the
// answer cannot depend on anything that varies between calls.
TEST(BraveVpnHelperUtils, ServerNameIsStableWithinProcess) {
  const mojo::NamedPlatformChannel::ServerName first = GetHelperServerName();
  const mojo::NamedPlatformChannel::ServerName second = GetHelperServerName();

  EXPECT_FALSE(first.empty());
  EXPECT_EQ(first, second);
}

#if BUILDFLAG(IS_LINUX)

// Anywhere other than directly in /run, another process could create the
// socket first or mojo would create a parent directory agents cannot enter.
TEST(BraveVpnHelperUtils, ServerNameIsAnAbsolutePathDirectlyInRun) {
  const base::FilePath path(GetHelperServerName());

  EXPECT_TRUE(path.IsAbsolute());
  EXPECT_EQ(base::FilePath("/run"), path.DirName());
}

#elif BUILDFLAG(IS_WIN)

// Only Administrators and LocalSystem may create pipes under this prefix, which
// is what keeps a user process from claiming the name first.
TEST(BraveVpnHelperUtils, PipeIsCreatedUnderTheAdminProtectedPrefix) {
  const std::wstring pipe_name =
      mojo::NamedPlatformChannel::GetPipeNameFromServerName(
          GetHelperServerName(), kHelperPipeNameType);

  EXPECT_TRUE(base::StartsWith(
      pipe_name, L"\\\\.\\pipe\\ProtectedPrefix\\Administrators\\"));
}

#endif  // BUILDFLAG(IS_LINUX)

}  // namespace brave_vpn::v2
