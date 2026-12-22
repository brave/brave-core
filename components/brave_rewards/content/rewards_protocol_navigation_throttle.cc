/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_rewards/content/rewards_protocol_navigation_throttle.h"

#include <algorithm>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "base/check.h"
#include "base/containers/span.h"
#include "base/functional/bind.h"
#include "base/strings/escape.h"
#include "base/strings/strcat.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/task/sequenced_task_runner.h"
#include "brave/components/brave_domains/urls.h"
#include "brave/components/brave_rewards/core/buildflags/endpoint_buildflags.h"
#include "brave/components/brave_rewards/core/pref_names.h"
#include "components/prefs/pref_service.h"
#include "components/user_prefs/user_prefs.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/global_routing_id.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/navigation_throttle.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/common/referrer.h"
#include "ui/base/page_transition_types.h"
#include "url/gurl.h"
#include "url/origin.h"

using content::NavigationHandle;
using content::NavigationThrottle;
using content::WebContents;

namespace brave_rewards {

namespace {

bool IsInitiatedByMainFrame(
    NavigationHandle& navigation_handle,
    const content::GlobalRenderFrameHostToken& main_frame_token,
    const url::Origin& current_origin) {
  // Reject browser-initiated navigations (e.g. omnibox, bookmarks).
  if (!navigation_handle.IsRendererInitiated()) {
    return false;
  }

  // The initiator must be this WebContents' primary main frame, not a subframe
  // or another tab (e.g. opener).
  const auto& local_token = navigation_handle.GetInitiatorFrameToken();
  if (!local_token) {
    return false;
  }
  content::GlobalRenderFrameHostToken initiator_frame_token(
      navigation_handle.GetInitiatorProcessId(), *local_token);
  if (initiator_frame_token != main_frame_token) {
    return false;
  }

  // The initiator must have a non-opaque origin matching the currently
  // committed document, guarding against sandboxed origins, RenderFrameHost
  // reuse, and history navigations.
  const auto& initiator_origin = navigation_handle.GetInitiatorOrigin();
  return initiator_origin && !initiator_origin->opaque() &&
         initiator_origin->IsSameOriginWith(current_origin);
}

const std::map<std::string, std::vector<GURL>>& GetAllowedReferrerUrls() {
  // TODO(https://github.com/brave/brave-browser/issues/48713): This is a case
  // of `-Wexit-time-destructors` violation and `[[clang::no_destroy]]` has been
  // added in the meantime to fix the build error. Remove this attribute and
  // provide a proper fix.
  [[clang::no_destroy]] static const auto kAllowedReferrerUrls{[] {
    const GURL gate3_url = brave_domains::GetGate3URL();
    std::map<std::string, std::vector<GURL>> allowed_urls{
        {"bitflyer",
         {
             GURL(BUILDFLAG(BITFLYER_PRODUCTION_URL)),
             GURL(BUILDFLAG(BITFLYER_SANDBOX_URL)),
             gate3_url,
         }},
        {"uphold",
         {
             GURL(BUILDFLAG(UPHOLD_PRODUCTION_OAUTH_URL)),
             GURL(BUILDFLAG(UPHOLD_SANDBOX_OAUTH_URL)),
             gate3_url,
         }},
        {"zebpay",
         {
             GURL(BUILDFLAG(ZEBPAY_PRODUCTION_OAUTH_URL)),
             GURL(BUILDFLAG(ZEBPAY_SANDBOX_OAUTH_URL)),
             gate3_url,
         }}};

    for (const auto& [wallet_provider, urls] : allowed_urls) {
      DCHECK(std::ranges::none_of(
          urls,
          [](const GURL& url) { return !url.is_valid() || !url.has_host(); }))
          << wallet_provider << " has malformed referrer URL(s)!";
    }

    return allowed_urls;
  }()};
  return kAllowedReferrerUrls;
}

bool IsAllowedProviderUrl(const GURL& url,
                          const std::vector<GURL>& allowed_urls) {
  if (!url.is_valid() || !url.SchemeIs(url::kHttpsScheme)) {
    return false;
  }
  return std::ranges::any_of(
      allowed_urls, [&](std::string_view host) { return url.DomainIs(host); },
      &GURL::host);
}

bool IsAllowedReferrerUrl(const GURL& url) {
  return std::ranges::any_of(GetAllowedReferrerUrls(), [&](const auto& entry) {
    return IsAllowedProviderUrl(url, entry.second);
  });
}

bool IsValidWalletProviderRedirect(
    const GURL& current_url,
    base::span<const GURL> redirect_chain,
    const GURL& transformed_url,
    const std::map<std::string, std::vector<GURL>>& allowed_referrer_urls) {
  if (!transformed_url.is_valid()) {
    return false;
  }

  const auto path_segments =
      base::SplitStringPiece(transformed_url.path(), "/", base::TRIM_WHITESPACE,
                             base::SPLIT_WANT_NONEMPTY);

  // The path must have the form `/<provider>/authorization`.
  if (path_segments.size() != 2 || path_segments[1] != "authorization") {
    return false;
  }

  const std::string wallet_provider(path_segments[0]);
  auto it = allowed_referrer_urls.find(wallet_provider);
  if (it == allowed_referrer_urls.end()) {
    return false;
  }
  const auto& allowed_urls = it->second;

  // The currently committed URL must be HTTPS and in the allow list for this
  // provider.
  if (!IsAllowedProviderUrl(current_url, allowed_urls)) {
    return false;
  }

  // Every intermediate hop before the final `rewards://` URL must also be HTTPS
  // and in the allow list for this provider.
  if (redirect_chain.size() > 1) {
    const auto intermediate_hops =
        redirect_chain.first(redirect_chain.size() - 1);
    if (!std::ranges::all_of(intermediate_hops, [&](const GURL& hop_url) {
          return IsAllowedProviderUrl(hop_url, allowed_urls);
        })) {
      return false;
    }
  }

  return true;
}

GURL TransformUrl(const GURL& url) {
  DCHECK(url.is_valid());

  return GURL(base::StrCat(
      {"chrome", url::kStandardSchemeSeparator, "rewards/", url.host(), "/",
       base::TrimString(url.path(), "/", base::TrimPositions::TRIM_LEADING),
       url.has_query() ? "?" + base::EscapeExternalHandlerValue(url.query())
                       : ""}));
}

void MaybeLoadRewardsURL(const GURL& current_url,
                         base::span<const GURL> redirect_chain,
                         const GURL& redirect_url,
                         WebContents* web_contents) {
  CHECK(web_contents);

  if (const auto transformed_url = TransformUrl(redirect_url);
      IsValidWalletProviderRedirect(current_url, redirect_chain,
                                    transformed_url,
                                    GetAllowedReferrerUrls())) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(
                       [](base::WeakPtr<WebContents> web_contents,
                          const GURL& transformed_url) {
                         if (!web_contents) {
                           return;
                         }
                         web_contents->GetController().LoadURL(
                             transformed_url, content::Referrer(),
                             ui::PAGE_TRANSITION_AUTO_TOPLEVEL, "");
                       },
                       web_contents->GetWeakPtr(), transformed_url));
  }
}

}  // namespace

// static
void RewardsProtocolNavigationThrottle::MaybeCreateAndAdd(
    content::NavigationThrottleRegistry& registry) {
  auto& navigation_handle = registry.GetNavigationHandle();

  // Ignore subframes and non-primary frame trees (e.g. prerender, fenced
  // frames).
  if (!navigation_handle.IsInPrimaryMainFrame()) {
    return;
  }

  // Ignore inner WebContents.
  auto* web_contents = navigation_handle.GetWebContents();
  if (!web_contents || web_contents->GetOuterWebContents()) {
    return;
  }

  auto* pref_service =
      user_prefs::UserPrefs::Get(web_contents->GetBrowserContext());
  if (!pref_service->GetBoolean(brave_rewards::prefs::kEnabled)) {
    return;
  }

  // Only attach when the primary main frame is on an allowlisted HTTPS origin
  // and initiated the navigation itself.
  auto* main_frame = web_contents->GetPrimaryMainFrame();
  if (!main_frame || !IsAllowedReferrerUrl(main_frame->GetLastCommittedURL()) ||
      !IsInitiatedByMainFrame(navigation_handle,
                              main_frame->GetGlobalFrameToken(),
                              main_frame->GetLastCommittedOrigin())) {
    return;
  }

  registry.AddThrottle(
      std::make_unique<RewardsProtocolNavigationThrottle>(registry));
}

RewardsProtocolNavigationThrottle::RewardsProtocolNavigationThrottle(
    content::NavigationThrottleRegistry& registry)
    : NavigationThrottle(registry) {}

RewardsProtocolNavigationThrottle::~RewardsProtocolNavigationThrottle() =
    default;

NavigationThrottle::ThrottleCheckResult
RewardsProtocolNavigationThrottle::WillStartRequest() {
  return MaybeRedirect();
}

NavigationThrottle::ThrottleCheckResult
RewardsProtocolNavigationThrottle::WillRedirectRequest() {
  return MaybeRedirect();
}

NavigationThrottle::ThrottleCheckResult
RewardsProtocolNavigationThrottle::MaybeRedirect() {
  WebContents* web_contents = navigation_handle()->GetWebContents();
  if (!web_contents) {
    return NavigationThrottle::PROCEED;
  }

  GURL original_url = navigation_handle()->GetURL();
  if (!original_url.SchemeIs("rewards")) {
    return NavigationThrottle::PROCEED;
  }

  if (auto* main_frame = web_contents->GetPrimaryMainFrame()) {
    MaybeLoadRewardsURL(main_frame->GetLastCommittedURL(),
                        navigation_handle()->GetRedirectChain(), original_url,
                        web_contents);
  }

  return NavigationThrottle::CANCEL;
}

const char* RewardsProtocolNavigationThrottle::GetNameForLogging() {
  return "RewardsProtocolNavigationThrottle";
}

}  // namespace brave_rewards
