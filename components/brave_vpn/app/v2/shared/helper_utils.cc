/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_vpn/app/v2/shared/helper_utils.h"

#include <stddef.h>

#include <string>
#include <string_view>

#include "base/files/file_path.h"
#include "base/strings/utf_string_conversions.h"
#include "brave/components/brave_vpn/common/v2/branding_buildflags.h"
#include "build/build_config.h"

#if BUILDFLAG(IS_MAC)
#include <servers/bootstrap.h>
#endif

namespace brave_vpn::v2 {
namespace {
constexpr char kHelperServerName[] = BUILDFLAG(VPN_HELPER_IPC_NAME);

#if BUILDFLAG(IS_MAC)
// Mojo only DCHECKs this, so a release build would silently register a
// truncated or rejected name.
static_assert(std::string_view(kHelperServerName).size() <
                  static_cast<size_t>(BOOTSTRAP_MAX_NAME_LEN),
              "Helper bootstrap name exceeds BOOTSTRAP_MAX_NAME_LEN");
#endif  // BUILDFLAG(IS_MAC)

#if BUILDFLAG(IS_LINUX)
// Root-owned and not writable by anyone else, which is what keeps the name
// from being claimed by another process. Mojo creates the socket's parent
// directory with mode 0700 if it is missing, which would lock agents out, so
// the socket sits directly in a directory that always exists.
constexpr char kHelperSocketDirectory[] = "/run";

// Longest socket path mojo::NamedPlatformChannel can bind. Mojo's
// kMaxSocketNameLength is 104 bytes, including the terminator, and Linux is the
// only platform reaching the socket code.
constexpr size_t kMaxHelperSocketPathLength = 103;

static_assert(std::string_view(kHelperSocketDirectory).size() + 1 +
                      std::string_view(kHelperServerName).size() <=
                  kMaxHelperSocketPathLength,
              "Helper socket path exceeds the socket name limit");
#endif  // BUILDFLAG(IS_LINUX)
}  // namespace

mojo::NamedPlatformChannel::ServerName GetHelperServerName() {
#if BUILDFLAG(IS_WIN)
  return base::ASCIIToWide(kHelperServerName);
#elif BUILDFLAG(IS_MAC)
  return std::string(kHelperServerName);
#elif BUILDFLAG(IS_LINUX)
  return base::FilePath(kHelperSocketDirectory)
      .Append(kHelperServerName)
      .value();
#else
#error unsupported platform
#endif
}

}  // namespace brave_vpn::v2
