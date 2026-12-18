/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/misc_metrics/captcha_rate_metrics.h"

#include <array>
#include <optional>

#include "base/check.h"
#include "base/functional/bind.h"
#include "base/notreached.h"
#include "base/time/time.h"
#include "base/values.h"
#include "brave/browser/brave_shields/brave_shields_settings_service_factory.h"
#include "brave/browser/brave_stats/brave_stats_updater_params.h"
#include "brave/browser/misc_metrics/captcha_metrics.h"
#include "brave/browser/misc_metrics/captcha_metrics_report.h"
#include "brave/components/brave_shields/core/browser/brave_shields_settings_service.h"
#include "brave/components/brave_shields/core/common/shields_settings.mojom.h"
#include "brave/components/brave_vpn/common/buildflags/buildflags.h"
#include "brave/components/misc_metrics/pref_names.h"
#include "brave/components/p3a_utils/bucket.h"
#include "brave/components/p3a_utils/custom_attributes.h"
#include "build/build_config.h"
#include "chrome/browser/profiles/profile.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "content/public/browser/browser_thread.h"
#include "url/gurl.h"

#if BUILDFLAG(ENABLE_BRAVE_VPN)
#include "brave/browser/brave_vpn/brave_vpn_service_factory.h"
#include "brave/components/brave_vpn/browser/brave_vpn_service.h"
#endif  // BUILDFLAG(ENABLE_BRAVE_VPN)

namespace misc_metrics {

namespace {

// kMiscMetricsCaptchaRatesDictionaryPref "brave.misc_metrics.captcha_rates" is
// the root dictionary that we write to the local state whose values contains
// another dictionary where the "key" corresponds to the browsing configuration
// we support collecting metrics on, and the value corresponds to the various
// counts we are interested to record.
//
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

// Snapshot of the browsing settings that interactive-rate configs match on.
struct ProfileStateForCaptchaRate {
  bool is_regular_profile = false;
  bool is_vpn_connected = false;
  bool is_shields_enabled = false;
  brave_shields::mojom::FingerprintMode fingerprint_mode =
      brave_shields::mojom::FingerprintMode::STANDARD_MODE;
  brave_shields::mojom::AdBlockMode ad_block_mode =
      brave_shields::mojom::AdBlockMode::STANDARD;

  bool operator==(const ProfileStateForCaptchaRate&) const = default;
};

// Required profile state for one interactive-rate config.
struct CaptchaInteractiveRateConfigDetails {
  CaptchaInteractiveRateConfig config;
  ProfileStateForCaptchaRate profile_state;
};

constexpr auto kCaptchaConfigsToReport =
    std::to_array<CaptchaInteractiveRateConfigDetails>({
        {
            CaptchaInteractiveRateConfig::kBaseline,
            {
                /*is_regular_profile=*/true,
                /*is_vpn_connected=*/false,
                /*is_shields_enabled=*/true,
                brave_shields::mojom::FingerprintMode::STANDARD_MODE,
                brave_shields::mojom::AdBlockMode::STANDARD,
            },
        },
    });

bool MatchesInteractiveRateConfig(
    const ProfileStateForCaptchaRate& state,
    const CaptchaInteractiveRateConfigDetails& details) {
  return state == details.profile_state;
}

const char* CaptchaInteractiveRateDictKey(CaptchaInteractiveRateConfig config) {
  switch (config) {
    case CaptchaInteractiveRateConfig::kBaseline:
      return kCaptchaInteractiveRateBaselineDictKey;
  }
  NOTREACHED();
}

const char* CaptchaInteractiveRateHistogramName(
    CaptchaInteractiveRateConfig config) {
  switch (config) {
    case CaptchaInteractiveRateConfig::kBaseline:
      return kCaptchaInteractiveRateBaselineHistogramName;
  }
  NOTREACHED();
}

}  // namespace

CaptchaRateMetrics::CaptchaRateMetrics(
    PrefService* local_state,
    BraveShieldsSettingsServiceFactory* shields_settings_factory
#if BUILDFLAG(ENABLE_BRAVE_VPN)
    ,
    brave_vpn::BraveVpnServiceFactory* vpn_service_factory
#endif  // BUILDFLAG(ENABLE_BRAVE_VPN)
    )
    : local_state_(local_state),
      shields_settings_factory_(shields_settings_factory)
#if BUILDFLAG(ENABLE_BRAVE_VPN)
      ,
      vpn_service_factory_(vpn_service_factory)
#endif  // BUILDFLAG(ENABLE_BRAVE_VPN)
{
  MaybeReport();
}

CaptchaRateMetrics::~CaptchaRateMetrics() = default;

// static
void CaptchaRateMetrics::RegisterPrefs(PrefRegistrySimple* registry) {
  registry->RegisterDictionaryPref(kMiscMetricsCaptchaRatesDictionaryPref, {});
  registry->RegisterTimePref(kMiscMetricsCaptchaRatesLastRecordTime, {});
}

void CaptchaRateMetrics::RecordPageLoad(Profile* profile, const GURL& url) {
  MaybeIncrementCount(profile, url,
                      kCaptchaInteractiveRateDictValuePageLoadKey);
}

void CaptchaRateMetrics::RecordUserActivatedCaptcha(Profile* profile,
                                                    const GURL& url) {
  MaybeIncrementCount(profile, url,
                      kCaptchaInteractiveRateDictValueUserActivatedKey);
}

std::optional<CaptchaInteractiveRateConfig>
CaptchaRateMetrics::GetInteractiveRateConfig(Profile* profile,
                                             const GURL& url) const {
  if (!profile || !url.SchemeIsHTTPOrHTTPS() || !shields_settings_factory_) {
    return std::nullopt;
  }

  brave_shields::BraveShieldsSettingsService* shields_settings =
      shields_settings_factory_->GetForProfile(profile);
  if (!shields_settings) {
    return std::nullopt;
  }

  ProfileStateForCaptchaRate state;
  state.is_regular_profile = profile->IsRegularProfile();
  state.is_shields_enabled = shields_settings->IsBraveShieldsEnabled(url);
  state.fingerprint_mode = shields_settings->GetFingerprintMode(url);
  state.ad_block_mode = shields_settings->GetAdBlockMode(url);

  // Android does not expose connection state on BraveVpnService.
#if BUILDFLAG(ENABLE_BRAVE_VPN) && !BUILDFLAG(IS_ANDROID)
  if (vpn_service_factory_) {
    brave_vpn::BraveVpnService* vpn_service =
        vpn_service_factory_->GetForProfile(profile);
    state.is_vpn_connected = vpn_service && vpn_service->IsConnected();
  }
#endif  // BUILDFLAG(ENABLE_BRAVE_VPN) && !BUILDFLAG(IS_ANDROID)

  for (const auto& details : kCaptchaConfigsToReport) {
    if (MatchesInteractiveRateConfig(state, details)) {
      return details.config;
    }
  }
  return std::nullopt;
}

void CaptchaRateMetrics::MaybeIncrementCount(Profile* profile,
                                             const GURL& url,
                                             const char* count_key) {
  std::optional<CaptchaInteractiveRateConfig> config =
      GetInteractiveRateConfig(profile, url);
  if (!config) {
    return;
  }

  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);

  ScopedDictPrefUpdate update(local_state_,
                              kMiscMetricsCaptchaRatesDictionaryPref);
  base::DictValue* counts =
      update->EnsureDict(CaptchaInteractiveRateDictKey(*config));
  counts->Set(count_key, counts->FindInt(count_key).value_or(0) + 1);
}

void CaptchaRateMetrics::MaybeReport() {
  MaybeReportAndReschedule(
      local_state_, kMiscMetricsCaptchaRatesLastRecordTime, kReportInterval,
      report_timer_,
      base::BindRepeating(&CaptchaRateMetrics::MaybeReport,
                          base::Unretained(this)),
      kMiscMetricsCaptchaRatesDictionaryPref, [this]() {
        const base::DictValue& rates =
            local_state_->GetDict(kMiscMetricsCaptchaRatesDictionaryPref);
        for (const auto& details : kCaptchaConfigsToReport) {
          const base::DictValue* counts =
              rates.FindDict(CaptchaInteractiveRateDictKey(details.config));
          if (!counts) {
            continue;
          }

          const int page_loads =
              counts->FindInt(kCaptchaInteractiveRateDictValuePageLoadKey)
                  .value_or(0);
          if (page_loads <= 0) {
            continue;
          }

          const int user_activated =
              counts->FindInt(kCaptchaInteractiveRateDictValueUserActivatedKey)
                  .value_or(0);

          p3a_utils::SetCustomAttribute(
              kCaptchaCustomAttributeBotName,
              brave_stats::IsHeadlessOrAutomationMode() ? "true" : "false");
          p3a_utils::RecordPercentageHistogram(
              CaptchaInteractiveRateHistogramName(details.config),
              kCaptchaRateBuckets, user_activated, page_loads);
        }
      });
}

}  // namespace misc_metrics
