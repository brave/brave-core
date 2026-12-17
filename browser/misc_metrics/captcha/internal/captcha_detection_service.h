/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_MISC_METRICS_CAPTCHA_INTERNAL_CAPTCHA_DETECTION_SERVICE_H_
#define BRAVE_BROWSER_MISC_METRICS_CAPTCHA_INTERNAL_CAPTCHA_DETECTION_SERVICE_H_

#include <memory>
#include <optional>

#include "base/memory/raw_ptr.h"
#include "base/observer_list.h"
#include "brave/browser/misc_metrics/captcha/internal/captcha_observer.h"
#include "chrome/browser/ui/tabs/contents_observing_tab_feature.h"
#include "url/origin.h"

class GURL;
class Profile;

namespace content {
class RenderFrameHost;
class WebContents;
struct GlobalRequestID;
class Page;
}  // namespace content

namespace blink::mojom {
class ResourceLoadInfo;
}  // namespace blink::mojom

namespace tabs {
class TabInterface;
}  // namespace tabs

namespace misc_metrics {

// Process-scoped hub for captcha detection. Detectors call
// NotifyCaptchaDetected; metrics clients subscribe as CaptchaObserver.
class CaptchaDetectionService {
 public:
  // Observes Cloudflare javascript-detection script loads. A same-origin
  // resource whose path contains "/cdn-cgi/challenge-platform/" is recorded
  // once per WebContents. Unrelated resources that happen to use that path
  // can be counted as well.
  //
  // Owned by tab features, like CommerceUiTabHelper, so the observer follows
  // the tab's WebContents across discards.
  class CloudflareJsDetectionTabHelper
      : public tabs::ContentsObservingTabFeature {
   public:
    ~CloudflareJsDetectionTabHelper() override;

    CloudflareJsDetectionTabHelper(const CloudflareJsDetectionTabHelper&) =
        delete;
    CloudflareJsDetectionTabHelper& operator=(
        const CloudflareJsDetectionTabHelper&) = delete;

    // Returns nullptr unless |profile| is supported. |detection_service| must
    // be non-null.
    static std::unique_ptr<CloudflareJsDetectionTabHelper> MaybeCreate(
        tabs::TabInterface& tab,
        CaptchaDetectionService* detection_service);

   private:
    CloudflareJsDetectionTabHelper(tabs::TabInterface& tab,
                                   CaptchaDetectionService* detection_service);

    // content::WebContentsObserver:
    void ResourceLoadComplete(
        content::RenderFrameHost* render_frame_host,
        const content::GlobalRequestID& request_id,
        const GURL& original_url,
        const blink::mojom::ResourceLoadInfo& resource_load_info) override;
    void PrimaryPageChanged(content::Page& page) override;

    // tabs::ContentsObservingTabFeature:
    void OnDiscardContents(tabs::TabInterface* tab,
                           content::WebContents* old_contents,
                           content::WebContents* new_contents) override;

    raw_ptr<CaptchaDetectionService> detection_service_;

    // Main-frame origin at the time a javascript detection was recorded, or
    // nullopt if none has been recorded for the current page. Limits recording
    // to one detection per origin. Cleared on a cross-origin primary page
    // change and when the tab discards its contents.
    std::optional<url::Origin> last_recorded_main_frame_origin_;
  };

  CaptchaDetectionService();
  ~CaptchaDetectionService();

  CaptchaDetectionService(const CaptchaDetectionService&) = delete;
  CaptchaDetectionService& operator=(const CaptchaDetectionService&) = delete;

  void AddObserver(CaptchaObserver* observer);
  void RemoveObserver(CaptchaObserver* observer);

  // Fans out to all registered CaptchaObservers.
  void NotifyCaptchaDetected(content::WebContents* web_contents,
                             const GURL& url,
                             bool is_user_activated);

  // Fans out OnPrimaryPageLoad to all registered CaptchaObservers.
  void NotifyPrimaryPageLoad(content::WebContents* web_contents);

  // True for regular and incognito profiles.
  static bool IsSupportedForProfile(Profile* profile);

  // Seeds CaptchaProviderManager with Chromium's URL patterns when empty.
  static void EnsureDefaultCaptchaProviders();

  // True when |url| matches a known provider pattern or the Cloudflare
  // javascript-detection path.
  static bool IsCaptchaRelatedUrl(const GURL& url);

 private:
  base::ObserverList<CaptchaObserver> observers_;
};

}  // namespace misc_metrics

#endif  // BRAVE_BROWSER_MISC_METRICS_CAPTCHA_INTERNAL_CAPTCHA_DETECTION_SERVICE_H_
