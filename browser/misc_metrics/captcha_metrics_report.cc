/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/misc_metrics/captcha_metrics_report.h"

#include <string_view>

#include "base/location.h"
#include "base/timer/wall_clock_timer.h"
#include "components/prefs/pref_service.h"

namespace misc_metrics {

void MaybeReportAndReschedule(PrefService* local_state,
                              std::string_view last_record_time_pref,
                              base::TimeDelta interval,
                              base::WallClockTimer& timer,
                              base::RepeatingClosure callback,
                              std::string_view counts_dict_pref,
                              base::FunctionRef<void()> report) {
  base::Time now = base::Time::Now();
  base::Time last_recorded_time = local_state->GetTime(last_record_time_pref);

  // We have already collected the metrics at the |last_recorded_time| but
  // if hit this condition, it means the browser process was destroyed
  // in between. So, we need to re-schedule the timer again to capture the
  // reports.
  if (!last_recorded_time.is_null() && now - last_recorded_time < interval) {
    timer.Start(FROM_HERE, last_recorded_time + interval, callback);
    return;
  }

  // In the first ever recorded run, last_recorded_time is null and so are the
  // various captcha storages. So, we can skip emitting as it doesn't reflect
  // no captchas were seen.
  if (!last_recorded_time.is_null()) {
    report();

    // Re-initialize the dict.
    local_state->ClearPref(counts_dict_pref);
  }

  // Update the last recorded time to now, and start the timer.
  local_state->SetTime(last_record_time_pref, now);
  timer.Start(FROM_HERE, now + interval, callback);
}

}  // namespace misc_metrics
