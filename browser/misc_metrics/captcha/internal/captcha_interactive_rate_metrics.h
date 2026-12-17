/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_MISC_METRICS_CAPTCHA_INTERNAL_CAPTCHA_INTERACTIVE_RATE_METRICS_H_
#define BRAVE_BROWSER_MISC_METRICS_CAPTCHA_INTERNAL_CAPTCHA_INTERACTIVE_RATE_METRICS_H_

#include "base/memory/raw_ptr.h"
#include "base/scoped_observation.h"
#include "base/timer/wall_clock_timer.h"
#include "brave/browser/misc_metrics/captcha/internal/captcha_observer.h"

class GURL;
class PrefRegistrySimple;
class PrefService;

namespace content {
class WebContents;
}  // namespace content

namespace misc_metrics {

class CaptchaDetectionService;
struct CaptchaInteractiveRateMetricDetails;

// Keep the histogram name consistent with metric_names.h

// Captcha rate related metrics against page loads for a configuration.
// Baseline configuration: profile “regular”, vpn “off”, fingerprinting “block”,
// and trackers “block”.
inline constexpr char kCaptchaInteractiveRateBaselineHistogramName[] =
    "Brave.Captcha.InteractiveRate.Baseline";

// Records weekly interactive-captcha rates (user-activated / page loads) for
// supported browsing configurations. Subscribes to CaptchaDetectionService for
// captcha and page-load events.
class CaptchaInteractiveRateMetrics : public CaptchaObserver {
 public:
  // Schedules the first P3A report. Does not emit on a first-ever registration.
  CaptchaInteractiveRateMetrics(PrefService* local_state,
                                CaptchaDetectionService* detection_service);
  ~CaptchaInteractiveRateMetrics() override;

  CaptchaInteractiveRateMetrics(const CaptchaInteractiveRateMetrics&) = delete;
  CaptchaInteractiveRateMetrics& operator=(
      const CaptchaInteractiveRateMetrics&) = delete;

  static void RegisterPrefs(PrefRegistrySimple* registry);

  // CaptchaObserver:
  void OnCaptchaDetected(content::WebContents* web_contents,
                         const GURL& url,
                         bool is_user_activated) override;
  void OnPrimaryPageLoad(content::WebContents* web_contents) override;

 private:
  friend class CaptchaInteractiveRateMetricsTest;

  // Returns true when |web_contents| matches the baseline browsing context.
  bool IsBaselineConfiguration(content::WebContents* web_contents) const;

  // Increments page_loads and/or user_activated counts for |config_key|.
  void MaybeRecordForConfig(const char* config_key,
                            bool increment_page_load,
                            bool increment_user_activated);

  void MaybeReport();
  void MaybeReportConfig(const CaptchaInteractiveRateMetricDetails& details);

  base::WallClockTimer report_timer_;
  raw_ptr<PrefService> local_state_;
  base::ScopedObservation<CaptchaDetectionService, CaptchaObserver>
      detection_observation_{this};
};

}  // namespace misc_metrics

#endif  // BRAVE_BROWSER_MISC_METRICS_CAPTCHA_INTERNAL_CAPTCHA_INTERACTIVE_RATE_METRICS_H_
