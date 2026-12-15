/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_vpn/browser/v2/agent/agent_setting.h"

namespace brave_vpn::v2 {

void AgentSetting::Request(bool value) {
  desired_ = value;
}

bool AgentSetting::OnReported(bool value) {
  const bool should_notify = enabled_ != value || desired_ != value;
  enabled_ = desired_ = value;
  return should_notify;
}

}  // namespace brave_vpn::v2
