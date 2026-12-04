/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.ntp;

import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;
import org.chromium.url.GURL;

import java.util.ArrayList;
import java.util.List;

@NullMarked
public final class SponsoredSitesTopSitesUtil {
    private static final String WWW_PREFIX = "www.";

    private SponsoredSitesTopSitesUtil() {}

    /**
     * Returns the {@code sponsoredSites} the user has genuinely visited whose advertiser host,
     * ignoring a leading "www.", matches the host of one of {@code topSites}. Keeps the order of
     * {@code sponsoredSites}.
     */
    public static List<SponsoredSite> sponsoredSitesMatchingTopSites(
            List<GURL> topSites, List<SponsoredSite> sponsoredSites) {
        List<SponsoredSite> matchingSponsoredSites = new ArrayList<>();
        for (SponsoredSite sponsoredSite : sponsoredSites) {
            if (!sponsoredSite.hasGenuineVisit()) continue;

            String advertiserDomain = getAdvertiserDomain(sponsoredSite);
            if (advertiserDomain == null) continue;

            for (GURL topSite : topSites) {
                if (matchesAdvertiserDomain(topSite, advertiserDomain)) {
                    matchingSponsoredSites.add(sponsoredSite);
                    break;
                }
            }
        }
        return matchingSponsoredSites;
    }

    /**
     * Returns {@code topSites} without those whose host, ignoring a leading "www.", matches an
     * advertiser host of {@code sponsoredSites}. Top sites with a query string are always kept.
     * Keeps the order of {@code topSites}. {@code sponsoredSites} must be the result of {@link
     * #sponsoredSitesMatchingTopSites}.
     */
    public static List<GURL> topSitesWithoutSponsoredSiteDuplicates(
            List<GURL> topSites, List<SponsoredSite> sponsoredSites) {
        List<String> advertiserDomains = new ArrayList<>();
        for (SponsoredSite sponsoredSite : sponsoredSites) {
            String advertiserDomain = getAdvertiserDomain(sponsoredSite);
            if (advertiserDomain != null) {
                advertiserDomains.add(advertiserDomain);
            }
        }

        List<GURL> deduplicatedTopSites = new ArrayList<>();
        for (GURL topSite : topSites) {
            if (urlHasSearch(topSite) || !matchesAnyAdvertiserDomain(topSite, advertiserDomains)) {
                deduplicatedTopSites.add(topSite);
            }
        }
        return deduplicatedTopSites;
    }

    private static @Nullable String getAdvertiserDomain(SponsoredSite sponsoredSite) {
        GURL targetUrl = sponsoredSite.getTargetUrl();
        if (!targetUrl.isValid() || targetUrl.getHost().isEmpty()) return null;

        String host = targetUrl.getHost();
        return host.startsWith(WWW_PREFIX) ? host.substring(WWW_PREFIX.length()) : host;
    }

    private static boolean matchesAnyAdvertiserDomain(
            GURL topSite, List<String> advertiserDomains) {
        for (String advertiserDomain : advertiserDomains) {
            if (matchesAdvertiserDomain(topSite, advertiserDomain)) return true;
        }
        return false;
    }

    private static boolean matchesAdvertiserDomain(GURL topSite, String advertiserDomain) {
        if (!topSite.isValid()) return false;

        String host = topSite.getHost();
        return host.equals(advertiserDomain) || host.equals(WWW_PREFIX + advertiserDomain);
    }

    private static boolean urlHasSearch(GURL url) {
        return url.isValid() && !url.getQuery().isEmpty();
    }
}
