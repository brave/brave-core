/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_MISC_METRICS_DOH_METRICS_H_
#define BRAVE_BROWSER_MISC_METRICS_DOH_METRICS_H_

#include <cstdint>
#include <memory>

#include "base/gtest_prod_util.h"
#include "base/memory/weak_ptr.h"
#include "base/timer/timer.h"
#include "brave/components/time_period_storage/weekly_storage.h"
#include "components/prefs/pref_change_registrar.h"
#include "services/network/public/mojom/network_service.mojom.h"

class PrefRegistrySimple;
class PrefService;

namespace misc_metrics {

inline constexpr char kAutoSecureRequestsHistogramName[] =
    "Brave.DNS.AutoSecureRequests.2";
inline constexpr char kQuad9AutoSecureRequestsHistogramName[] =
    "Brave.DNS.AutoSecureRequests.Quad9.2";
inline constexpr char kWikimediaAutoSecureRequestsHistogramName[] =
    "Brave.DNS.AutoSecureRequests.Wikimedia.2";
inline constexpr char kCloudflareAutoSecureRequestsHistogramName[] =
    "Brave.DNS.AutoSecureRequests.Cloudflare.2";
inline constexpr char kSecureDnsSettingHistogramName[] =
    "Brave.DNS.SecureSetting";

// Manages DNS-over-HTTPS metrics. Queries the DNS query counts
// maintained by SecureDnsCounter in the network process on
// a fixed interval, and reports histograms accordingly.
// A weak ptr is used for the count retrieval callback,
// which is called via mojo.
class DohMetrics {
 public:
  explicit DohMetrics(PrefService* local_state);
  ~DohMetrics();

  DohMetrics(const DohMetrics&) = delete;
  DohMetrics& operator=(const DohMetrics&) = delete;

  static void RegisterPrefs(PrefRegistrySimple* registry);

 private:
  friend class DohMetricsTest;
  FRIEND_TEST_ALL_PREFIXES(DohMetricsTest, AutoSecureRequests);
  FRIEND_TEST_ALL_PREFIXES(DohMetricsTest,
                           CountsAreNotWrittenToLocalStateOnEveryReport);
  FRIEND_TEST_ALL_PREFIXES(DohMetricsTest,
                           PendingCountsAreFlushedOnDestruction);

  void HandleDnsOverHttpsMode();

  void StartAutoUpgradeInitTimer();
  void OnAutoUpgradeInitTimer();

  void StartAutoUpgradeReportTimer();
  void OnAutoUpgradeReportTimer();

  void StopListeningToDnsRequests();
  void OnDnsRequestCounts(network::mojom::DnsRequestCountsPtr counts);

  // Persists the counts buffered in memory to local state.
  void FlushPendingCounts();

  std::unique_ptr<WeeklyStorage> total_request_storage_;
  std::unique_ptr<WeeklyStorage> upgraded_request_storage_;

  // Counts received since the last flush. Kept in memory so that local state
  // is not rewritten on every report.
  uint64_t pending_total_count_ = 0;
  uint64_t pending_upgraded_count_ = 0;

  PrefChangeRegistrar pref_change_registrar_;
  raw_ptr<PrefService> local_state_;

  base::OneShotTimer init_timer_;
  base::RepeatingTimer report_interval_timer_;
  base::RepeatingTimer flush_timer_;

  base::WeakPtrFactory<DohMetrics> weak_ptr_factory_{this};
};

}  // namespace misc_metrics

#endif  // BRAVE_BROWSER_MISC_METRICS_DOH_METRICS_H_
