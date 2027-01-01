// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_BRAVE_SHIELDS_CONTENT_BROWSER_SAME_DOMAIN_NAVIGATION_THROTTLE_H_
#define BRAVE_COMPONENTS_BRAVE_SHIELDS_CONTENT_BROWSER_SAME_DOMAIN_NAVIGATION_THROTTLE_H_

#include "base/memory/raw_ptr.h"
#include "content/public/browser/navigation_throttle.h"

class GURL;
class HostContentSettingsMap;
class PrefService;

namespace content {
class NavigationThrottleRegistry;
class RenderFrameHost;
}  // namespace content

namespace brave_shields {

// Blocks page-initiated cross-domain navigations and popups when the
// "Block cross-site popups & links" Shields option is enabled and Shields are
// up for the source site.
class SameDomainNavigationThrottle : public content::NavigationThrottle {
 public:
  SameDomainNavigationThrottle(content::NavigationThrottleRegistry& registry,
                               HostContentSettingsMap* content_settings,
                               PrefService* pref_service);
  ~SameDomainNavigationThrottle() override;

  SameDomainNavigationThrottle(const SameDomainNavigationThrottle&) = delete;
  SameDomainNavigationThrottle& operator=(const SameDomainNavigationThrottle&) =
      delete;

  static void MaybeCreateAndAdd(content::NavigationThrottleRegistry& registry,
                                HostContentSettingsMap* content_settings,
                                PrefService* pref_service);

  // Checks whether |opener| is allowed to open a new window/tab to
  // |target_url|. Returns false when the setting is enabled, Shields are up for
  // the opener's top-level site, and |target_url| is cross-domain.
  static bool CanCreateWindow(content::RenderFrameHost* opener,
                              const GURL& opener_url,
                              const GURL& opener_top_level_frame_url,
                              const GURL& target_url,
                              HostContentSettingsMap* content_settings,
                              PrefService* pref_service);

  // content::NavigationThrottle implementation:
  content::NavigationThrottle::ThrottleCheckResult WillStartRequest() override;
  content::NavigationThrottle::ThrottleCheckResult WillRedirectRequest()
      override;
  const char* GetNameForLogging() override;

 private:
  content::NavigationThrottle::ThrottleCheckResult CheckNavigation();

  const raw_ptr<HostContentSettingsMap> content_settings_ = nullptr;
  const raw_ptr<PrefService> pref_service_ = nullptr;
};

}  // namespace brave_shields

#endif  // BRAVE_COMPONENTS_BRAVE_SHIELDS_CONTENT_BROWSER_SAME_DOMAIN_NAVIGATION_THROTTLE_H_
