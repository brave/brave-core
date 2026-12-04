/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_VPN_BROWSER_V2_TEST_FAKE_UPTIME_MONITOR_H_
#define BRAVE_COMPONENTS_BRAVE_VPN_BROWSER_V2_TEST_FAKE_UPTIME_MONITOR_H_

#include "base/memory/weak_ptr.h"
#include "base/time/time.h"
#include "brave/components/misc_metrics/uptime_monitor.h"

namespace brave_vpn::v2 {

// By default, the browser is in use and has been used for 100 minutes this
// week.
class FakeUptimeMonitor : public misc_metrics::UptimeMonitor {
 public:
  FakeUptimeMonitor();
  ~FakeUptimeMonitor() override;

  // misc_metrics::UptimeMonitor overrides:
  base::TimeDelta GetUsedTimeInWeek() const override;
  base::WeakPtr<misc_metrics::UptimeMonitor> GetWeakPtr() override;
  bool IsInUse() const override;

  void set_used_time_in_week(base::TimeDelta used_time) {
    used_time_in_week_ = used_time;
  }
  void set_is_in_use(bool is_in_use) { is_in_use_ = is_in_use; }

 private:
  base::TimeDelta used_time_in_week_ = base::Minutes(100);
  bool is_in_use_ = true;
  base::WeakPtrFactory<FakeUptimeMonitor> weak_factory_{this};
};

}  // namespace brave_vpn::v2

#endif  // BRAVE_COMPONENTS_BRAVE_VPN_BROWSER_V2_TEST_FAKE_UPTIME_MONITOR_H_
