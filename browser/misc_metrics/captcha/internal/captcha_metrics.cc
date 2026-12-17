/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/misc_metrics/captcha/internal/captcha_metrics.h"

#include <array>
#include <optional>
#include <string_view>

#include "base/check.h"
#include "base/notreached.h"
#include "base/time/time.h"
#include "base/values.h"
#include "brave/browser/brave_stats/brave_stats_updater_params.h"
#include "brave/browser/misc_metrics/captcha/internal/captcha_detection_service.h"
#include "brave/components/misc_metrics/pref_names.h"
#include "brave/components/p3a_utils/bucket.h"
#include "brave/components/p3a_utils/custom_attributes.h"
#include "chrome/browser/page_load_metrics/observers/captcha_provider_manager.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "content/public/browser/browser_thread.h"
#include "url/gurl.h"

namespace misc_metrics {

// This holds the various histogram names we will upload to p3a, and, the key of
// the provider dictionary we write to local state which contains the count.
struct CaptchaProviderMetricDetails {
  // This corresponds to the histogram names outlined in captcha_metrics.h.
  // New histograms must be added here.
  const char* total_histogram_name;
  const char* user_activated_histogram_name;

  // This corresponds to the root key for captcha providers which will hold the
  // dictionary with corresponding counts. See kCaptchaDictValueTotalKey and
  // kCaptchaDictValueUserActivatedKey.
  const char* provider_dict_root_key;
};

namespace {
// kMiscMetricsCaptchaDictionaryPref "brave.misc_metrics.captcha_dict" is the
// root dictionary that we write to the local state whose values contains
// another dictionary where the "key" corresponds to the captcha provider we
// support collecting metrics on, and the value corresponds to the various
// counts we are interested to record.
//
//  "captcha_dict" : {
//      "all" : {"total" : total_count, "user_activated":
//      user_activated_count},
//      "google" : {"total" : total_count, "user_activated":
//      user_activated_count},
//      "cloudflare" : {"total" : total_count, "user_activated":
//      user_activated_count},
//      "hcaptcha" : {"total" : total_count, "user_activated":
//      user_activated_count}
// }
inline constexpr char kCaptchaAllProvidersDictKey[] = "all";
inline constexpr char kCaptchaGoogleDictKey[] = "google";
inline constexpr char kCaptchaCloudflareDictKey[] = "cloudflare";
inline constexpr char kCaptchaHcaptchaDictKey[] = "hcaptcha";
// These keys corresponds to the keys of the inner dictionary corresponding to a
// provider.
inline constexpr char kCaptchaDictValueTotalKey[] = "total";
inline constexpr char kCaptchaDictValueUserActivatedKey[] = "user_activated";

constexpr char kCloudflareJavascriptDetectionPath[] =
    "/cdn-cgi/challenge-platform/";

constexpr base::TimeDelta kReportInterval = base::Days(1);

// 0, 1, 2, 3-5, 6-10, 11+
constexpr int kCaptchaCountBuckets[] = {0, 1, 2, 5, 10};

constexpr auto kCaptchaProvidersToReport =
    std::to_array<CaptchaProviderMetricDetails>({
        {
            kCaptchaTotalCountHistogramName,
            kCaptchaTotalCountUserActivatedHistogramName,
            kCaptchaAllProvidersDictKey,
        },
        {
            kCaptchaGoogleCountHistogramName,
            kCaptchaGoogleCountUserActivatedHistogramName,
            kCaptchaGoogleDictKey,
        },
        {
            kCaptchaCloudflareCountHistogramName,
            kCaptchaCloudflareCountUserActivatedHistogramName,
            kCaptchaCloudflareDictKey,
        },
        {
            kCaptchaHCaptchaCountHistogramName,
            kCaptchaHCaptchaCountUserActivatedHistogramName,
            kCaptchaHcaptchaDictKey,
        },
    });

}  // namespace

CaptchaMetrics::CaptchaMetrics(PrefService* local_state,
                               CaptchaDetectionService* detection_service)
    : local_state_(local_state) {
  CHECK(detection_service);
  detection_observation_.Observe(detection_service);
  MaybeReport();
}

CaptchaMetrics::~CaptchaMetrics() = default;

// static
void CaptchaMetrics::RegisterPrefs(PrefRegistrySimple* registry) {
  registry->RegisterDictionaryPref(kMiscMetricsCaptchaDictionaryPref, {});
  registry->RegisterTimePref(kMiscMetricsCaptchaLastRecordTime, {});
}

void CaptchaMetrics::OnCaptchaDetected(content::WebContents* web_contents,
                                       const GURL& url,
                                       bool is_user_activated) {
  MaybeRecordCaptchaForUrl(url, is_user_activated);
}

void CaptchaMetrics::MaybeRecordCaptchaForUrl(const GURL& url,
                                              bool is_user_activated) {
  // ScopedDictPrefUpdate needs to be run on UI thread.
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);

  std::optional<page_load_metrics::CaptchaProvider> captcha_provider =
      page_load_metrics::CaptchaProviderManager::GetInstance()
          ->GetCaptchaProviderForUrl(url);

  // Provider patterns only match challenges.cloudflare.com frame URLs.
  // Javascript detections are same-origin scripts under this path.
  if (!captcha_provider.has_value()) {
    if (!url.path().contains(kCloudflareJavascriptDetectionPath)) {
      return;
    }
    captcha_provider = page_load_metrics::CaptchaProvider::kCloudflareTurnstile;
  }

  ScopedDictPrefUpdate update(local_state_, kMiscMetricsCaptchaDictionaryPref);
  auto increment = [&update, is_user_activated](std::string_view provider_key) {
    base::DictValue* provider = update->EnsureDict(provider_key);
    const char* count_key = is_user_activated
                                ? kCaptchaDictValueUserActivatedKey
                                : kCaptchaDictValueTotalKey;
    provider->Set(count_key, provider->FindInt(count_key).value_or(0) + 1);
  };

  increment(kCaptchaAllProvidersDictKey);

  switch (*captcha_provider) {
    case page_load_metrics::CaptchaProvider::kReCaptcha:
      increment(kCaptchaGoogleDictKey);
      return;
    case page_load_metrics::CaptchaProvider::kCloudflareTurnstile:
      increment(kCaptchaCloudflareDictKey);
      return;
    case page_load_metrics::CaptchaProvider::kHCaptcha:
      increment(kCaptchaHcaptchaDictKey);
      return;
    case page_load_metrics::CaptchaProvider::kUnknown:
      return;
  }

  NOTREACHED();
}

void CaptchaMetrics::MaybeReport() {
  base::Time now = base::Time::Now();
  base::Time last_recorded_time =
      local_state_->GetTime(kMiscMetricsCaptchaLastRecordTime);

  // We have already collected the metrics at the |last_recorded_time| but
  // if hit this condition, it means the browser process was destroyed
  // in between. So, we need to re-schedule the timer again to capture the
  // reports.
  if (!last_recorded_time.is_null() &&
      now - last_recorded_time < kReportInterval) {
    report_timer_.Start(FROM_HERE, last_recorded_time + kReportInterval, this,
                        &CaptchaMetrics::MaybeReport);
    return;
  }

  // In the first ever recorded run, last_recorded_time is null and so are the
  // various captcha storages. So, we can skip emitting as it doesn't reflect
  // no captchas were seen.
  if (!last_recorded_time.is_null()) {
    for (const auto& provider : kCaptchaProvidersToReport) {
      MaybeReportProvider(provider);
    }

    // Re-initialize the dict.
    local_state_->ClearPref(kMiscMetricsCaptchaDictionaryPref);
  }

  // Update the last recorded time to now, and start the timer.
  local_state_->SetTime(kMiscMetricsCaptchaLastRecordTime, now);
  report_timer_.Start(FROM_HERE, now + kReportInterval, this,
                      &CaptchaMetrics::MaybeReport);
}

void CaptchaMetrics::MaybeReportProvider(
    const CaptchaProviderMetricDetails& provider_details) {
  const base::DictValue& counts =
      local_state_->GetDict(kMiscMetricsCaptchaDictionaryPref);

  const base::DictValue* provider =
      counts.FindDict(provider_details.provider_dict_root_key);
  if (!provider) {
    return;
  }

  const int total = provider->FindInt(kCaptchaDictValueTotalKey).value_or(0);
  p3a_utils::SetCustomAttribute(
      kCaptchaCustomAttributeBotName,
      brave_stats::IsHeadlessOrAutomationMode() ? "true" : "false");
  if (total > 0) {
    p3a_utils::RecordToHistogramBucket(provider_details.total_histogram_name,
                                       kCaptchaCountBuckets, total);
  }

  const int user_activated =
      provider->FindInt(kCaptchaDictValueUserActivatedKey).value_or(0);
  if (user_activated > 0) {
    p3a_utils::RecordToHistogramBucket(
        provider_details.user_activated_histogram_name, kCaptchaCountBuckets,
        user_activated);
  }
}

}  // namespace misc_metrics
