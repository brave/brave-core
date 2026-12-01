/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_vpn/app/v2/helper/helper_app.h"

#include <utility>

#include "base/logging.h"
#include "base/message_loop/message_pump_type.h"

namespace brave_vpn::v2 {

HelperApp::HelperApp() : AppBase(base::MessagePumpType::IO) {}

HelperApp::~HelperApp() = default;

int HelperApp::RunMainLoop(base::OnceClosure run_until_shutdown) {
  VLOG(1) << "Hello from the Brave VPN Helper!";
  std::move(run_until_shutdown).Run();
  return 0;
}

}  // namespace brave_vpn::v2
