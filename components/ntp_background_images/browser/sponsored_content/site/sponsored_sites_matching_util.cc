// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/ntp_background_images/browser/sponsored_content/site/sponsored_sites_matching_util.h"

#include <optional>
#include <string_view>
#include <utility>

#include "base/strings/string_util.h"

namespace ntp_background_images {

namespace {

constexpr std::string_view kWwwPrefix = "www.";

std::optional<std::string_view> MaybeGetAdvertiserDomain(
    const GURL& target_url) {
  if (!target_url.is_valid() || !target_url.has_host()) {
    return std::nullopt;
  }

  const std::string_view host = target_url.host();
  const std::string_view domain =
      base::RemovePrefix(host, kWwwPrefix).value_or(host);
  if (domain.empty()) {
    return std::nullopt;
  }

  return domain;
}

bool MatchesAdvertiserDomain(const GURL& top_site,
                             std::string_view advertiser_domain) {
  if (!top_site.is_valid()) {
    return false;
  }

  const std::string_view host = top_site.host();
  return host == advertiser_domain ||
         base::RemovePrefix(host, kWwwPrefix) == advertiser_domain;
}

}  // namespace

MatchedSponsoredSite::MatchedSponsoredSite(
    mojom::SponsoredSitePtr sponsored_site,
    std::vector<GURL> replaced_top_sites)
    : sponsored_site(std::move(sponsored_site)),
      replaced_top_sites(std::move(replaced_top_sites)) {}

MatchedSponsoredSite::MatchedSponsoredSite(MatchedSponsoredSite&&) noexcept =
    default;

MatchedSponsoredSite& MatchedSponsoredSite::operator=(
    MatchedSponsoredSite&&) noexcept = default;

MatchedSponsoredSite::~MatchedSponsoredSite() = default;

std::vector<MatchedSponsoredSite> GetSponsoredSitesForTopSites(
    std::vector<mojom::SponsoredSitePtr> sponsored_sites,
    base::span<const GURL> top_sites) {
  std::vector<MatchedSponsoredSite> matched_sponsored_sites;
  for (mojom::SponsoredSitePtr& sponsored_site : sponsored_sites) {
    if (!sponsored_site->has_genuine_visit) {
      continue;
    }

    const GURL target_url(sponsored_site->target_url);
    const std::optional<std::string_view> advertiser_domain =
        MaybeGetAdvertiserDomain(target_url);
    if (!advertiser_domain) {
      continue;
    }

    bool matches_top_site = false;
    std::vector<GURL> replaced_top_sites;
    for (const GURL& top_site : top_sites) {
      if (!MatchesAdvertiserDomain(top_site, *advertiser_domain)) {
        continue;
      }

      matches_top_site = true;
      if (top_site.query().empty()) {
        replaced_top_sites.push_back(top_site);
      }
    }

    if (matches_top_site) {
      matched_sponsored_sites.emplace_back(std::move(sponsored_site),
                                           std::move(replaced_top_sites));
    }
  }
  return matched_sponsored_sites;
}

}  // namespace ntp_background_images
