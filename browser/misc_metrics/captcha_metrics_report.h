/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_MISC_METRICS_CAPTCHA_METRICS_REPORT_H_
#define BRAVE_BROWSER_MISC_METRICS_CAPTCHA_METRICS_REPORT_H_

#include <string_view>

#include "base/functional/callback.h"
#include "base/functional/function_ref.h"
#include "base/time/time.h"

class PrefService;

namespace base {
class WallClockTimer;
}  // namespace base

namespace misc_metrics {

// Runs |report| when |interval| has elapsed since |last_record_time_pref|,
// then clears |counts_dict_pref| and reschedules |timer| with |callback|.
// Skips |report| on a first-ever run. Reschedules without reporting when the
// interval has not yet elapsed.
// |callback| is stored on |timer| until it fires or |timer| is destroyed, so
// the callback target must outlive |timer|. Callers that own |timer| as a
// member may bind with base::Unretained(this).
void MaybeReportAndReschedule(PrefService* local_state,
                              std::string_view last_record_time_pref,
                              base::TimeDelta interval,
                              base::WallClockTimer& timer,
                              base::RepeatingClosure callback,
                              std::string_view counts_dict_pref,
                              base::FunctionRef<void()> report);

}  // namespace misc_metrics

#endif  // BRAVE_BROWSER_MISC_METRICS_CAPTCHA_METRICS_REPORT_H_
