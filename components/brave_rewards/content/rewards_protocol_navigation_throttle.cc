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
#include "base/logging.h"
#include "base/strings/escape.h"
#include "base/strings/strcat.h"
#include "brave/components/brave_domains/urls.h"
#include "brave/components/brave_rewards/core/buildflags/endpoint_buildflags.h"
#include "brave/components/brave_rewards/core/pref_names.h"
#include "components/prefs/pref_service.h"
#include "components/user_prefs/user_prefs.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/global_routing_id.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/navigation_throttle.h"
#include "content/public/browser/page_navigator.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/common/referrer.h"
#include "net/base/url_util.h"
#include "ui/base/page_transition_types.h"
#include "url/gurl.h"
#include "url/origin.h"
#include "url/third_party/mozilla/url_parse.h"
#include "url/url_canon.h"

using content::NavigationHandle;
using content::NavigationThrottle;
using content::WebContents;

namespace brave_rewards {

namespace {

// Returns the last committed URL of the primary main frame if the navigation
// was initiated by that frame's current document, otherwise an empty URL.
GURL GetMainFrameInitiatorUrl(NavigationHandle& navigation_handle) {
  const auto& initiator_frame_token =
      navigation_handle.GetInitiatorFrameToken();
  const auto& initiator_origin = navigation_handle.GetInitiatorOrigin();
  if (!navigation_handle.IsRendererInitiated() || !initiator_frame_token ||
      !initiator_origin) {
    return GURL();
  }

  content::RenderFrameHost* main_frame =
      navigation_handle.GetWebContents()->GetPrimaryMainFrame();
  if (content::GlobalRenderFrameHostToken(
          navigation_handle.GetInitiatorProcessId(), *initiator_frame_token) !=
          main_frame->GetGlobalFrameToken() ||
      !initiator_origin->IsSameOriginWith(
          main_frame->GetLastCommittedOrigin())) {
    return GURL();
  }

  return main_frame->GetLastCommittedURL();
}

}  // namespace

// static
void RewardsProtocolNavigationThrottle::MaybeCreateAndAdd(
    content::NavigationThrottleRegistry& registry,
    RewardsService* rewards_service) {
  if (!rewards_service) {
    return;
  }

  auto* pref_service = user_prefs::UserPrefs::Get(
      registry.GetNavigationHandle().GetWebContents()->GetBrowserContext());
  if (!pref_service->GetBoolean(brave_rewards::prefs::kEnabled)) {
    return;
  }

  registry.AddThrottle(
      std::make_unique<RewardsProtocolNavigationThrottle>(registry));
}

RewardsProtocolNavigationThrottle::RewardsProtocolNavigationThrottle(
    content::NavigationThrottleRegistry& registry)
    : NavigationThrottle(registry),
      initiator_url_(GetMainFrameInitiatorUrl(registry.GetNavigationHandle())) {
}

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

bool IsValidWalletProviderRedirect(
    const GURL& referrer_url,
    const GURL& redirect_url,
    const std::map<std::string, std::vector<GURL>>& allowed_referrer_urls) {
  if (!referrer_url.is_valid() || !referrer_url.SchemeIs(url::kHttpsScheme) ||
      !redirect_url.is_valid()) {
    LOG(ERROR) << "Input validation failed!";
    return false;
  }

  // Only allow the OAuth callback route of an allowlisted provider,
  // `/<provider>/authorization`. `redirect_url` comes from TransformUrl(), so
  // its path is canonical and has no trailing slash.
  const std::vector<GURL>* allowed_urls = nullptr;
  for (const auto& [provider, urls] : allowed_referrer_urls) {
    if (redirect_url.path() ==
        base::StrCat({"/", provider, "/authorization"})) {
      allowed_urls = &urls;
      break;
    }
  }
  if (!allowed_urls) {
    return false;
  }

  if (std::ranges::none_of(
          *allowed_urls,
          [&](std::string_view host_piece) {
            return referrer_url.DomainIs(host_piece);
          },
          &GURL::host)) {
    LOG(ERROR) << referrer_url.host() << " was trying to redirect to "
               << redirect_url.scheme() << "://" << redirect_url.host()
               << redirect_url.path() << ", but it's not allowed.";
    return false;
  }

  return true;
}

GURL TransformUrl(const GURL& url) {
  DCHECK(url.is_valid());

  // `rewards:` is not a standard scheme, so GURL does not canonicalize its host
  // and path the way it does for standard URLs. Canonicalize them explicitly
  // before building the Rewards page URL, so the host is normalized (e.g.
  // lowercased) and dot segments are resolved within the callback path rather
  // than after the provider has been prepended.
  url::CanonHostInfo host_info;
  const std::string host = net::CanonicalizeHost(url.host(), &host_info);
  url::RawCanonOutputT<char> path_output;
  url::Component path;
  if (host.empty() ||
      !url::CanonicalizePath(url.path(), url::CanonMode::kSpecialURL,
                             &path_output, &path)) {
    return GURL();
  }

  // Canonicalization keeps a trailing slash, so drop a single one to give
  // `/<provider>/authorization/` the same path as `/<provider>/authorization`.
  std::string_view canonical_path =
      path_output.view().substr(path.begin, path.len);
  if (canonical_path.size() > 1 && canonical_path.ends_with('/')) {
    canonical_path.remove_suffix(1);
  }

  // The canonical path always starts with `/`, so it is appended as is.
  return GURL(base::StrCat(
      {"chrome", url::kStandardSchemeSeparator, "rewards/", host,
       canonical_path,
       url.has_query() ? "?" + base::EscapeExternalHandlerValue(url.query())
                       : ""}));
}

void MaybeLoadRewardsURL(const GURL& initiator_url,
                         base::span<const GURL> redirect_chain,
                         const GURL& redirect_url,
                         WebContents* web_contents) {
  if (!web_contents) {
    return;
  }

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

  const auto transformed_url = TransformUrl(redirect_url);

  // The page that initiated the navigation must be an allowlisted host for the
  // wallet provider. `initiator_url` is empty if the navigation was not
  // initiated by the primary main frame, which fails this check.
  if (!IsValidWalletProviderRedirect(initiator_url, transformed_url,
                                     kAllowedReferrerUrls)) {
    return;
  }

  // So must every server redirect hop before the `rewards://` URL, which is the
  // last entry in `redirect_chain`.
  if (!std::ranges::all_of(redirect_chain.first(redirect_chain.size() - 1),
                           [&](const GURL& hop_url) {
                             return IsValidWalletProviderRedirect(
                                 hop_url, transformed_url,
                                 kAllowedReferrerUrls);
                           })) {
    return;
  }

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

NavigationThrottle::ThrottleCheckResult
RewardsProtocolNavigationThrottle::MaybeRedirect() {
  WebContents* web_contents = navigation_handle()->GetWebContents();
  if (!web_contents || !navigation_handle()->IsInPrimaryMainFrame()) {
    return NavigationThrottle::PROCEED;
  }

  GURL original_url = navigation_handle()->GetURL();
  if (original_url.SchemeIs("rewards")) {
    MaybeLoadRewardsURL(initiator_url_, navigation_handle()->GetRedirectChain(),
                        original_url, web_contents);
    return NavigationThrottle::CANCEL;
  }

  return NavigationThrottle::PROCEED;
}

const char* RewardsProtocolNavigationThrottle::GetNameForLogging() {
  return "RewardsProtocolNavigationThrottle";
}

}  // namespace brave_rewards
