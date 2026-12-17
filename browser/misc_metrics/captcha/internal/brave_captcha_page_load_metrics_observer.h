/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_MISC_METRICS_CAPTCHA_INTERNAL_BRAVE_CAPTCHA_PAGE_LOAD_METRICS_OBSERVER_H_
#define BRAVE_BROWSER_MISC_METRICS_CAPTCHA_INTERNAL_BRAVE_CAPTCHA_PAGE_LOAD_METRICS_OBSERVER_H_

#include <memory>

#include "base/memory/raw_ptr.h"
#include "components/page_load_metrics/browser/page_load_metrics_observer.h"

class Profile;

namespace misc_metrics {

class CaptchaDetectionService;

// Detects captcha navigations and user activation, then notifies
// CaptchaDetectionService observers.
class BraveCaptchaPageLoadMetricsObserver
    : public page_load_metrics::PageLoadMetricsObserver {
 public:
  // Returns nullptr unless |profile| is supported. |detection_service| must be
  // non-null.
  static std::unique_ptr<page_load_metrics::PageLoadMetricsObserverInterface>
  MaybeCreate(Profile* profile, CaptchaDetectionService* detection_service);

  explicit BraveCaptchaPageLoadMetricsObserver(
      CaptchaDetectionService* detection_service);
  ~BraveCaptchaPageLoadMetricsObserver() override;

  BraveCaptchaPageLoadMetricsObserver(
      const BraveCaptchaPageLoadMetricsObserver&) = delete;
  BraveCaptchaPageLoadMetricsObserver& operator=(
      const BraveCaptchaPageLoadMetricsObserver&) = delete;

 private:
  ObservePolicy OnPrerenderStart(content::NavigationHandle*,
                                 const GURL&) override;
  ObservePolicy OnFencedFramesStart(content::NavigationHandle*,
                                    const GURL&) override;
  ObservePolicy OnCommit(content::NavigationHandle* navigation_handle) override;
  void OnDidFinishSubFrameNavigation(
      content::NavigationHandle* navigation_handle) override;
  void FrameReceivedUserActivation(
      content::RenderFrameHost* render_frame_host) override;

  bool recorded_user_activation_ = false;
  raw_ptr<CaptchaDetectionService> detection_service_;
};

}  // namespace misc_metrics

#endif  // BRAVE_BROWSER_MISC_METRICS_CAPTCHA_INTERNAL_BRAVE_CAPTCHA_PAGE_LOAD_METRICS_OBSERVER_H_
