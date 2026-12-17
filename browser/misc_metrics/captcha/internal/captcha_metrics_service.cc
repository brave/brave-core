/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/misc_metrics/captcha/public/captcha_metrics_service.h"

#include "base/check.h"
#include "brave/browser/misc_metrics/captcha/internal/brave_captcha_page_load_metrics_observer.h"
#include "brave/browser/misc_metrics/captcha/internal/captcha_detection_service.h"
#include "brave/browser/misc_metrics/captcha/internal/captcha_interactive_rate_metrics.h"
#include "brave/browser/misc_metrics/captcha/internal/captcha_metrics.h"
#include "chrome/browser/profiles/profile.h"
#include "components/prefs/pref_registry_simple.h"

namespace misc_metrics {

struct CaptchaMetricsService::Impl {
  explicit Impl(PrefService* local_state)
      : detection_service(std::make_unique<CaptchaDetectionService>()),
        captcha_metrics(
            std::make_unique<CaptchaMetrics>(local_state,
                                             detection_service.get())),
        interactive_rate_metrics(
            std::make_unique<CaptchaInteractiveRateMetrics>(
                local_state,
                detection_service.get())) {}

  std::unique_ptr<CaptchaDetectionService> detection_service;
  std::unique_ptr<CaptchaMetrics> captcha_metrics;
  std::unique_ptr<CaptchaInteractiveRateMetrics> interactive_rate_metrics;
};

// static
void CaptchaMetricsService::RegisterPrefs(PrefRegistrySimple* registry) {
  CaptchaMetrics::RegisterPrefs(registry);
  CaptchaInteractiveRateMetrics::RegisterPrefs(registry);
}

CaptchaMetricsService::CaptchaMetricsService(PrefService* local_state)
    : impl_(std::make_unique<Impl>(local_state)) {}

CaptchaMetricsService::~CaptchaMetricsService() = default;

std::unique_ptr<tabs::ContentsObservingTabFeature>
CaptchaMetricsService::CreateCloudflareJsDetectionTabHelper(
    tabs::TabInterface& tab) {
  CHECK(impl_ && impl_->detection_service);
  return CaptchaDetectionService::CloudflareJsDetectionTabHelper::MaybeCreate(
      tab, impl_->detection_service.get());
}

std::unique_ptr<page_load_metrics::PageLoadMetricsObserverInterface>
CaptchaMetricsService::CreatePageLoadMetricsObserver(Profile* profile) {
  CHECK(impl_ && impl_->detection_service);
  return BraveCaptchaPageLoadMetricsObserver::MaybeCreate(
      profile, impl_->detection_service.get());
}

void CaptchaMetricsService::ReportCountsForTesting() {
  CHECK(impl_ && impl_->captcha_metrics);
  impl_->captcha_metrics->MaybeReport();
}

}  // namespace misc_metrics
