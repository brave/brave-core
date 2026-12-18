/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/misc_metrics/captcha_metrics_test_utils.h"

#include "base/notreached.h"
#include "base/values.h"
#include "brave/browser/brave_shields/brave_shields_settings_service_factory.h"
#include "brave/browser/misc_metrics/captcha_rate_metrics.h"
#include "brave/components/brave_shields/core/browser/brave_shields_settings_service.h"
#include "brave/components/brave_shields/core/common/shields_settings.mojom.h"
#include "brave/components/misc_metrics/pref_names.h"
#include "chrome/browser/profiles/profile.h"
#include "components/prefs/pref_service.h"

namespace misc_metrics {

namespace {

Profile* LoadBaselineConfiguration(Profile* profile, int configuration_bits) {
  Profile* active_profile = profile;
  if (configuration_bits & kCaptchaConfigIncognitoBit) {
    active_profile = profile->GetOffTheRecordProfile(
        Profile::OTRProfileID::PrimaryID(), /*create_if_needed=*/true);
  }

  brave_shields::BraveShieldsSettingsService* shields_settings =
      BraveShieldsSettingsServiceFactory::GetForProfile(active_profile);
  shields_settings->SetDefaultFingerprintMode(
      (configuration_bits & kCaptchaConfigFingerprintBit)
          ? brave_shields::mojom::FingerprintMode::ALLOW_MODE
          : brave_shields::mojom::FingerprintMode::STANDARD_MODE);
  shields_settings->SetDefaultAdBlockMode(
      (configuration_bits & kCaptchaConfigAdBlockBit)
          ? brave_shields::mojom::AdBlockMode::ALLOW
          : brave_shields::mojom::AdBlockMode::STANDARD);
  return active_profile;
}

const char* CaptchaInteractiveRateDictKey(CaptchaInteractiveRateConfig config) {
  switch (config) {
    case CaptchaInteractiveRateConfig::kBaseline:
      return kCaptchaInteractiveRateBaselineDictKey;
  }
  NOTREACHED();
}

}  // namespace

std::string CaptchaInteractiveRateTestConfigName(
    CaptchaInteractiveRateConfig config) {
  switch (config) {
    case CaptchaInteractiveRateConfig::kBaseline:
      return "Baseline";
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

Profile* LoadCaptchaInteractiveRateTestConfiguration(
    Profile* profile,
    CaptchaInteractiveRateConfig config,
    int configuration_bits) {
  switch (config) {
    case CaptchaInteractiveRateConfig::kBaseline:
      return LoadBaselineConfiguration(profile, configuration_bits);
  }
  NOTREACHED();
}

const base::DictValue* GetCaptchaInteractiveRateCounts(
    const PrefService& local_state,
    CaptchaInteractiveRateConfig config) {
  return local_state.GetDict(kMiscMetricsCaptchaRatesDictionaryPref)
      .FindDict(CaptchaInteractiveRateDictKey(config));
}

int GetCaptchaInteractiveRateCount(const PrefService& local_state,
                                   CaptchaInteractiveRateConfig config,
                                   std::string_view key) {
  const base::DictValue* counts =
      GetCaptchaInteractiveRateCounts(local_state, config);
  if (!counts) {
    return 0;
  }
  return counts->FindInt(key).value_or(0);
}

}  // namespace misc_metrics
