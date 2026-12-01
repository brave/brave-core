/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_HELPER_HELPER_APP_H_
#define BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_HELPER_HELPER_APP_H_

#include "base/functional/callback.h"
#include "brave/components/brave_vpn/app/v2/shared/app_base.h"

namespace brave_vpn::v2 {

// Main application logic for the privileged Brave VPN helper process.
class HelperApp final : public AppBase {
 public:
  HelperApp();
  ~HelperApp() override;

 private:
  int RunMainLoop(base::OnceClosure run_until_shutdown) override;
};

}  // namespace brave_vpn::v2

#endif  // BRAVE_COMPONENTS_BRAVE_VPN_APP_V2_HELPER_HELPER_APP_H_
