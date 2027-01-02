/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_HELPER_WIN_PROCESS_ACCESS_WIN_H_
#define BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_HELPER_WIN_PROCESS_ACCESS_WIN_H_

namespace brave_vpn::v2 {

// Grants interactive users PROCESS_QUERY_LIMITED_INFORMATION on the helper's
// own process. An agent needs it to pin the process serving its connection, and
// a process running as SYSTEM doesn't grant it to users by default. Must run
// before the helper starts serving. Returns false, with the reason logged, if
// the process DACL could not be updated.
bool AllowAgentsToQueryHelperProcess();

}  // namespace brave_vpn::v2

#endif  // BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_HELPER_WIN_PROCESS_ACCESS_WIN_H_
