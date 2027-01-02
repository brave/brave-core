/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_SHARED_HELPER_UTILS_H_
#define BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_SHARED_HELPER_UTILS_H_

#include "build/build_config.h"
#include "mojo/public/cpp/platform/named_platform_channel.h"

namespace brave_vpn::v2 {

// Returns the NamedMojoIpcServer endpoint name of the VPN helper. The agent and
// the helper call this independently and must arrive at the same value. One
// helper serves every user and session on the machine, so unlike the agent's
// name this one is fixed.
//
// The form differs per platform, because mojo's NamedPlatformChannel is a
// different OS primitive on each:
// - Linux: an absolute Unix domain socket path in /run. Only root can create
//   entries there, so no other process can claim the name first.
// - macOS: the Mach service name the helper's launchd plist declares, which is
//   the only name launchd lets the helper check in.
// - Windows: a bare pipe leaf name, used with kHelperPipeNameType.
//
// The name is not a secret and is discoverable by other local processes;
// authentication of peers is expected.
mojo::NamedPlatformChannel::ServerName GetHelperServerName();

#if BUILDFLAG(IS_WIN)
// Places the helper's pipe under a prefix where only Administrators and
// LocalSystem may create pipes, so a user process cannot claim the name first.
// It changes the pipe's path, so the agent must connect with the same type.
inline constexpr mojo::NamedPlatformChannel::PipeNameType kHelperPipeNameType =
    mojo::NamedPlatformChannel::PipeNameType::kAdminProtected;
#endif  // BUILDFLAG(IS_WIN)

}  // namespace brave_vpn::v2

#endif  // BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_SHARED_HELPER_UTILS_H_
