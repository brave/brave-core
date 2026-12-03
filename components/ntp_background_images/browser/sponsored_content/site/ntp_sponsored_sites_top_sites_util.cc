/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/ntp_background_images/browser/sponsored_content/site/ntp_sponsored_sites_top_sites_util.h"

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/strings/strcat.h"
#include "brave/components/ntp_background_images/browser/mojom/ntp_background_images.mojom.h"
#include "url/gurl.h"

namespace ntp_background_images {

namespace {

constexpr std::string_view kWwwPrefix = "www.";

std::optional<std::string> MaybeGetAdvertiserDomain(
    const mojom::SponsoredSite& sponsored_site) {
  const GURL target_url(sponsored_site.target_url);
  if (!target_url.is_valid() || !target_url.has_host()) {
    return std::nullopt;
  }

  std::string_view host = target_url.host();
  if (host.starts_with(kWwwPrefix)) {
    host.remove_prefix(kWwwPrefix.size());
  }
  return std::string(host);
}

bool MatchesAdvertiserDomain(const GURL& top_site,
                             std::string_view advertiser_domain) {
  if (!top_site.is_valid()) {
    return false;
  }

  std::string_view host = top_site.host();
  return host == advertiser_domain ||
         host == base::StrCat({kWwwPrefix, advertiser_domain});
}

bool UrlHasSearch(const GURL& url) {
  return url.is_valid() && !url.query().empty();
}

}  // namespace

std::vector<mojom::SponsoredSitePtr> SponsoredSitesMatchingTopSites(
    const std::vector<GURL>& top_sites,
    const std::vector<mojom::SponsoredSitePtr>& sponsored_sites) {
  std::vector<mojom::SponsoredSitePtr> matching_sponsored_sites;
  for (const auto& sponsored_site : sponsored_sites) {
    if (!sponsored_site->has_genuine_visit) {
      continue;
    }

    std::optional<std::string> advertiser_domain =
        MaybeGetAdvertiserDomain(*sponsored_site);
    if (!advertiser_domain) {
      continue;
    }

    if (std::ranges::any_of(
            top_sites, [&advertiser_domain](const GURL& top_site) {
              return MatchesAdvertiserDomain(top_site, *advertiser_domain);
            })) {
      matching_sponsored_sites.push_back(sponsored_site.Clone());
    }
  }
  return matching_sponsored_sites;
}

std::vector<GURL> TopSitesWithoutSponsoredSiteDuplicates(
    const std::vector<GURL>& top_sites,
    const std::vector<mojom::SponsoredSitePtr>& sponsored_sites) {
  std::vector<std::string> advertiser_domains;
  for (const auto& sponsored_site : sponsored_sites) {
    if (std::optional<std::string> advertiser_domain =
            MaybeGetAdvertiserDomain(*sponsored_site)) {
      advertiser_domains.push_back(*std::move(advertiser_domain));
    }
  }

  std::vector<GURL> deduplicated_top_sites;
  for (const auto& top_site : top_sites) {
    if (UrlHasSearch(top_site) ||
        std::ranges::none_of(advertiser_domains,
                             [&top_site](const std::string& advertiser_domain) {
                               return MatchesAdvertiserDomain(
                                   top_site, advertiser_domain);
                             })) {
      deduplicated_top_sites.push_back(top_site);
    }
  }
  return deduplicated_top_sites;
}

}  // namespace ntp_background_images
