/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_vpn/browser/v2/metrics_reporter.h"

#include <algorithm>
#include <utility>

#include "base/check.h"
#include "base/check_deref.h"
#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/metrics/histogram_macros.h"
#include "base/notimplemented.h"
#include "base/time/time.h"
#include "base/types/to_address.h"
#include "brave/components/brave_vpn/common/pref_names.h"
#include "brave/components/constants/pref_names.h"
#include "brave/components/misc_metrics/uptime_monitor.h"
#include "brave/components/p3a_utils/bucket.h"
#include "brave/components/p3a_utils/feature_usage.h"
#include "build/build_config.h"
#include "components/prefs/pref_service.h"

namespace brave_vpn::v2 {
namespace {
constexpr base::TimeDelta kMetricsReportInterval = base::Hours(24);

// Bucket boundaries for the weekly widget usage count.
constexpr int kWidgetUsageBuckets[] = {1, 10, 20};

#if !BUILDFLAG(IS_ANDROID)
constexpr base::TimeDelta kConnectionReportInterval = base::Minutes(1);

// Buckets are tenths of a percent: 0%, 0.5%, 5%, 33%.
constexpr int kConnectedPercentageBuckets[] = {0, 5, 50, 330};
#endif  // !BUILDFLAG(IS_ANDROID)
}  // namespace

MetricsReporter::MetricsReporter(
    PrefService* local_prefs,
    PrefService* profile_prefs,
    base::WeakPtr<misc_metrics::UptimeMonitor> uptime_monitor)
    : local_prefs_(CHECK_DEREF(local_prefs)),
      profile_prefs_(CHECK_DEREF(profile_prefs)),
      uptime_monitor_(std::move(uptime_monitor)),
      widget_usage_storage_(local_prefs,
                            prefs::kBraveVPNWidgetUsageWeeklyStorage)
#if !BUILDFLAG(IS_ANDROID)
      ,
      connected_minutes_storage_(local_prefs,
                                 prefs::kBraveVPNConnectedMinutesWeeklyStorage)
#endif  // !BUILDFLAG(IS_ANDROID)
{
  pref_change_registrar_.Init(profile_prefs);
  pref_change_registrar_.Add(
      kNewTabPageShowBraveVPN,
      base::BindRepeating(&MetricsReporter::HandleShowWidgetChange,
                          base::Unretained(this)));
  RecordAllMetrics(false);
}

MetricsReporter::~MetricsReporter() = default;

void MetricsReporter::OnPurchasedStateChanged(bool is_purchased) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (is_purchased_ == is_purchased) {
    return;
  }
  is_purchased_ = is_purchased;
#if !BUILDFLAG(IS_ANDROID)
  UpdateConnectedSamplingTimer();
#endif  // !BUILDFLAG(IS_ANDROID)
}

void MetricsReporter::RecordAllMetrics(bool new_usage) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (new_usage) {
    p3a_utils::RecordFeatureUsage(base::to_address(local_prefs_),
                                  prefs::kBraveVPNFirstUseTime,
                                  prefs::kBraveVPNLastUseTime);
  }
  p3a_utils::RecordFeatureNewUserReturning(
      base::to_address(local_prefs_), prefs::kBraveVPNFirstUseTime,
      prefs::kBraveVPNLastUseTime, prefs::kBraveVPNUsedSecondDay,
      kNewUserReturningHistogramName);
  p3a_utils::RecordFeatureDaysInMonthUsed(
      base::to_address(local_prefs_), new_usage, prefs::kBraveVPNLastUseTime,
      prefs::kBraveVPNDaysInMonthUsed, kDaysInMonthUsedHistogramName);
  p3a_utils::RecordFeatureLastUsageTimeMetric(base::to_address(local_prefs_),
                                              prefs::kBraveVPNLastUseTime,
                                              kLastUsageTimeHistogramName);

  RecordWidgetUsage(false);
#if !BUILDFLAG(IS_ANDROID)
  // The sampling timer only runs while connected, so refresh the connected
  // share here too; otherwise it would go stale while disconnected.
  RecordConnectedDuration();
#endif  // !BUILDFLAG(IS_ANDROID)

  metrics_report_timer_.Start(FROM_HERE,
                              base::Time::Now() + kMetricsReportInterval,
                              base::BindOnce(&MetricsReporter::RecordAllMetrics,
                                             base::Unretained(this), false));
}

void MetricsReporter::RecordWidgetUsage(bool new_usage) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (new_usage) {
    widget_usage_storage_.AddDelta(1u);
  }
  if (auto total = widget_usage_storage_.GetWeeklySum()) {
    p3a_utils::RecordToHistogramBucket(kWidgetUsageHistogramName,
                                       kWidgetUsageBuckets, total);
  }
}

#if BUILDFLAG(IS_ANDROID)

void MetricsReporter::RecordAndroidBackgroundP3A(int64_t session_start_time_ms,
                                                 int64_t session_end_time_ms) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (session_start_time_ms < 0 || session_end_time_ms < 0 ||
      session_end_time_ms < session_start_time_ms) {
    RecordAllMetrics(false);
    return;
  }

  const base::Time session_start_day =
      base::Time::FromMillisecondsSinceUnixEpoch(
          static_cast<double>(session_start_time_ms))
          .LocalMidnight();
  const base::Time session_end_day =
      base::Time::FromMillisecondsSinceUnixEpoch(
          static_cast<double>(session_end_time_ms))
          .LocalMidnight();

  for (base::Time day = session_start_day; day <= session_end_day;
       day = day.NextLocalMidnight()) {
    const bool is_last_day = day == session_end_day;
    // Call the functions for each day of the session so that the p3a_utils
    // functions produce the correct result.
    p3a_utils::RecordFeatureUsage(base::to_address(local_prefs_),
                                  prefs::kBraveVPNFirstUseTime,
                                  prefs::kBraveVPNLastUseTime, day);
    p3a_utils::RecordFeatureNewUserReturning(
        base::to_address(local_prefs_), prefs::kBraveVPNFirstUseTime,
        prefs::kBraveVPNLastUseTime, prefs::kBraveVPNUsedSecondDay,
        kNewUserReturningHistogramName, is_last_day);
    p3a_utils::RecordFeatureDaysInMonthUsed(
        base::to_address(local_prefs_), day, prefs::kBraveVPNLastUseTime,
        prefs::kBraveVPNDaysInMonthUsed, kDaysInMonthUsedHistogramName,
        is_last_day);
  }
  p3a_utils::RecordFeatureLastUsageTimeMetric(base::to_address(local_prefs_),
                                              prefs::kBraveVPNLastUseTime,
                                              kLastUsageTimeHistogramName);
}

#else  // BUILDFLAG(IS_ANDROID)

void MetricsReporter::OnConnectionStateChanged(bool is_connected) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (is_connected_ == is_connected) {
    return;
  }
  is_connected_ = is_connected;
  if (is_connected_) {
    RecordAllMetrics(true);
  }
  UpdateConnectedSamplingTimer();
}

void MetricsReporter::ReplayAgentMetrics(const base::FilePath& /*pma_file*/) {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  // TODO(https://github.com/brave/brave-browser/issues/54610)
  // Implement Agent's metric replaying from a PMA file. Note that there is one
  // agent per user but one reporter per profile, so every open profile would
  // replay the same file. Replay needs a single owner per browser process.
  // Since file reads block, the logic should be posted to a background thread.
  NOTIMPLEMENTED();
}

#endif  // BUILDFLAG(IS_ANDROID)

void MetricsReporter::HandleShowWidgetChange() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!profile_prefs_->GetBoolean(kNewTabPageShowBraveVPN)) {
    UMA_HISTOGRAM_BOOLEAN(kHideWidgetHistogramName, true);
  }
}

#if !BUILDFLAG(IS_ANDROID)

void MetricsReporter::UpdateConnectedSamplingTimer() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (is_purchased_ && is_connected_) {
    if (!connected_sampling_timer_.IsRunning()) {
      last_connected_sample_time_ = base::TimeTicks::Now();
      connected_sampling_timer_.Start(
          FROM_HERE, kConnectionReportInterval, this,
          &MetricsReporter::SampleConnectedInterval);
    }
  } else if (connected_sampling_timer_.IsRunning()) {
    // Count the partial interval since the last sample before stopping.
    AccumulateConnectedTime();
    connected_sampling_timer_.Stop();
  }
  RecordConnectedDuration();
}

void MetricsReporter::SampleConnectedInterval() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  // The timer only runs while purchased and connected.
  DCHECK(is_purchased_ && is_connected_);
  AccumulateConnectedTime();
  RecordConnectedDuration();
}

void MetricsReporter::AccumulateConnectedTime() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  const base::TimeTicks now = base::TimeTicks::Now();
  // The in-use state is only checked here, so each interval counts either in
  // full or not at all. The error averages out over many intervals.
  if (uptime_monitor_ && uptime_monitor_->IsInUse()) {
    // Cap at one interval: a longer gap means the timer was delayed, e.g. by
    // system sleep, and it is unknown whether the browser was in use then.
    unrecorded_connected_time_ +=
        std::min(now - last_connected_sample_time_, kConnectionReportInterval);
  }
  last_connected_sample_time_ = now;

  if (const int minutes = unrecorded_connected_time_.InMinutes(); minutes > 0) {
    connected_minutes_storage_.AddDelta(static_cast<uint64_t>(minutes));
    unrecorded_connected_time_ -= base::Minutes(minutes);
  }
}

void MetricsReporter::RecordConnectedDuration() {
  DCHECK_CALLED_ON_VALID_SEQUENCE(sequence_checker_);
  if (!is_purchased_ || !uptime_monitor_) {
    return;
  }
  const int total_browser_minutes =
      uptime_monitor_->GetUsedTimeInWeek().InMinutes();
  if (total_browser_minutes <= 0) {
    return;
  }
  const int percentage =
      static_cast<int>(connected_minutes_storage_.GetWeeklySum() * 1000 /
                       static_cast<uint64_t>(total_browser_minutes));
  p3a_utils::RecordToHistogramBucket(kConnectedDurationHistogramName,
                                     kConnectedPercentageBuckets, percentage);
}

#endif  // !BUILDFLAG(IS_ANDROID)

}  // namespace brave_vpn::v2
