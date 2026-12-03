/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_NTP_BACKGROUND_IMAGES_BROWSER_SPONSORED_CONTENT_SITE_NTP_SPONSORED_SITES_TOP_SITES_UTIL_H_
#define BRAVE_COMPONENTS_NTP_BACKGROUND_IMAGES_BROWSER_SPONSORED_CONTENT_SITE_NTP_SPONSORED_SITES_TOP_SITES_UTIL_H_

#include <vector>

#include "brave/components/ntp_background_images/browser/mojom/ntp_background_images.mojom-forward.h"

class GURL;

namespace ntp_background_images {

std::vector<mojom::SponsoredSitePtr> SponsoredSitesMatchingTopSites(
    const std::vector<GURL>& top_sites,
    const std::vector<mojom::SponsoredSitePtr>& sponsored_sites);

// `sponsored_sites` must be the result of `SponsoredSitesMatchingTopSites`.
std::vector<GURL> TopSitesWithoutSponsoredSiteDuplicates(
    const std::vector<GURL>& top_sites,
    const std::vector<mojom::SponsoredSitePtr>& sponsored_sites);

}  // namespace ntp_background_images

#endif  // BRAVE_COMPONENTS_NTP_BACKGROUND_IMAGES_BROWSER_SPONSORED_CONTENT_SITE_NTP_SPONSORED_SITES_TOP_SITES_UTIL_H_
