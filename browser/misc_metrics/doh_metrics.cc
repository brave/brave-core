/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/misc_metrics/doh_metrics.h"

#include <algorithm>
#include <string>
#include <vector>

#include "base/functional/callback_helpers.h"
#include "base/metrics/histogram_macros.h"
#include "brave/components/misc_metrics/pref_names.h"
#include "brave/components/p3a_utils/bucket.h"
#include "chrome/common/pref_names.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/network_service_instance.h"
#include "net/base/features.h"

namespace misc_metrics {

using net::DohFallbackEndpointType;
using net::features::kBraveFallbackDoHProvider;
using net::features::kBraveFallbackDoHProviderEndpoint;

namespace {

constexpr int kAutoSecureRequestsBuckets[] = {0, 5, 50, 90};

constexpr char kDohModeAutomatic[] = "automatic";
constexpr char kDohModeSecure[] = "secure";
constexpr base::TimeDelta kAutoSecureInitDelay = base::Seconds(6);
constexpr base::TimeDelta kAutoSecureReportInterval = base::Seconds(20);
// DNS request counts are accumulated in memory and persisted to local state
// only this often, to avoid rewriting the local state file on every report.
constexpr base::TimeDelta kAutoSecureFlushInterval = base::Minutes(10);

const char* GetAutoSecureRequestsHistogramName() {
  std::string histogram_name = kAutoSecureRequestsHistogramName;

  if (base::FeatureList::IsEnabled(net::features::kBraveFallbackDoHProvider)) {
    auto endpoint_type = kBraveFallbackDoHProviderEndpoint.Get();

    switch (endpoint_type) {
      case DohFallbackEndpointType::kQuad9:
        return kQuad9AutoSecureRequestsHistogramName;
      case DohFallbackEndpointType::kWikimedia:
        return kWikimediaAutoSecureRequestsHistogramName;
      case DohFallbackEndpointType::kCloudflare:
        return kCloudflareAutoSecureRequestsHistogramName;
      default:
        break;
    }
  }
  return kAutoSecureRequestsHistogramName;
}

std::vector<const char*> GetDisabledAutoSecureRequestsHistogramNames() {
  std::vector<const char*> disabled_names;
  const char* active_name = GetAutoSecureRequestsHistogramName();

  if (active_name != kAutoSecureRequestsHistogramName) {
    disabled_names.push_back(kAutoSecureRequestsHistogramName);
  }
  if (active_name != kQuad9AutoSecureRequestsHistogramName) {
    disabled_names.push_back(kQuad9AutoSecureRequestsHistogramName);
  }
  if (active_name != kWikimediaAutoSecureRequestsHistogramName) {
    disabled_names.push_back(kWikimediaAutoSecureRequestsHistogramName);
  }
  if (active_name != kCloudflareAutoSecureRequestsHistogramName) {
    disabled_names.push_back(kCloudflareAutoSecureRequestsHistogramName);
  }

  return disabled_names;
}

}  // namespace

DohMetrics::DohMetrics(PrefService* local_state) : local_state_(local_state) {
  int current_fallback_int = static_cast<int>(DohFallbackEndpointType::kNone);
  if (base::FeatureList::IsEnabled(net::features::kBraveFallbackDoHProvider)) {
    current_fallback_int =
        static_cast<int>(kBraveFallbackDoHProviderEndpoint.Get());
  }
  int last_fallback_int = local_state->GetInteger(kMiscMetricsLastDohFallback);
  if (current_fallback_int != last_fallback_int) {
    local_state->SetInteger(kMiscMetricsLastDohFallback, current_fallback_int);
    if (last_fallback_int != -1) {
      // New users, and users that upgraded to a client version
      // that introduced this pref should not clear the collected stats.
      // Only users that we're suddenly included in a DoH fallback study should
      // clear existing stats, so we can collect fresh stats.
      local_state->ClearPref(kMiscMetricsTotalDnsRequestStorage);
      local_state->ClearPref(kMiscMetricsUpgradedDnsRequestStorage);
    }
  }

  total_request_storage_ = std::make_unique<WeeklyStorage>(
      local_state, kMiscMetricsTotalDnsRequestStorage);
  upgraded_request_storage_ = std::make_unique<WeeklyStorage>(
      local_state, kMiscMetricsUpgradedDnsRequestStorage);

  pref_change_registrar_.Init(local_state_);
  pref_change_registrar_.Add(
      prefs::kDnsOverHttpsMode,
      base::BindRepeating(&DohMetrics::HandleDnsOverHttpsMode,
                          base::Unretained(this)));
  HandleDnsOverHttpsMode();

  for (const char* disabled_histogram_name :
       GetDisabledAutoSecureRequestsHistogramNames()) {
    base::UmaHistogramExactLinear(disabled_histogram_name, INT_MAX - 1, 5);
  }
}

DohMetrics::~DohMetrics() {
  FlushPendingCounts();
  pref_change_registrar_.Remove(prefs::kDnsOverHttpsMode);
}

void DohMetrics::RegisterPrefs(PrefRegistrySimple* registry) {
  registry->RegisterListPref(kMiscMetricsTotalDnsRequestStorage);
  registry->RegisterListPref(kMiscMetricsUpgradedDnsRequestStorage);
  registry->RegisterIntegerPref(kMiscMetricsLastDohFallback, -1);
}

void DohMetrics::HandleDnsOverHttpsMode() {
  std::string mode = local_state_->GetString(prefs::kDnsOverHttpsMode);
  int setting_answer = INT_MAX - 1;
  if (mode.empty() || mode == kDohModeAutomatic) {
    setting_answer = 1;
    StartAutoUpgradeInitTimer();
  } else if (mode == kDohModeSecure) {
    setting_answer = 2;
    StopListeningToDnsRequests();
  } else {
    StopListeningToDnsRequests();
  }
  UMA_HISTOGRAM_EXACT_LINEAR(kSecureDnsSettingHistogramName, setting_answer, 3);
}

void DohMetrics::OnDnsRequestCounts(
    network::mojom::DnsRequestCountsPtr counts) {
  std::string mode = local_state_->GetString(prefs::kDnsOverHttpsMode);
  if (!mode.empty() && mode != kDohModeAutomatic) {
    return;
  }
  // Buffer the counts in memory instead of writing them to local state on
  // every report. They are persisted by `FlushPendingCounts`.
  if (counts->upgraded_count > 0) {
    pending_upgraded_count_ += counts->upgraded_count;
  }
  if (counts->total_count > 0) {
    pending_total_count_ += counts->total_count;
  }

  std::string histogram_name = GetAutoSecureRequestsHistogramName();

  const uint64_t upgraded_sum =
      upgraded_request_storage_->GetWeeklySum() + pending_upgraded_count_;
  const uint64_t total_sum =
      total_request_storage_->GetWeeklySum() + pending_total_count_;
  double percentage = static_cast<double>(upgraded_sum) /
                      std::max(total_sum, uint64_t(1u)) * 100.0;
  int percentage_int = 0;
  if (percentage > 0.0) {
    percentage_int = static_cast<int>(percentage);
  }

  p3a_utils::RecordToHistogramBucket(
      histogram_name.c_str(), kAutoSecureRequestsBuckets, percentage_int);
}

void DohMetrics::StartAutoUpgradeInitTimer() {
  init_timer_.Start(FROM_HERE, kAutoSecureInitDelay, this,
                    &DohMetrics::OnAutoUpgradeInitTimer);
}

void DohMetrics::OnAutoUpgradeInitTimer() {
  // Call `GetCountsAndReset` to reset the internal counts, so we can
  // get fresh results. We delay the initial report so that we can give the
  // DNS resolver a chance to load the secure DNS information from the current
  // provider.
  content::GetNetworkService()->GetDnsRequestCountsAndReset(base::DoNothing());
  report_interval_timer_.Start(FROM_HERE, kAutoSecureReportInterval, this,
                               &DohMetrics::OnAutoUpgradeReportTimer);
  flush_timer_.Start(FROM_HERE, kAutoSecureFlushInterval, this,
                     &DohMetrics::FlushPendingCounts);
}

void DohMetrics::OnAutoUpgradeReportTimer() {
  content::GetNetworkService()->GetDnsRequestCountsAndReset(base::BindOnce(
      &DohMetrics::OnDnsRequestCounts, weak_ptr_factory_.GetWeakPtr()));
}

void DohMetrics::FlushPendingCounts() {
  if (pending_upgraded_count_ > 0) {
    upgraded_request_storage_->AddDelta(pending_upgraded_count_);
    pending_upgraded_count_ = 0;
  }
  if (pending_total_count_ > 0) {
    total_request_storage_->AddDelta(pending_total_count_);
    pending_total_count_ = 0;
  }
}

void DohMetrics::StopListeningToDnsRequests() {
  init_timer_.Stop();
  report_interval_timer_.Stop();
  flush_timer_.Stop();
  FlushPendingCounts();
  base::UmaHistogramExactLinear(GetAutoSecureRequestsHistogramName(),
                                INT_MAX - 1, 5);
}

}  // namespace misc_metrics
