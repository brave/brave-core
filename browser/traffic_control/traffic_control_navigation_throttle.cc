// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/traffic_control/traffic_control_navigation_throttle.h"

#include <vector>

#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/task/sequenced_task_runner.h"
#include "base/types/optional_ref.h"
#include "brave/browser/traffic_control/traffic_control_applier.h"
#include "brave/browser/traffic_control/traffic_control_reroute_state.h"
#include "brave/browser/traffic_control/traffic_control_tab_utils.h"
#include "brave/browser/traffic_control/traffic_control_types.h"
#include "brave/components/traffic_control/core/browser/traffic_control_service.h"
#include "brave/components/traffic_control/core/mojom/traffic_control.mojom.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/navigation_throttle_registry.h"
#include "content/public/browser/site_instance.h"
#include "content/public/browser/web_contents.h"
#include "net/base/net_errors.h"
#include "net/http/http_request_headers.h"
#include "services/network/public/cpp/web_sandbox_flags.h"
#include "services/network/public/mojom/web_sandbox_flags.mojom.h"
#include "ui/base/page_transition_types.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace traffic_control {

// static
void TrafficControlNavigationThrottle::MaybeCreateAndAdd(
    content::NavigationThrottleRegistry& registry,
    TrafficControlService* service) {
  if (!service || !service->IsEnabled()) {
    return;
  }

  registry.AddThrottle(
      std::make_unique<TrafficControlNavigationThrottle>(registry, *service));
}

TrafficControlNavigationThrottle::TrafficControlNavigationThrottle(
    content::NavigationThrottleRegistry& registry,
    TrafficControlService& service)
    : content::NavigationThrottle(registry), service_(service) {}

TrafficControlNavigationThrottle::~TrafficControlNavigationThrottle() = default;

content::NavigationThrottle::ThrottleCheckResult
TrafficControlNavigationThrottle::WillStartRequest() {
  return MaybeReroute();
}

content::NavigationThrottle::ThrottleCheckResult
TrafficControlNavigationThrottle::WillRedirectRequest() {
  return MaybeReroute();
}

bool TrafficControlNavigationThrottle::IsSandboxedNavigationAllowed() {
  using network::mojom::WebSandboxFlags;
  const WebSandboxFlags initiator_sandbox_flags =
      navigation_handle()->SandboxFlagsInitiator();
  // Rerouting opens a new tab, so it must obey the initiator's popup ban.
  if ((initiator_sandbox_flags & WebSandboxFlags::kPopups) !=
      WebSandboxFlags::kNone) {
    return false;
  }
  // Without the top-navigation restriction, no user gesture is required.
  if ((initiator_sandbox_flags & WebSandboxFlags::kTopNavigation) ==
      WebSandboxFlags::kNone) {
    return true;
  }
  // Both top-navigation flags set means top navigation is always forbidden.
  if ((initiator_sandbox_flags &
       WebSandboxFlags::kTopNavigationByUserActivation) !=
      WebSandboxFlags::kNone) {
    return false;
  }
  // With only user-activation allowance, a gesture is required.
  return navigation_handle()->HasUserGesture();
}

content::NavigationThrottle::ThrottleCheckResult
TrafficControlNavigationThrottle::MaybeReroute() {
  content::NavigationHandle* handle = navigation_handle();
  content::WebContents* web_contents = handle->GetWebContents();
  if (!web_contents || !handle->IsInPrimaryMainFrame()) {
    return PROCEED;
  }
  if (handle->IsSameDocument() || handle->IsDownload()) {
    return PROCEED;
  }

  const GURL& url = handle->GetURL();
  // Partition rerouting only supports network navigations with an HTTP origin.
  if (!url.SchemeIsHTTPOrHTTPS()) {
    return PROCEED;
  }
  // Reopening non-GET requests would discard bodies or replay submissions.
  if (handle->GetRequestMethod() != net::HttpRequestHeaders::kGetMethod ||
      handle->IsPost() || handle->IsFormSubmission()) {
    return PROCEED;
  }
  // Preserve user-controlled reload, restore, activation, and history flows.
  if (handle->GetReloadType() != content::ReloadType::NONE ||
      handle->GetRestoreType() != content::RestoreType::kNotRestored ||
      handle->IsPageActivation() ||
      (handle->GetPageTransition() & ui::PAGE_TRANSITION_FORWARD_BACK)) {
    return PROCEED;
  }
  // Check if the navigation is allowed under the current sandbox flags.
  if (!IsSandboxedNavigationAllowed()) {
    return PROCEED;
  }

  base::optional_ref<const mojom::TrafficRule> rule =
      service_->FindMatchingRule(url);
  if (!rule || !rule->target) {
    return PROCEED;
  }

  if (TrafficControlApplier::AlreadyAtTarget(web_contents, *rule->target)) {
    return PROCEED;
  }

  content::SiteInstance* starting_instance = handle->GetStartingSiteInstance();

  // Same-site navigations stay put unless this is an omnibox navigation. This
  // keeps a tab the user deliberately opened elsewhere (e.g. via open-in-
  // container) in its container while browsing within the same site. A brand
  // new tab has no such history of its own and only inherits the opener's
  // container, so rules take priority there.
  if (starting_instance && !IsNewTabNavigation(web_contents) &&
      !IsOmniboxNavigation(handle->GetPageTransition()) &&
      starting_instance->IsSameSiteWithURL(url)) {
    return PROCEED;
  }

  const size_t active_reroute_count =
      TrafficControlRerouteState::GetActiveRerouteCount(web_contents, *handle);
  if (active_reroute_count >= TrafficControlRerouteState::kMaxRerouteCount) {
    LOG(WARNING) << "Traffic Control: redirect loop detected after "
                 << active_reroute_count << " reroutes; cancelling navigation";
    return {CANCEL, net::ERR_TOO_MANY_REDIRECTS};
  }

  RerouteTarget reroute_target = GetRerouteTarget(*rule->target);
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(
          &TrafficControlApplier::Apply, web_contents->GetWeakPtr(),
          NavigationIntent(*handle, reroute_target.url,
                           reroute_target.replayed_from_start,
                           rule->target->Clone(), active_reroute_count + 1)));

  return CANCEL;
}

TrafficControlNavigationThrottle::RerouteTarget
TrafficControlNavigationThrottle::GetRerouteTarget(
    const mojom::Target& target) {
  content::NavigationHandle* handle = navigation_handle();
  if (!handle->WasServerRedirect()) {
    return {handle->GetURL(), /*replayed_from_start=*/false};
  }

  // Reopening the start of a form submission would submit it again.
  if (handle->GetRequestMethod() != net::HttpRequestHeaders::kGetMethod) {
    return {handle->GetURL(), /*replayed_from_start=*/false};
  }

  // A client-side redirect puts the redirecting page ahead of the requested
  // URL in the chain.
  const std::vector<GURL>& chain = handle->GetRedirectChain();
  const size_t start_index =
      handle->GetPageTransition() & ui::PAGE_TRANSITION_CLIENT_REDIRECT ? 1 : 0;
  if (start_index >= chain.size()) {
    return {handle->GetURL(), /*replayed_from_start=*/false};
  }
  const GURL& start_url = chain[start_index];

  // Once reopened at |target|, the start URL must stay there; a rule sending
  // it elsewhere would bounce the navigation between tabs.
  base::optional_ref<const mojom::TrafficRule> start_rule =
      service_->FindMatchingRule(start_url);
  if (start_rule && start_rule->target && !start_rule->target->Equals(target)) {
    return {handle->GetURL(), /*replayed_from_start=*/false};
  }

  return {start_url, /*replayed_from_start=*/true};
}

const char* TrafficControlNavigationThrottle::GetNameForLogging() {
  return "TrafficControlNavigationThrottle";
}

}  // namespace traffic_control
