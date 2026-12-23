/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_vpn/browser/v2/test/fake_uptime_monitor.h"

namespace brave_vpn::v2 {

FakeUptimeMonitor::FakeUptimeMonitor() = default;

FakeUptimeMonitor::~FakeUptimeMonitor() = default;

base::TimeDelta FakeUptimeMonitor::GetUsedTimeInWeek() const {
  return used_time_in_week_;
}

base::WeakPtr<misc_metrics::UptimeMonitor> FakeUptimeMonitor::GetWeakPtr() {
  return weak_factory_.GetWeakPtr();
}

bool FakeUptimeMonitor::IsInUse() const {
  return is_in_use_;
}

}  // namespace brave_vpn::v2
