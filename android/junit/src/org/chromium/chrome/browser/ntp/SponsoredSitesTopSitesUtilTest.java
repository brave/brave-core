/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.ntp;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertTrue;

import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.annotation.Config;

import org.chromium.base.test.BaseRobolectricTestRunner;
import org.chromium.url.GURL;

import java.util.List;

@RunWith(BaseRobolectricTestRunner.class)
@Config(manifest = Config.NONE)
public class SponsoredSitesTopSitesUtilTest {
    @Test
    public void matchesSponsoredSiteWithSameHostAsTopSite() {
        SponsoredSite sponsoredSite = createSponsoredSite("https://foo.com");

        List<SponsoredSite> matchingSponsoredSites =
                SponsoredSitesTopSitesUtil.sponsoredSitesMatchingTopSites(
                        List.of(new GURL("https://foo.com/bar")), List.of(sponsoredSite));

        assertEquals(List.of(sponsoredSite), matchingSponsoredSites);
    }

    @Test
    public void doesNotMatchSponsoredSiteWithoutGenuineVisit() {
        SponsoredSite sponsoredSite =
                createSponsoredSite("https://foo.com", /* hasGenuineVisit= */ false);

        List<SponsoredSite> matchingSponsoredSites =
                SponsoredSitesTopSitesUtil.sponsoredSitesMatchingTopSites(
                        List.of(new GURL("https://foo.com")), List.of(sponsoredSite));

        assertTrue(matchingSponsoredSites.isEmpty());
    }

    @Test
    public void matchesTopSiteWithWwwPrefix() {
        SponsoredSite sponsoredSite = createSponsoredSite("https://foo.com");

        List<SponsoredSite> matchingSponsoredSites =
                SponsoredSitesTopSitesUtil.sponsoredSitesMatchingTopSites(
                        List.of(new GURL("https://www.foo.com")), List.of(sponsoredSite));

        assertEquals(List.of(sponsoredSite), matchingSponsoredSites);
    }

    @Test
    public void matchesSponsoredSiteWithWwwPrefix() {
        SponsoredSite sponsoredSite = createSponsoredSite("https://www.foo.com");

        List<SponsoredSite> matchingSponsoredSites =
                SponsoredSitesTopSitesUtil.sponsoredSitesMatchingTopSites(
                        List.of(new GURL("https://foo.com")), List.of(sponsoredSite));

        assertEquals(List.of(sponsoredSite), matchingSponsoredSites);
    }

    @Test
    public void doesNotMatchSubdomain() {
        SponsoredSite sponsoredSite = createSponsoredSite("https://foo.com");

        List<SponsoredSite> matchingSponsoredSites =
                SponsoredSitesTopSitesUtil.sponsoredSitesMatchingTopSites(
                        List.of(new GURL("https://news.foo.com")), List.of(sponsoredSite));

        assertTrue(matchingSponsoredSites.isEmpty());
    }

    @Test
    public void matchesIgnoringSchemePortAndHostCase() {
        SponsoredSite sponsoredSite = createSponsoredSite("https://foo.com");

        List<SponsoredSite> matchingSponsoredSites =
                SponsoredSitesTopSitesUtil.sponsoredSitesMatchingTopSites(
                        List.of(new GURL("http://FOO.com:8080")), List.of(sponsoredSite));

        assertEquals(List.of(sponsoredSite), matchingSponsoredSites);
    }

    @Test
    public void matchesSponsoredSiteOnceWhenItMatchesMultipleTopSites() {
        SponsoredSite sponsoredSite = createSponsoredSite("https://foo.com");

        List<SponsoredSite> matchingSponsoredSites =
                SponsoredSitesTopSitesUtil.sponsoredSitesMatchingTopSites(
                        List.of(new GURL("https://foo.com"), new GURL("https://www.foo.com")),
                        List.of(sponsoredSite));

        assertEquals(List.of(sponsoredSite), matchingSponsoredSites);
    }

    @Test
    public void doesNotMatchSponsoredSiteWithInvalidUrl() {
        SponsoredSite sponsoredSite = createSponsoredSite("invalid");

        List<SponsoredSite> matchingSponsoredSites =
                SponsoredSitesTopSitesUtil.sponsoredSitesMatchingTopSites(
                        List.of(new GURL("https://foo.com")), List.of(sponsoredSite));

        assertTrue(matchingSponsoredSites.isEmpty());
    }

    @Test
    public void doesNotMatchInvalidTopSite() {
        SponsoredSite sponsoredSite = createSponsoredSite("https://foo.com");

        List<SponsoredSite> matchingSponsoredSites =
                SponsoredSitesTopSitesUtil.sponsoredSitesMatchingTopSites(
                        List.of(new GURL("invalid")), List.of(sponsoredSite));

        assertTrue(matchingSponsoredSites.isEmpty());
    }

    @Test
    public void doesNotMatchSponsoredSiteWithoutHost() {
        SponsoredSite sponsoredSite = createSponsoredSite("file:///foo");

        List<SponsoredSite> matchingSponsoredSites =
                SponsoredSitesTopSitesUtil.sponsoredSitesMatchingTopSites(
                        List.of(new GURL("file:///bar")), List.of(sponsoredSite));

        assertTrue(matchingSponsoredSites.isEmpty());
    }

    @Test
    public void doesNotMatchWhenThereAreNoTopSites() {
        List<SponsoredSite> matchingSponsoredSites =
                SponsoredSitesTopSitesUtil.sponsoredSitesMatchingTopSites(
                        List.of(), List.of(createSponsoredSite("https://foo.com")));

        assertTrue(matchingSponsoredSites.isEmpty());
    }

    @Test
    public void keepsSponsoredSitesOrder() {
        SponsoredSite fooSponsoredSite = createSponsoredSite("https://foo.com");
        SponsoredSite barSponsoredSite = createSponsoredSite("https://bar.com");

        List<SponsoredSite> matchingSponsoredSites =
                SponsoredSitesTopSitesUtil.sponsoredSitesMatchingTopSites(
                        List.of(new GURL("https://bar.com"), new GURL("https://foo.com")),
                        List.of(fooSponsoredSite, barSponsoredSite));

        assertEquals(List.of(fooSponsoredSite, barSponsoredSite), matchingSponsoredSites);
    }

    @Test
    public void removesTopSitesMatchingSponsoredSites() {
        GURL fooTopSite = new GURL("https://foo.com");
        GURL barTopSite = new GURL("https://bar.com");
        GURL bazTopSite = new GURL("https://www.baz.com");

        List<GURL> topSites =
                SponsoredSitesTopSitesUtil.topSitesWithoutSponsoredSiteDuplicates(
                        List.of(fooTopSite, barTopSite, bazTopSite),
                        List.of(
                                createSponsoredSite("https://bar.com"),
                                createSponsoredSite("https://baz.com")));

        assertEquals(List.of(fooTopSite), topSites);
    }

    @Test
    public void removesTopSiteWithoutWwwPrefixMatchingSponsoredSiteWithWwwPrefix() {
        GURL topSite = new GURL("https://foo.com");

        List<GURL> topSites =
                SponsoredSitesTopSitesUtil.topSitesWithoutSponsoredSiteDuplicates(
                        List.of(topSite), List.of(createSponsoredSite("https://www.foo.com")));

        assertTrue(topSites.isEmpty());
    }

    @Test
    public void removesTopSiteWithEmptyQuery() {
        GURL topSite = new GURL("https://foo.com/?");

        List<GURL> topSites =
                SponsoredSitesTopSitesUtil.topSitesWithoutSponsoredSiteDuplicates(
                        List.of(topSite), List.of(createSponsoredSite("https://foo.com")));

        assertTrue(topSites.isEmpty());
    }

    @Test
    public void keepsTopSitesWhenThereAreNoSponsoredSites() {
        GURL topSite = new GURL("https://foo.com");

        List<GURL> topSites =
                SponsoredSitesTopSitesUtil.topSitesWithoutSponsoredSiteDuplicates(
                        List.of(topSite), List.of());

        assertEquals(List.of(topSite), topSites);
    }

    @Test
    public void keepsTopSitesWithQuery() {
        GURL topSite = new GURL("https://foo.com/search?q=bar");

        List<GURL> topSites =
                SponsoredSitesTopSitesUtil.topSitesWithoutSponsoredSiteDuplicates(
                        List.of(topSite), List.of(createSponsoredSite("https://foo.com")));

        assertEquals(List.of(topSite), topSites);
    }

    @Test
    public void keepsTopSitesOrder() {
        GURL fooTopSite = new GURL("https://foo.com");
        GURL barTopSite = new GURL("https://bar.com");
        GURL bazTopSite = new GURL("https://baz.com");

        List<GURL> topSites =
                SponsoredSitesTopSitesUtil.topSitesWithoutSponsoredSiteDuplicates(
                        List.of(fooTopSite, barTopSite, bazTopSite),
                        List.of(createSponsoredSite("https://bar.com")));

        assertEquals(List.of(fooTopSite, bazTopSite), topSites);
    }

    @Test
    public void keepsTopSitesWhenSponsoredSiteHasInvalidUrl() {
        GURL topSite = new GURL("https://foo.com");

        List<GURL> topSites =
                SponsoredSitesTopSitesUtil.topSitesWithoutSponsoredSiteDuplicates(
                        List.of(topSite), List.of(createSponsoredSite("invalid")));

        assertEquals(List.of(topSite), topSites);
    }

    @Test
    public void keepsInvalidTopSites() {
        GURL topSite = new GURL("invalid");

        List<GURL> topSites =
                SponsoredSitesTopSitesUtil.topSitesWithoutSponsoredSiteDuplicates(
                        List.of(topSite), List.of(createSponsoredSite("https://foo.com")));

        assertEquals(List.of(topSite), topSites);
    }

    private static SponsoredSite createSponsoredSite(String targetUrl) {
        return createSponsoredSite(targetUrl, /* hasGenuineVisit= */ true);
    }

    private static SponsoredSite createSponsoredSite(String targetUrl, boolean hasGenuineVisit) {
        return new SponsoredSite(
                "Foo", "Sponsored", new GURL(targetUrl), "/foo.webp", hasGenuineVisit);
    }
}
