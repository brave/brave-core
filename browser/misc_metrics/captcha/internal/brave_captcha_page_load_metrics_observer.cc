/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/misc_metrics/captcha/internal/brave_captcha_page_load_metrics_observer.h"

#include <optional>

#include "base/check.h"
#include "brave/browser/misc_metrics/captcha/internal/captcha_detection_service.h"
#include "chrome/browser/page_load_metrics/observers/captcha_provider_manager.h"
#include "chrome/browser/profiles/profile.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "url/gurl.h"

namespace misc_metrics {

BraveCaptchaPageLoadMetricsObserver::BraveCaptchaPageLoadMetricsObserver(
    CaptchaDetectionService* detection_service)
    : detection_service_(detection_service) {
  CHECK(detection_service_);
}

BraveCaptchaPageLoadMetricsObserver::~BraveCaptchaPageLoadMetricsObserver() =
    default;

// static
std::unique_ptr<page_load_metrics::PageLoadMetricsObserverInterface>
BraveCaptchaPageLoadMetricsObserver::MaybeCreate(
    Profile* profile,
    CaptchaDetectionService* detection_service) {
  CHECK(detection_service);

  if (!CaptchaDetectionService::IsSupportedForProfile(profile)) {
    return nullptr;
  }

  CaptchaDetectionService::EnsureDefaultCaptchaProviders();
  return std::make_unique<BraveCaptchaPageLoadMetricsObserver>(
      detection_service);
}

page_load_metrics::PageLoadMetricsObserver::ObservePolicy
BraveCaptchaPageLoadMetricsObserver::OnPrerenderStart(
    content::NavigationHandle*,
    const GURL&) {
  // Brave disables prerender. If this runs, captcha metrics need a real
  // prerender policy instead of ignoring the page.
  DCHECK(false) << "OnPrerenderStart called; prerender is disabled in Brave.";
  return STOP_OBSERVING;
}

page_load_metrics::PageLoadMetricsObserver::ObservePolicy
BraveCaptchaPageLoadMetricsObserver::OnFencedFramesStart(
    content::NavigationHandle*,
    const GURL&) {
  // Brave disables fenced frames. If this runs, captcha metrics need a real
  // fenced-frame policy instead of ignoring the page.
  DCHECK(false)
      << "OnFencedFramesStart called; fenced frames are disabled in Brave.";
  return STOP_OBSERVING;
}

page_load_metrics::PageLoadMetricsObserver::ObservePolicy
BraveCaptchaPageLoadMetricsObserver::OnCommit(
    content::NavigationHandle* navigation_handle) {
  content::WebContents* web_contents = GetDelegate().GetWebContents();
  const GURL& url = navigation_handle->GetURL();

  // Page-load denominator for interactive rate metrics.
  if (!navigation_handle->IsSameDocument() && url.SchemeIsHTTPOrHTTPS()) {
    detection_service_->NotifyPrimaryPageLoad(web_contents);
  }

  if (CaptchaDetectionService::IsCaptchaRelatedUrl(url)) {
    detection_service_->NotifyCaptchaDetected(web_contents, url,
                                              /*is_user_activated=*/false);
  }
  return CONTINUE_OBSERVING;
}

void BraveCaptchaPageLoadMetricsObserver::OnDidFinishSubFrameNavigation(
    content::NavigationHandle* navigation_handle) {
  if (!navigation_handle->HasCommitted()) {
    return;
  }

  // Check if the mainframe already has a captcha provider, if so then skip
  // recording for embedded iframes. This is the situation where we are on
  // a fullpage captcha which may embed iframes with the same origin. We would
  // not want to double count here.
  if (page_load_metrics::CaptchaProviderManager::GetInstance()
          ->GetCaptchaProviderForUrl(GetDelegate().GetUrl())
          .has_value()) {
    return;
  }

  const GURL& url = navigation_handle->GetURL();
  if (CaptchaDetectionService::IsCaptchaRelatedUrl(url)) {
    detection_service_->NotifyCaptchaDetected(GetDelegate().GetWebContents(),
                                              url,
                                              /*is_user_activated=*/false);
  }
}

void BraveCaptchaPageLoadMetricsObserver::FrameReceivedUserActivation(
    content::RenderFrameHost* render_frame_host) {
  // This helps to avoid re-recording the metrics on other user activation
  // input like mouse events. We don't explicitly check the click event as
  // it's not straightforward to isolate that. However, simply checking on a
  // general user activation should be good enough to detect captcha checks
  // which required user to interact with the frame.
  if (recorded_user_activation_) {
    return;
  }

  const GURL url = render_frame_host->GetLastCommittedURL();
  std::optional<page_load_metrics::CaptchaProvider> captcha_provider =
      page_load_metrics::CaptchaProviderManager::GetInstance()
          ->GetCaptchaProviderForUrl(url);
  if (captcha_provider.has_value()) {
    recorded_user_activation_ = true;
    detection_service_->NotifyCaptchaDetected(
        content::WebContents::FromRenderFrameHost(render_frame_host), url,
        /*is_user_activated=*/true);
  }
}

}  // namespace misc_metrics
