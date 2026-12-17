/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_MISC_METRICS_CAPTCHA_PUBLIC_CAPTCHA_METRICS_SERVICE_H_
#define BRAVE_BROWSER_MISC_METRICS_CAPTCHA_PUBLIC_CAPTCHA_METRICS_SERVICE_H_

#include <memory>

class PrefRegistrySimple;
class PrefService;
class Profile;

namespace page_load_metrics {
class PageLoadMetricsObserverInterface;
}  // namespace page_load_metrics

namespace tabs {
class ContentsObservingTabFeature;
class TabInterface;
}  // namespace tabs

namespace misc_metrics {

// Glue for captcha P3A. Owns detection + metrics clients behind an opaque
// impl. Outside callers only register prefs, construct the service, and
// create the tab / page-load detectors.
class CaptchaMetricsService {
 public:
  static void RegisterPrefs(PrefRegistrySimple* registry);

  explicit CaptchaMetricsService(PrefService* local_state);
  ~CaptchaMetricsService();

  CaptchaMetricsService(const CaptchaMetricsService&) = delete;
  CaptchaMetricsService& operator=(const CaptchaMetricsService&) = delete;

  // Returns nullptr unless captcha metrics are enabled for a supported profile.
  std::unique_ptr<tabs::ContentsObservingTabFeature>
  CreateCloudflareJsDetectionTabHelper(tabs::TabInterface& tab);

  // Returns nullptr unless captcha metrics are enabled for a supported profile.
  std::unique_ptr<page_load_metrics::PageLoadMetricsObserverInterface>
  CreatePageLoadMetricsObserver(Profile* profile);

 private:
  friend class CaptchaMetricsBrowserTest;

  // Forces the daily captcha-count report. Browser tests only.
  void ReportCountsForTesting();

  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace misc_metrics

#endif  // BRAVE_BROWSER_MISC_METRICS_CAPTCHA_PUBLIC_CAPTCHA_METRICS_SERVICE_H_
