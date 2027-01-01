// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/brave_shields/content/browser/same_domain_navigation_throttle.h"

#include <memory>

#include "base/functional/bind.h"
#include "base/memory/weak_ptr.h"
#include "base/task/sequenced_task_runner.h"
#include "brave/components/brave_shields/core/browser/brave_shields_utils.h"
#include "brave/components/brave_shields/core/common/pref_names.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/navigation_throttle_registry.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/page_transition_types.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace brave_shields {

namespace {

bool IsBrowserInitiatedTransition(ui::PageTransition transition) {
  if ((transition & ui::PAGE_TRANSITION_FROM_ADDRESS_BAR) != 0 ||
      (transition & ui::PAGE_TRANSITION_FORWARD_BACK) != 0) {
    return true;
  }

  return ui::PageTransitionCoreTypeIs(transition, ui::PAGE_TRANSITION_TYPED) ||
         ui::PageTransitionCoreTypeIs(transition,
                                      ui::PAGE_TRANSITION_AUTO_BOOKMARK) ||
         ui::PageTransitionCoreTypeIs(transition,
                                      ui::PAGE_TRANSITION_GENERATED) ||
         ui::PageTransitionCoreTypeIs(transition, ui::PAGE_TRANSITION_RELOAD) ||
         ui::PageTransitionCoreTypeIs(transition,
                                      ui::PAGE_TRANSITION_KEYWORD) ||
         ui::PageTransitionCoreTypeIs(transition,
                                      ui::PAGE_TRANSITION_KEYWORD_GENERATED);
}

GURL GetOpenerTopLevelURL(content::WebContents* web_contents) {
  if (!web_contents) {
    return GURL();
  }

  if (content::RenderFrameHost* opener_rfh = web_contents->GetOpener()) {
    if (content::WebContents* opener_wc =
            content::WebContents::FromRenderFrameHost(opener_rfh)) {
      const GURL& url = opener_wc->GetLastCommittedURL();
      if (url.SchemeIsHTTPOrHTTPS()) {
        return url;
      }
    }
  }

  if (content::WebContents* original_opener_wc =
          web_contents->GetFirstWebContentsInLiveOriginalOpenerChain()) {
    const GURL& url = original_opener_wc->GetLastCommittedURL();
    if (url.SchemeIsHTTPOrHTTPS()) {
      return url;
    }
  }

  return GURL();
}

void CloseWebContentsIfStillBlank(
    base::WeakPtr<content::WebContents> web_contents) {
  if (!web_contents) {
    return;
  }
  if (!web_contents->GetLastCommittedURL().SchemeIsHTTPOrHTTPS()) {
    web_contents->Close();
  }
}

}  // namespace

SameDomainNavigationThrottle::SameDomainNavigationThrottle(
    content::NavigationThrottleRegistry& registry,
    HostContentSettingsMap* content_settings,
    PrefService* pref_service)
    : content::NavigationThrottle(registry),
      content_settings_(content_settings),
      pref_service_(pref_service) {}

SameDomainNavigationThrottle::~SameDomainNavigationThrottle() = default;

// static
void SameDomainNavigationThrottle::MaybeCreateAndAdd(
    content::NavigationThrottleRegistry& registry,
    HostContentSettingsMap* content_settings,
    PrefService* pref_service) {
  if (!content_settings || !pref_service ||
      !pref_service->GetBoolean(prefs::kSameDomainNavigationOnlyEnabled)) {
    return;
  }

  content::NavigationHandle& handle = registry.GetNavigationHandle();
  if (!handle.IsInPrimaryMainFrame() || handle.IsSameDocument()) {
    return;
  }

  registry.AddThrottle(std::make_unique<SameDomainNavigationThrottle>(
      registry, content_settings, pref_service));
}

// static
bool SameDomainNavigationThrottle::CanCreateWindow(
    content::RenderFrameHost* opener,
    const GURL& opener_url,
    const GURL& opener_top_level_frame_url,
    const GURL& target_url,
    HostContentSettingsMap* content_settings,
    PrefService* pref_service) {
  if (!content_settings || !pref_service || !target_url.SchemeIsHTTPOrHTTPS()) {
    return true;
  }

  GURL source_url = opener_top_level_frame_url.SchemeIsHTTPOrHTTPS()
                        ? opener_top_level_frame_url
                        : opener_url;
  if (!source_url.SchemeIsHTTPOrHTTPS() && opener) {
    if (content::WebContents* web_contents =
            content::WebContents::FromRenderFrameHost(opener)) {
      source_url = web_contents->GetLastCommittedURL();
    }
  }

  return !ShouldBlockCrossDomainNavigation(content_settings, pref_service,
                                           source_url, target_url);
}

content::NavigationThrottle::ThrottleCheckResult
SameDomainNavigationThrottle::WillStartRequest() {
  return CheckNavigation();
}

content::NavigationThrottle::ThrottleCheckResult
SameDomainNavigationThrottle::WillRedirectRequest() {
  return CheckNavigation();
}

const char* SameDomainNavigationThrottle::GetNameForLogging() {
  return "SameDomainNavigationThrottle";
}

content::NavigationThrottle::ThrottleCheckResult
SameDomainNavigationThrottle::CheckNavigation() {
  content::NavigationHandle* handle = navigation_handle();
  if (!handle->IsInPrimaryMainFrame() || handle->IsSameDocument()) {
    return content::NavigationThrottle::PROCEED;
  }

  // Never interfere with user-initiated browser navigations (omnibox,
  // bookmarks, back/forward, reload, etc.).
  if (!handle->IsRendererInitiated() ||
      IsBrowserInitiatedTransition(handle->GetPageTransition())) {
    return content::NavigationThrottle::PROCEED;
  }

  const GURL& target_url = handle->GetURL();
  if (!target_url.SchemeIsHTTPOrHTTPS()) {
    return content::NavigationThrottle::PROCEED;
  }

  content::WebContents* web_contents = handle->GetWebContents();
  GURL source_url;
  bool is_initial_blank_tab = false;

  if (web_contents &&
      web_contents->GetLastCommittedURL().SchemeIsHTTPOrHTTPS()) {
    // Use the current top-level page as the source even if an embedded iframe
    // initiated a top-level navigation.
    source_url = web_contents->GetLastCommittedURL();
  } else {
    is_initial_blank_tab = true;
    source_url = GetOpenerTopLevelURL(web_contents);
    if (!source_url.SchemeIsHTTPOrHTTPS() &&
        handle->GetInitiatorOrigin().has_value()) {
      source_url = handle->GetInitiatorOrigin()->GetURL();
    }
  }

  if (!ShouldBlockCrossDomainNavigation(content_settings_, pref_service_,
                                        source_url, target_url)) {
    return content::NavigationThrottle::PROCEED;
  }

  if (is_initial_blank_tab && web_contents) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&CloseWebContentsIfStillBlank,
                                  web_contents->GetWeakPtr()));
  }

  return content::NavigationThrottle::CANCEL_AND_IGNORE;
}

}  // namespace brave_shields
