// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_NTP_BACKGROUND_IMAGES_BROWSER_SPONSORED_CONTENT_SITE_SPONSORED_SITES_MATCHING_UTIL_H_
#define BRAVE_COMPONENTS_NTP_BACKGROUND_IMAGES_BROWSER_SPONSORED_CONTENT_SITE_SPONSORED_SITES_MATCHING_UTIL_H_

#include <vector>

#include "base/containers/span.h"
#include "brave/components/ntp_background_images/browser/mojom/ntp_background_images.mojom.h"
#include "url/gurl.h"

namespace ntp_background_images {

struct MatchedSponsoredSite {
  MatchedSponsoredSite(mojom::SponsoredSitePtr sponsored_site,
                       std::vector<GURL> replaced_top_sites);

  MatchedSponsoredSite(const MatchedSponsoredSite&) = delete;
  MatchedSponsoredSite& operator=(const MatchedSponsoredSite&) = delete;

  MatchedSponsoredSite(MatchedSponsoredSite&&) noexcept;
  MatchedSponsoredSite& operator=(MatchedSponsoredSite&&) noexcept;

  ~MatchedSponsoredSite();

  mojom::SponsoredSitePtr sponsored_site;
  std::vector<GURL> replaced_top_sites;
};

// Returns the sponsored sites the user has visited that match at least one of
// `top_sites`, in the same order as `sponsored_sites`. A sponsored site matches
// a top site when their hosts are the same, ignoring a leading "www.". Top
// sites with a non-empty query still count as a match, but they are not
// replaced. A top site may be replaced by more than one sponsored site.
std::vector<MatchedSponsoredSite> GetSponsoredSitesForTopSites(
    std::vector<mojom::SponsoredSitePtr> sponsored_sites,
    base::span<const GURL> top_sites);

}  // namespace ntp_background_images

#endif  // BRAVE_COMPONENTS_NTP_BACKGROUND_IMAGES_BROWSER_SPONSORED_CONTENT_SITE_SPONSORED_SITES_MATCHING_UTIL_H_
