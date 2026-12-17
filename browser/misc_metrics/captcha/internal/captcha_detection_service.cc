/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/misc_metrics/captcha/internal/captcha_detection_service.h"

#include "base/check.h"
#include "base/memory/ptr_util.h"
#include "chrome/browser/page_load_metrics/observers/captcha_provider_manager.h"
#include "chrome/browser/profiles/profile.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/global_request_id.h"
#include "content/public/browser/page.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "url/gurl.h"

namespace misc_metrics {

namespace {

constexpr char kCloudflareJavascriptDetectionPath[] =
    "/cdn-cgi/challenge-platform/";

}  // namespace

CaptchaDetectionService::CaptchaDetectionService() = default;

CaptchaDetectionService::~CaptchaDetectionService() = default;

void CaptchaDetectionService::AddObserver(CaptchaObserver* observer) {
  observers_.AddObserver(observer);
}

void CaptchaDetectionService::RemoveObserver(CaptchaObserver* observer) {
  observers_.RemoveObserver(observer);
}

void CaptchaDetectionService::NotifyCaptchaDetected(
    content::WebContents* web_contents,
    const GURL& url,
    bool is_user_activated) {
  for (CaptchaObserver& observer : observers_) {
    observer.OnCaptchaDetected(web_contents, url, is_user_activated);
  }
}

void CaptchaDetectionService::NotifyPrimaryPageLoad(
    content::WebContents* web_contents) {
  for (CaptchaObserver& observer : observers_) {
    observer.OnPrimaryPageLoad(web_contents);
  }
}

// static
bool CaptchaDetectionService::IsSupportedForProfile(Profile* profile) {
  return profile &&
         (profile->IsRegularProfile() || profile->IsIncognitoProfile());
}

// static
void CaptchaDetectionService::EnsureDefaultCaptchaProviders() {
  auto* manager = page_load_metrics::CaptchaProviderManager::GetInstance();
  if (!manager->empty()) {
    return;
  }
  // List taken from Chromium's Captcha Providers component. Brave blocks that
  // CRX, so load the same URL patterns locally.
  //
  // Note, we differ from the upstream by not intercepting the bframe for
  // Google's recaptcha. This is done to avoid double counting in
  // OnDidFinishSubFrameNavigation. Recaptcha embeds two widgets - 1) not a
  // robot checkbox (which gets loaded via /anchor) and the 3x3 image tiles
  // (loaded via /bframe). Therefore, hooking only on the "/anchor" is enough
  // for the current use-case.
  manager->SetCaptchaProviders({
      "*google.com/recaptcha/api2/anchor",
      "*google.com/recaptcha/enterprise/anchor",
      "*recaptcha.net/recaptcha/api2/anchor",
      "*recaptcha.net/recaptcha/enterprise/anchor",
      "*hcaptcha.com/captcha/*",
      "*challenges.cloudflare.com/*",
  });
}

// static
bool CaptchaDetectionService::IsCaptchaRelatedUrl(const GURL& url) {
  if (page_load_metrics::CaptchaProviderManager::GetInstance()
          ->GetCaptchaProviderForUrl(url)
          .has_value()) {
    return true;
  }
  return url.path().contains(kCloudflareJavascriptDetectionPath);
}

CaptchaDetectionService::CloudflareJsDetectionTabHelper::
    CloudflareJsDetectionTabHelper(tabs::TabInterface& tab,
                                   CaptchaDetectionService* detection_service)
    : tabs::ContentsObservingTabFeature(tab),
      detection_service_(detection_service) {}

CaptchaDetectionService::CloudflareJsDetectionTabHelper::
    ~CloudflareJsDetectionTabHelper() = default;

// static
std::unique_ptr<CaptchaDetectionService::CloudflareJsDetectionTabHelper>
CaptchaDetectionService::CloudflareJsDetectionTabHelper::MaybeCreate(
    tabs::TabInterface& tab,
    CaptchaDetectionService* detection_service) {
  CHECK(detection_service);

  content::WebContents* web_contents = tab.GetContents();
  CHECK(web_contents);

  Profile* profile =
      Profile::FromBrowserContext(web_contents->GetBrowserContext());
  if (!IsSupportedForProfile(profile)) {
    return nullptr;
  }

  return base::WrapUnique(
      new CloudflareJsDetectionTabHelper(tab, detection_service));
}

void CaptchaDetectionService::CloudflareJsDetectionTabHelper::
    ResourceLoadComplete(content::RenderFrameHost*,
                         const content::GlobalRequestID&,
                         const GURL& original_url,
                         const blink::mojom::ResourceLoadInfo&) {
  if (!original_url.path().contains(kCloudflareJavascriptDetectionPath) ||
      last_recorded_main_frame_origin_.has_value()) {
    return;
  }

  // A committed frame whose URL matches a provider is already recorded by
  // BraveCaptchaPageLoadMetricsObserver, and this callback also sees that
  // document request. Same-origin javascript-detection scripts do not match a
  // provider.
  if (page_load_metrics::CaptchaProviderManager::GetInstance()
          ->GetCaptchaProviderForUrl(original_url)
          .has_value()) {
    return;
  }

  // This helps to prevent over counting when the same origin redirects to
  // another resource which can trigger PrimaryPageChanged.
  last_recorded_main_frame_origin_ =
      web_contents()->GetPrimaryMainFrame()->GetLastCommittedOrigin();
  detection_service_->NotifyCaptchaDetected(web_contents(), original_url,
                                            /*is_user_activated=*/false);
}

void CaptchaDetectionService::CloudflareJsDetectionTabHelper::
    PrimaryPageChanged(content::Page& page) {
  const url::Origin new_origin =
      page.GetMainDocument().GetLastCommittedOrigin();
  // A detection was already recorded for this origin. A same-origin navigation
  // re-triggers ResourceLoadComplete for the detection scripts, so keep the
  // origin to avoid overcounting.
  if (last_recorded_main_frame_origin_.has_value() &&
      new_origin.IsSameOriginWith(last_recorded_main_frame_origin_.value())) {
    return;
  }
  last_recorded_main_frame_origin_.reset();
  tabs::ContentsObservingTabFeature::PrimaryPageChanged(page);
}

void CaptchaDetectionService::CloudflareJsDetectionTabHelper::OnDiscardContents(
    tabs::TabInterface* tab,
    content::WebContents* old_contents,
    content::WebContents* new_contents) {
  last_recorded_main_frame_origin_.reset();
  tabs::ContentsObservingTabFeature::OnDiscardContents(tab, old_contents,
                                                       new_contents);
}

}  // namespace misc_metrics
