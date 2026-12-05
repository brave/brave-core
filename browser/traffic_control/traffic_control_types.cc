// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/traffic_control/traffic_control_types.h"

#include <utility>
#include <vector>

#include "content/public/browser/navigation_handle.h"
#include "net/base/url_util.h"
#include "ui/base/page_transition_types.h"

namespace traffic_control {

namespace {

std::optional<url::Origin> ComputeEffectiveInitiatorOrigin(
    content::NavigationHandle& handle,
    const GURL& reroute_url,
    bool replayed_from_start) {
  std::optional<url::Origin> initiator_origin = handle.GetInitiatorOrigin();
  if (!initiator_origin.has_value()) {
    // Renderer-initiated navigations must carry an initiator origin so
    // NavigationControllerImpl invariants hold and Sec-Fetch-Site is not
    // upgraded to "none".
    return handle.IsRendererInitiated() ? std::make_optional(url::Origin())
                                        : std::nullopt;
  }

  // When replaying from the start of a server redirect chain, the new request
  // traverses the same redirect hops and naturally computes Sec-Fetch-Site.
  // When reopening the destination URL directly, skipped redirect hops are no
  // longer in the new URLRequest's url_chain; preserve the strictest
  // Sec-Fetch-Site relation observed across the original chain so a cross-site
  // or same-site redirect is never upgraded to same-origin.
  if (replayed_from_start || !handle.WasServerRedirect()) {
    return initiator_origin;
  }

  const std::vector<GURL>& chain = handle.GetRedirectChain();
  const size_t start_index =
      (handle.GetPageTransition() & ui::PAGE_TRANSITION_CLIENT_REDIRECT) ? 1
                                                                         : 0;
  net::OriginRelation worst_relation =
      net::GetOriginRelation(reroute_url, *initiator_origin);
  GURL same_site_hop;
  for (size_t i = start_index; i < chain.size(); ++i) {
    const net::OriginRelation hop_relation =
        net::GetOriginRelation(chain[i], *initiator_origin);
    if (hop_relation > worst_relation) {
      worst_relation = hop_relation;
    }
    if (hop_relation == net::OriginRelation::kSameSite &&
        !same_site_hop.is_valid()) {
      same_site_hop = chain[i];
    }
  }

  const net::OriginRelation rerouted_relation =
      net::GetOriginRelation(reroute_url, *initiator_origin);
  if (worst_relation <= rerouted_relation) {
    return initiator_origin;
  }

  if (worst_relation == net::OriginRelation::kCrossSite) {
    return url::Origin();
  }
  if (worst_relation == net::OriginRelation::kSameSite &&
      same_site_hop.is_valid()) {
    return url::Origin::Create(same_site_hop);
  }
  return url::Origin();
}

}  // namespace

NavigationIntent::NavigationIntent(content::NavigationHandle& handle,
                                   const GURL& url,
                                   bool replayed_from_start,
                                   mojom::TargetPtr target,
                                   size_t reroute_count)
    : url(url),
      target(std::move(target)),
      initiator_origin(
          ComputeEffectiveInitiatorOrigin(handle, url, replayed_from_start)),
      page_transition(handle.GetPageTransition()),
      is_renderer_initiated(handle.IsRendererInitiated()),
      user_gesture(handle.HasUserGesture()),
      reroute_count(reroute_count) {}

NavigationIntent::NavigationIntent(NavigationIntent&&) noexcept = default;
NavigationIntent& NavigationIntent::operator=(NavigationIntent&&) noexcept =
    default;
NavigationIntent::~NavigationIntent() = default;

}  // namespace traffic_control
