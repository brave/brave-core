/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_VPN_COMMON_V2_AGENT_UTILS_H_
#define BRAVE_COMPONENTS_BRAVE_VPN_COMMON_V2_AGENT_UTILS_H_

#include <stddef.h>

#include <optional>

#include "base/files/file_path.h"
#include "brave/components/brave_vpn/common/buildflags/buildflags.h"
#include "build/build_config.h"
#include "mojo/public/cpp/platform/named_platform_channel.h"

static_assert(BUILDFLAG(ENABLE_BRAVE_VPN_V2_APPS));

namespace brave_vpn::v2 {

// Returns the NamedMojoIpcServer endpoint name for the VPN agent serving the
// current OS session. The browser and the agent call this independently and
// must arrive at the same value.
//
// The form differs per platform, because mojo's NamedPlatformChannel is a
// different OS primitive on each:
// - Linux: an absolute Unix domain socket path.
// - macOS: a flat Mach bootstrap name.
// - Windows: a bare pipe leaf name.
//
// The name is not a secret and is discoverable by other local processes;
// authentication of peers is expected.
std::optional<mojo::NamedPlatformChannel::ServerName> GetAgentServerName();

#if BUILDFLAG(IS_LINUX)

// Longest socket path mojo::NamedPlatformChannel can bind. Mojo's
// kMaxSocketNameLength is 104 bytes, including the terminator, and Linux is the
// only platform reaching the socket code.
inline constexpr size_t kMaxAgentSocketPathLength = 103;

// Builds the server name for a socket living in |socket_dir|, or nullopt if the
// directory is empty or the resulting path is relative, or it would exceed the
// socket path length limit.
std::optional<mojo::NamedPlatformChannel::ServerName>
GetAgentServerNameForDirectory(const base::FilePath& socket_dir);

#endif  // BUILDFLAG(IS_LINUX)

}  // namespace brave_vpn::v2

#endif  // BRAVE_COMPONENTS_BRAVE_VPN_COMMON_V2_AGENT_UTILS_H_
