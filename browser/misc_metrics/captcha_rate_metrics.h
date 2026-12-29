/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_MISC_METRICS_CAPTCHA_RATE_METRICS_H_
#define BRAVE_BROWSER_MISC_METRICS_CAPTCHA_RATE_METRICS_H_

#include <optional>
#include <string_view>

#include "base/memory/raw_ptr.h"
#include "base/timer/wall_clock_timer.h"

class BraveShieldsSettingsServiceFactory;
class GURL;
class PrefRegistrySimple;
class PrefService;
class Profile;

namespace misc_metrics {

// Captcha rate related metrics against page loads for a configuration.
// Baseline configuration: profile "regular", vpn "off", Shields up,
// fingerprinting standard, and ads & trackers standard for the loaded page.
// TODO(https://github.com/brave/brave-browser/issues/62891): Add new configs.
enum class CaptchaInteractiveRateConfig {
  kBaseline,
};

// Keep this histogram name consistent with metric_names.h
inline constexpr char kCaptchaInteractiveRateBaselineHistogramName[] =
    "Brave.Captcha.InteractiveRate.Baseline";

inline constexpr char kCaptchaInteractiveRateBaselineDictKey[] = "baseline";
inline constexpr char kCaptchaInteractiveRateDictValuePageLoadKey[] =
    "page_loads";
inline constexpr char kCaptchaInteractiveRateDictValueUserActivatedKey[] =
    "user_activated";

// Records weekly interactive-captcha rates for matching browsing
// configurations. Owned by CaptchaMetrics, which forwards page-load and
// user-activation events.
class CaptchaRateMetrics {
 public:
  // Schedules the first P3A report. Does not emit on a first-ever registration.
  // |shields_settings_factory| may be null in tests.
  CaptchaRateMetrics(
      PrefService* local_state,
      BraveShieldsSettingsServiceFactory* shields_settings_factory);
  ~CaptchaRateMetrics();

  CaptchaRateMetrics(const CaptchaRateMetrics&) = delete;
  CaptchaRateMetrics& operator=(const CaptchaRateMetrics&) = delete;

  // Registers the interactive-rate prefs that store counts and the last report
  // time.
  static void RegisterPrefs(PrefRegistrySimple* registry);

  // Records a page load toward the interactive-rate counts for the
  // configuration |profile| currently matches on |url|. Does nothing if
  // |profile| matches no configuration.
  void RecordPageLoad(Profile* profile, const GURL& url);

  // Records a user-activated captcha toward the interactive-rate counts for
  // the configuration |profile| currently matches on |url|. Does nothing if
  // |profile| matches no configuration.
  void RecordUserActivatedCaptcha(Profile* profile, const GURL& url);

 private:
  friend class CaptchaInteractiveRateMetricsTest;

  // Returns the interactive-rate configuration |profile| currently matches on
  // |url|, or nullopt if none match. Reads profile, per-site Shields enabled
  // state and modes, and VPN state once, then checks that snapshot against
  // the supported configs.
  std::optional<CaptchaInteractiveRateConfig> GetInteractiveRateConfig(
      Profile* profile,
      const GURL& url) const;

  // Increments |count_key| in the interactive-rate dict for the configuration
  // |profile| currently matches on |url|. Does nothing if |profile| matches
  // no configuration.
  void MaybeIncrementCount(Profile* profile,
                           const GURL& url,
                           std::string_view count_key);

  // Reports interactive-rate histograms for the last 7-day window and
  // schedules the next report. Does not emit on a first-ever registration.
  void MaybeReport();

  // The timer to help schedule the next reporting. Declared first, so it is
  // destroyed last. Unretained MaybeReport callbacks stay safe because
  // ~WallClockTimer cancels them while |this| is still alive.
  base::WallClockTimer report_timer_;
  raw_ptr<PrefService> local_state_;
  raw_ptr<BraveShieldsSettingsServiceFactory> shields_settings_factory_;
};

}  // namespace misc_metrics

#endif  // BRAVE_BROWSER_MISC_METRICS_CAPTCHA_RATE_METRICS_H_
