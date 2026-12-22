// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_NTP_BACKGROUND_IMAGES_BROWSER_SPONSORED_CONTENT_SITE_SPONSORED_SITES_TOP_SITES_UTIL_H_
#define BRAVE_COMPONENTS_NTP_BACKGROUND_IMAGES_BROWSER_SPONSORED_CONTENT_SITE_SPONSORED_SITES_TOP_SITES_UTIL_H_

#include <vector>

#include "brave/components/ntp_background_images/browser/mojom/ntp_background_images.mojom.h"
#include "url/gurl.h"

namespace ntp_background_images {

struct TopSitesSponsoredSite {
  TopSitesSponsoredSite(mojom::SponsoredSitePtr sponsored_site,
                        std::vector<GURL> replaced_top_sites);

  TopSitesSponsoredSite(const TopSitesSponsoredSite&) = delete;
  TopSitesSponsoredSite& operator=(const TopSitesSponsoredSite&) = delete;

  TopSitesSponsoredSite(TopSitesSponsoredSite&&) noexcept;
  TopSitesSponsoredSite& operator=(TopSitesSponsoredSite&&) noexcept;

  ~TopSitesSponsoredSite();

  mojom::SponsoredSitePtr sponsored_site;
  std::vector<GURL> replaced_top_sites;
};

// Returns the `sponsored_sites` the user has genuinely visited whose advertiser
// host, ignoring a leading "www.", matches the host of one of `top_sites`,
// preserving `sponsored_sites` order, each with the `top_sites` it replaces.
// Top sites with a non-empty query count as a match but are not replaced. A
// top site can be replaced by more than one sponsored site.
std::vector<TopSitesSponsoredSite> GetSponsoredSitesForTopSites(
    std::vector<mojom::SponsoredSitePtr> sponsored_sites,
    const std::vector<GURL>& top_sites);

}  // namespace ntp_background_images

#endif  // BRAVE_COMPONENTS_NTP_BACKGROUND_IMAGES_BROWSER_SPONSORED_CONTENT_SITE_SPONSORED_SITES_TOP_SITES_UTIL_H_
