/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_VPN_BROWSER_V2_AGENT_AGENT_SETTING_H_
#define BRAVE_COMPONENTS_BRAVE_VPN_BROWSER_V2_AGENT_AGENT_SETTING_H_

namespace brave_vpn::v2 {

// Browser-side view of a setting the VPN agent owns: it tracks the current
// value plus the value this browser last requested and the agent hasn't
// reported on yet.
class AgentSetting {
 public:
  bool enabled() const { return enabled_; }

  void Request(bool value);

  // Records a report from the agent; returns whether observers should be
  // notified: the value changed, or it answers a request this browser made for
  // a different value (i.e. the agent declined).
  [[nodiscard]] bool OnReported(bool value);

 private:
  bool enabled_ = false;
  bool desired_ = false;
};

}  // namespace brave_vpn::v2

#endif  // BRAVE_COMPONENTS_BRAVE_VPN_BROWSER_V2_AGENT_AGENT_SETTING_H_
