/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/misc_metrics/captcha/internal/captcha_interactive_rate_metrics.h"

#include <array>

#include "base/check.h"
#include "base/time/time.h"
#include "base/values.h"
#include "brave/browser/brave_stats/brave_stats_updater_params.h"
#include "brave/browser/misc_metrics/captcha/internal/captcha_detection_service.h"
#include "brave/browser/misc_metrics/captcha/internal/captcha_metrics.h"
#include "brave/components/brave_shields/core/browser/brave_shields_utils.h"
#include "brave/components/brave_shields/core/common/brave_shields_settings_values.h"
#include "brave/components/brave_vpn/common/buildflags/buildflags.h"
#include "brave/components/misc_metrics/pref_names.h"
#include "brave/components/p3a_utils/bucket.h"
#include "brave/components/p3a_utils/custom_attributes.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "content/public/browser/browser_thread.h"
#include "content/public/browser/web_contents.h"
#include "url/gurl.h"

#if BUILDFLAG(ENABLE_BRAVE_VPN)
#include "brave/browser/brave_vpn/brave_vpn_service_factory.h"
#include "brave/components/brave_vpn/browser/brave_vpn_service.h"
#endif

namespace misc_metrics {

struct CaptchaInteractiveRateMetricDetails {
  const char* histogram_name;
  // Root key under kCaptchaRatesDictPref for this browsing-context config.
  const char* config_dict_root_key;
};

namespace {

// kCaptchaRatesDictPref "brave.misc_metrics.captcha_rates":
//  "captcha_rates" : {
//      "baseline" : {
//          "page_loads" : page_count,
//          "user_activated": user_activated_count
//      },
//  }
inline constexpr char kCaptchaInteractiveRateBaselineDictKey[] = "baseline";
inline constexpr char kCaptchaInteractiveRateDictValuePageLoadKey[] =
    "page_loads";
inline constexpr char kCaptchaInteractiveRateDictValueUserActivatedKey[] =
    "user_activated";

constexpr base::TimeDelta kReportInterval = base::Days(7);

// Values are percentages: 0, 1, 2, 3-5, 6-10, 11-25, 26-50, 50+
constexpr int kCaptchaRateBuckets[] = {0, 1, 2, 5, 10, 25, 50};

constexpr auto kCaptchaConfigsToReport =
    std::to_array<CaptchaInteractiveRateMetricDetails>(
        {{kCaptchaInteractiveRateBaselineHistogramName,
          kCaptchaInteractiveRateBaselineDictKey}});

bool IsVpnConnected(Profile* profile) {
#if BUILDFLAG(ENABLE_BRAVE_VPN)
  auto* vpn_service = brave_vpn::BraveVpnServiceFactory::GetForProfile(profile);
  return vpn_service && vpn_service->IsConnected();
#else
  return false;
#endif
}

}  // namespace

CaptchaInteractiveRateMetrics::CaptchaInteractiveRateMetrics(
    PrefService* local_state,
    CaptchaDetectionService* detection_service)
    : local_state_(local_state) {
  CHECK(detection_service);
  detection_observation_.Observe(detection_service);
  MaybeReport();
}

CaptchaInteractiveRateMetrics::~CaptchaInteractiveRateMetrics() = default;

// static
void CaptchaInteractiveRateMetrics::RegisterPrefs(
    PrefRegistrySimple* registry) {
  registry->RegisterDictionaryPref(kCaptchaRatesDictPref, {});
  registry->RegisterTimePref(kCaptchaRatesLastRecordTime, {});
}

void CaptchaInteractiveRateMetrics::OnCaptchaDetected(
    content::WebContents* web_contents,
    const GURL& url,
    bool is_user_activated) {
  if (!is_user_activated || !IsBaselineConfiguration(web_contents)) {
    return;
  }
  MaybeRecordForConfig(kCaptchaInteractiveRateBaselineDictKey,
                       /*increment_page_load=*/false,
                       /*increment_user_activated=*/true);
}

void CaptchaInteractiveRateMetrics::OnPrimaryPageLoad(
    content::WebContents* web_contents) {
  if (!IsBaselineConfiguration(web_contents)) {
    return;
  }
  MaybeRecordForConfig(kCaptchaInteractiveRateBaselineDictKey,
                       /*increment_page_load=*/true,
                       /*increment_user_activated=*/false);
}

bool CaptchaInteractiveRateMetrics::IsBaselineConfiguration(
    content::WebContents* web_contents) const {
  if (!web_contents) {
    return false;
  }

  Profile* profile =
      Profile::FromBrowserContext(web_contents->GetBrowserContext());
  if (!profile || !profile->IsRegularProfile()) {
    return false;
  }

  if (IsVpnConnected(profile)) {
    return false;
  }

  const GURL main_frame_url = web_contents->GetLastCommittedURL();
  if (!main_frame_url.SchemeIsHTTPOrHTTPS()) {
    return false;
  }

  HostContentSettingsMap* map =
      HostContentSettingsMapFactory::GetForProfile(profile);
  if (!map || !brave_shields::IsBraveShieldsEnabled(map, main_frame_url)) {
    return false;
  }

  // Baseline: trackers/ads default, fingerprinting default.
  if (brave_shields::GetAdControlType(map, main_frame_url) !=
      brave_shields::ControlType::DEFAULT) {
    return false;
  }
  if (brave_shields::GetFingerprintingControlType(map, main_frame_url) !=
      brave_shields::ControlType::DEFAULT) {
    return false;
  }

  return true;
}

void CaptchaInteractiveRateMetrics::MaybeRecordForConfig(
    const char* config_key,
    bool increment_page_load,
    bool increment_user_activated) {
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);
  CHECK(increment_page_load || increment_user_activated);

  ScopedDictPrefUpdate update(local_state_, kCaptchaRatesDictPref);
  base::DictValue* config = update->EnsureDict(config_key);

  if (increment_page_load) {
    config->Set(kCaptchaInteractiveRateDictValuePageLoadKey,
                config->FindInt(kCaptchaInteractiveRateDictValuePageLoadKey)
                        .value_or(0) +
                    1);
  }
  if (increment_user_activated) {
    config->Set(
        kCaptchaInteractiveRateDictValueUserActivatedKey,
        config->FindInt(kCaptchaInteractiveRateDictValueUserActivatedKey)
                .value_or(0) +
            1);
  }
}

void CaptchaInteractiveRateMetrics::MaybeReport() {
  base::Time now = base::Time::Now();
  base::Time last_recorded_time =
      local_state_->GetTime(kCaptchaRatesLastRecordTime);

  if (!last_recorded_time.is_null() &&
      now - last_recorded_time < kReportInterval) {
    report_timer_.Start(FROM_HERE, last_recorded_time + kReportInterval, this,
                        &CaptchaInteractiveRateMetrics::MaybeReport);
    return;
  }

  // Skip emitting on first-ever registration; counts would not reflect a full
  // window.
  if (!last_recorded_time.is_null()) {
    for (const auto& config : kCaptchaConfigsToReport) {
      MaybeReportConfig(config);
    }
    local_state_->ClearPref(kCaptchaRatesDictPref);
  }

  local_state_->SetTime(kCaptchaRatesLastRecordTime, now);
  report_timer_.Start(FROM_HERE, now + kReportInterval, this,
                      &CaptchaInteractiveRateMetrics::MaybeReport);
}

void CaptchaInteractiveRateMetrics::MaybeReportConfig(
    const CaptchaInteractiveRateMetricDetails& details) {
  const base::DictValue& rates = local_state_->GetDict(kCaptchaRatesDictPref);
  const base::DictValue* config = rates.FindDict(details.config_dict_root_key);
  if (!config) {
    return;
  }

  const int page_loads =
      config->FindInt(kCaptchaInteractiveRateDictValuePageLoadKey).value_or(0);
  if (page_loads <= 0) {
    return;
  }

  const int user_activated =
      config->FindInt(kCaptchaInteractiveRateDictValueUserActivatedKey)
          .value_or(0);

  p3a_utils::SetCustomAttribute(
      kCaptchaCustomAttributeBotName,
      brave_stats::IsHeadlessOrAutomationMode() ? "true" : "false");
  p3a_utils::RecordPercentageHistogram(
      details.histogram_name, kCaptchaRateBuckets, user_activated, page_loads);
}

}  // namespace misc_metrics
