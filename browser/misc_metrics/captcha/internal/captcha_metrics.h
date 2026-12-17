/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_MISC_METRICS_CAPTCHA_INTERNAL_CAPTCHA_METRICS_H_
#define BRAVE_BROWSER_MISC_METRICS_CAPTCHA_INTERNAL_CAPTCHA_METRICS_H_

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
struct CaptchaProviderMetricDetails;

// Keep the histogram name consistent with metric_names.h

// Total count related captcha metrics.
inline constexpr char kCaptchaTotalCountHistogramName[] =
    "Brave.CaptchaCount.Total";
inline constexpr char kCaptchaTotalCountUserActivatedHistogramName[] =
    "Brave.CaptchaCount.Total.UserActivated";

inline constexpr char kCaptchaGoogleCountHistogramName[] =
    "Brave.CaptchaCount.Google";
inline constexpr char kCaptchaGoogleCountUserActivatedHistogramName[] =
    "Brave.CaptchaCount.Google.UserActivated";

inline constexpr char kCaptchaCloudflareCountHistogramName[] =
    "Brave.CaptchaCount.Cloudflare";
inline constexpr char kCaptchaCloudflareCountUserActivatedHistogramName[] =
    "Brave.CaptchaCount.Cloudflare.UserActivated";

inline constexpr char kCaptchaHCaptchaCountHistogramName[] =
    "Brave.CaptchaCount.hCaptcha";
inline constexpr char kCaptchaHCaptchaCountUserActivatedHistogramName[] =
    "Brave.CaptchaCount.hCaptcha.UserActivated";

// Keep this attibute name consistent with metric_names.h
inline constexpr char kCaptchaCustomAttributeBotName[] = "likely_bot";

// Records captcha count histograms. Subscribes to CaptchaDetectionService for
// detection events.
class CaptchaMetrics : public CaptchaObserver {
 public:
  // Schedules the first P3A report. Does not emit on a first-ever registration.
  CaptchaMetrics(PrefService* local_state,
                 CaptchaDetectionService* detection_service);
  ~CaptchaMetrics() override;

  CaptchaMetrics(const CaptchaMetrics&) = delete;
  CaptchaMetrics& operator=(const CaptchaMetrics&) = delete;

  // Registers the captcha related prefs to store the histogram count.
  static void RegisterPrefs(PrefRegistrySimple* registry);

  // CaptchaObserver:
  void OnCaptchaDetected(content::WebContents* web_contents,
                         const GURL& url,
                         bool is_user_activated) override;

 private:
  friend class CaptchaMetricsService;
  friend class CaptchaMetricsTest;

  // Records a captcha if |url| matches a known provider, or a Cloudflare
  // javascript-detection script. Does not emit P3A.
  // |is_user_activated| is a signal fired by
  // PageLoadMetricsObserver.FrameReceivedUserActivation which is true when
  // the user interacted with the frame like click, mouse events etc and false
  // otherwise.
  void MaybeRecordCaptchaForUrl(const GURL& url, bool is_user_activated);

  // Reports histograms for all supported captcha providers iff their
  // corresponding captcha count recorded in the last 24h was non zero.
  // This also schedules the next report.
  void MaybeReport();

  // Reports a P3A histogram for a corresponding captcha |provider_details| iff
  // its captcha count recorded in the last 24h was non zero.
  void MaybeReportProvider(
      const CaptchaProviderMetricDetails& provider_details);

  // The timer to help schedule the next reporting.
  base::WallClockTimer report_timer_;
  raw_ptr<PrefService> local_state_;
  base::ScopedObservation<CaptchaDetectionService, CaptchaObserver>
      detection_observation_{this};
};

}  // namespace misc_metrics

#endif  // BRAVE_BROWSER_MISC_METRICS_CAPTCHA_INTERNAL_CAPTCHA_METRICS_H_
