/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_VPN_BROWSER_V2_METRICS_REPORTER_H_
#define BRAVE_COMPONENTS_BRAVE_VPN_BROWSER_V2_METRICS_REPORTER_H_

#include <cstdint>

#include "base/memory/raw_ref.h"
#include "base/memory/weak_ptr.h"
#include "base/sequence_checker.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "base/timer/wall_clock_timer.h"
#include "brave/components/time_period_storage/weekly_storage.h"
#include "build/build_config.h"
#include "components/prefs/pref_change_registrar.h"

class PrefService;

namespace base {
class FilePath;
}  // namespace base

namespace misc_metrics {
class UptimeMonitor;
}  // namespace misc_metrics

namespace brave_vpn::v2 {

inline constexpr char kNewUserReturningHistogramName[] =
    "Brave.VPN.NewUserReturning";
inline constexpr char kDaysInMonthUsedHistogramName[] =
    "Brave.VPN.DaysInMonthUsed";
inline constexpr char kLastUsageTimeHistogramName[] = "Brave.VPN.LastUsageTime";
inline constexpr char kWidgetUsageHistogramName[] = "Brave.VPN.WidgetUsage";
inline constexpr char kHideWidgetHistogramName[] = "Brave.VPN.HideWidget";
inline constexpr char kConnectedDurationHistogramName[] =
    "Brave.VPN.ConnectedDuration";

// Records Brave VPN P3A metrics on the browser side: feature usage (new and
// returning users, days used in the month, last usage time), NTP widget usage
// and, on desktop, the share of weekly browser usage time spent with the VPN
// connected. On desktop it also replays metrics that the VPN agent recorded out
// of process.
//
// Owned by BraveVpnServiceImpl. Starts as not purchased and disconnected; the
// owner pushes every change through OnPurchasedStateChanged() and
// OnConnectionStateChanged().
class MetricsReporter {
 public:
  MetricsReporter(PrefService* local_prefs,
                  PrefService* profile_prefs,
                  base::WeakPtr<misc_metrics::UptimeMonitor> uptime_monitor);
  ~MetricsReporter();

  MetricsReporter(const MetricsReporter&) = delete;
  MetricsReporter& operator=(const MetricsReporter&) = delete;

  // Push notification from the owner for changes in purchased state. Calls that
  // repeat the current value are no-ops.
  void OnPurchasedStateChanged(bool is_purchased);

  // Records all feature usage metrics and restarts the 24-hour report timer.
  // |new_usage| is true if a new VPN connection has just been established.
  void RecordAllMetrics(bool new_usage);

  // Records the NTP widget usage metric. |new_usage| is true if the user has
  // just used the widget.
  void RecordWidgetUsage(bool new_usage);

#if BUILDFLAG(IS_ANDROID)
  // Records feature usage for a VPN session that ran while the browser was in
  // the background. Times are milliseconds since the Unix epoch. If either time
  // is negative, or the session ends before it starts, only refreshes the
  // existing metrics.
  void RecordAndroidBackgroundP3A(int64_t session_start_time_ms,
                                  int64_t session_end_time_ms);
#else   // BUILDFLAG(IS_ANDROID)
  // Push notification from the owner for changes in connection state. Calls
  // that repeat the current value are no-ops.
  void OnConnectionStateChanged(bool is_connected);

  // Replays and submits all metrics that the VPN agent has recorded to
  // |pma_file| so far.
  void ReplayAgentMetrics(const base::FilePath& pma_file);
#endif  // BUILDFLAG(IS_ANDROID)

 private:
  void HandleShowWidgetChange();

#if !BUILDFLAG(IS_ANDROID)
  // Runs the connected-time sampling timer while the user is purchased and
  // connected, and stops it otherwise.
  void UpdateConnectedSamplingTimer();
  // Sampling timer callback: accumulates connected time, then reports.
  void SampleConnectedInterval();
  // Adds the time connected since the last sample, if the browser is in use, to
  // |unrecorded_connected_time_|, and moves its whole minutes into
  // |connected_minutes_storage_|.
  void AccumulateConnectedTime();
  // Records the weekly share of browser usage time with the VPN connected.
  void RecordConnectedDuration();
#endif  // !BUILDFLAG(IS_ANDROID)

  SEQUENCE_CHECKER(sequence_checker_);

  const raw_ref<PrefService> local_prefs_;
  const raw_ref<PrefService> profile_prefs_;
  base::WeakPtr<misc_metrics::UptimeMonitor> uptime_monitor_;
  PrefChangeRegistrar pref_change_registrar_;
  bool is_purchased_ = false;
  WeeklyStorage widget_usage_storage_;
  base::WallClockTimer metrics_report_timer_;
#if !BUILDFLAG(IS_ANDROID)
  bool is_connected_ = false;
  WeeklyStorage connected_minutes_storage_;
  base::RepeatingTimer connected_sampling_timer_;
  base::TimeTicks last_connected_sample_time_;
  base::TimeDelta unrecorded_connected_time_;
#endif  // !BUILDFLAG(IS_ANDROID)
};

}  // namespace brave_vpn::v2

#endif  // BRAVE_COMPONENTS_BRAVE_VPN_BROWSER_V2_METRICS_REPORTER_H_
