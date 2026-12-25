// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_BRAVE_SHIELDS_CONTENT_BROWSER_AD_BLOCK_POPUP_NAVIGATION_THROTTLE_H_
#define BRAVE_COMPONENTS_BRAVE_SHIELDS_CONTENT_BROWSER_AD_BLOCK_POPUP_NAVIGATION_THROTTLE_H_

#include <memory>

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/time/time.h"
#include "content/public/browser/navigation_throttle.h"
#include "content/public/browser/weak_document_ptr.h"
#include "url/origin.h"

class HostContentSettingsMap;

namespace content {
class NavigationHandle;
class RenderFrameHost;
class WebContents;
}  // namespace content

namespace brave_shields {

class AdBlockService;
class BraveShieldsSettingsService;

// The frame that opened a popup, captured when the popup opened.
struct AdBlockPopupOpener {
  content::WeakDocumentPtr document;
  // The source of the popup's requests.
  url::Origin origin;
  bool aggressive = false;
};

// Holds each request of a popup until the ad block engine has checked it
// against `$popup` rules. On a match, cancels it and closes the popup.
class AdBlockPopupNavigationThrottle : public content::NavigationThrottle {
 public:
  // Like uBO, check navigations for this long after opening or a page commit.
  static constexpr base::TimeDelta kCandidateLifetime = base::Seconds(10);

  // Handles browser UI and optional retries for one navigation. The original
  // opener document may no longer be active when either method runs.
  class Delegate {
   public:
    virtual ~Delegate() = default;

    // May capture the original request for a user-initiated retry. Called at
    // the start of a GET or when a POST is blocked before any redirect.
    virtual void PrepareRetry(const AdBlockPopupOpener& opener,
                              content::NavigationHandle& handle) = 0;

    // Reports the matching origin before cancellation and popup closure,
    // even if no retry was prepared. May destroy the throttle.
    virtual void OnPopupBlocked(content::WeakDocumentPtr opener,
                                const url::Origin& blocked_origin) = 0;
  };

  AdBlockPopupNavigationThrottle(content::NavigationThrottleRegistry& registry,
                                 AdBlockService* ad_block_service,
                                 BraveShieldsSettingsService* settings_service,
                                 AdBlockPopupOpener opener,
                                 std::unique_ptr<Delegate> delegate);
  ~AdBlockPopupNavigationThrottle() override;

  AdBlockPopupNavigationThrottle(const AdBlockPopupNavigationThrottle&) =
      delete;
  AdBlockPopupNavigationThrottle& operator=(
      const AdBlockPopupNavigationThrottle&) = delete;

  // Adds a throttle for renderer-initiated primary main frame navigations in
  // a current popup candidate when both services are available and the opener
  // has Shields and ad blocking enabled. Takes ownership of `delegate`, which
  // must be non-null if a throttle is created. Services must outlive it.
  static void MaybeCreateAndAdd(content::NavigationThrottleRegistry& registry,
                                AdBlockService* ad_block_service,
                                BraveShieldsSettingsService* settings_service,
                                std::unique_ptr<Delegate> delegate);

  // Tracks a newly opened window unless Chromium's popup permission allows
  // popups for the opener's top-level page.
  static void OnWindowOpened(content::WebContents* new_contents,
                             content::RenderFrameHost* opener,
                             const HostContentSettingsMap& settings_map);

  // content::NavigationThrottle:
  ThrottleCheckResult WillStartRequest() override;
  ThrottleCheckResult WillRedirectRequest() override;
  const char* GetNameForLogging() override;

 private:
  ThrottleCheckResult CheckRequest();
  void OnShouldBlock(bool should_block);

  const AdBlockPopupOpener opener_;
  const std::unique_ptr<Delegate> delegate_;
  const raw_ptr<AdBlockService> ad_block_service_;
  const raw_ptr<BraveShieldsSettingsService> settings_service_;

  base::WeakPtrFactory<AdBlockPopupNavigationThrottle> weak_ptr_factory_{this};
};

}  // namespace brave_shields

#endif  // BRAVE_COMPONENTS_BRAVE_SHIELDS_CONTENT_BROWSER_AD_BLOCK_POPUP_NAVIGATION_THROTTLE_H_
