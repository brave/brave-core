/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_vpn/app/v2/helper/win/process_access_win.h"

#include <windows.h>

#include <accctrl.h>

#include <optional>

#include "base/logging.h"
#include "base/win/access_control_list.h"
#include "base/win/security_descriptor.h"
#include "base/win/sid.h"

namespace brave_vpn::v2 {

bool AllowAgentsToQueryHelperProcess() {
  // The pseudo handle carries full access to the process, which includes the
  // READ_CONTROL and WRITE_DAC this needs.
  const HANDLE process = ::GetCurrentProcess();
  std::optional<base::win::SecurityDescriptor> security_descriptor =
      base::win::SecurityDescriptor::FromHandle(
          process, base::win::SecurityObjectType::kKernel,
          DACL_SECURITY_INFORMATION);
  if (!security_descriptor) {
    PLOG(ERROR) << "Could not read the helper process DACL";
    return false;
  }

  // Agents run in interactive logon sessions, local or remote, and every such
  // token carries the INTERACTIVE group.
  if (!security_descriptor->SetDaclEntry(base::win::WellKnownSid::kInteractive,
                                         base::win::SecurityAccessMode::kGrant,
                                         PROCESS_QUERY_LIMITED_INFORMATION,
                                         NO_INHERITANCE) ||
      !security_descriptor->WriteToHandle(
          process, base::win::SecurityObjectType::kKernel,
          DACL_SECURITY_INFORMATION)) {
    PLOG(ERROR) << "Could not update the helper process DACL";
    return false;
  }
  return true;
}

}  // namespace brave_vpn::v2
