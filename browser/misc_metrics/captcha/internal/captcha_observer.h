/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_MISC_METRICS_CAPTCHA_INTERNAL_CAPTCHA_OBSERVER_H_
#define BRAVE_BROWSER_MISC_METRICS_CAPTCHA_INTERNAL_CAPTCHA_OBSERVER_H_

#include "base/observer_list_types.h"

class GURL;

namespace content {
class WebContents;
}  // namespace content

namespace misc_metrics {

// Clients interested in captcha detection / page-load events. Detectors notify
// via CaptchaDetectionService; observers decide how to record or report.
class CaptchaObserver : public base::CheckedObserver {
 public:
  // |url| matched a known captcha provider pattern, or a Cloudflare
  // javascript-detection script path. |is_user_activated| is true when the
  // signal came from FrameReceivedUserActivation. |web_contents| is the tab
  // where the captcha was seen (may be used for browsing-context checks).
  virtual void OnCaptchaDetected(content::WebContents* web_contents,
                                 const GURL& url,
                                 bool is_user_activated) = 0;

  // Fired for committed primary main-frame HTTP(S) navigations. Default is a
  // no-op so count-only clients need not override it.
  virtual void OnPrimaryPageLoad(content::WebContents* web_contents) {}
};

}  // namespace misc_metrics

#endif  // BRAVE_BROWSER_MISC_METRICS_CAPTCHA_INTERNAL_CAPTCHA_OBSERVER_H_
