/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.ntp_background_images;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertNotNull;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertTrue;

import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.annotation.Config;
import org.robolectric.shadows.ShadowLooper;

import org.chromium.base.test.BaseRobolectricTestRunner;
import org.chromium.chrome.browser.ntp.SponsoredSite;
import org.chromium.url.GURL;

import java.util.List;
import java.util.concurrent.atomic.AtomicInteger;
import java.util.concurrent.atomic.AtomicReference;

@RunWith(BaseRobolectricTestRunner.class)
@Config(manifest = Config.NONE)
public class NTPBackgroundImagesBridgeTest {
    @Test
    public void returnsNoSponsoredSitesWhenNativeBridgeIsUnavailable() {
        NTPBackgroundImagesBridge ntpBackgroundImagesBridge =
                new NTPBackgroundImagesBridge(/* nativeNTPBackgroundImagesBridge= */ 0);
        AtomicReference<List<SponsoredSite>> sponsoredSites = new AtomicReference<>();

        ntpBackgroundImagesBridge.getSponsoredSitesForTopSites(
                List.of(new GURL("https://foo.com")), sponsoredSites::set);
        assertNull(sponsoredSites.get());
        ShadowLooper.idleMainLooper();

        assertNotNull(sponsoredSites.get());
        assertTrue(sponsoredSites.get().isEmpty());
    }

    @Test
    public void notifiesObserversWhenSponsoredSitesAreUpdated() {
        NTPBackgroundImagesBridge ntpBackgroundImagesBridge =
                new NTPBackgroundImagesBridge(/* nativeNTPBackgroundImagesBridge= */ 0);
        AtomicInteger sponsoredSitesUpdatedCount = new AtomicInteger();
        ntpBackgroundImagesBridge.addObserver(
                new NTPBackgroundImagesBridge.NTPBackgroundImageServiceObserver() {
                    @Override
                    public void onUpdated() {}

                    @Override
                    public void onSponsoredSitesUpdated() {
                        sponsoredSitesUpdatedCount.incrementAndGet();
                    }
                });
        ntpBackgroundImagesBridge.addObserver(
                new NTPBackgroundImagesBridge.NTPBackgroundImageServiceObserver() {
                    @Override
                    public void onUpdated() {}
                });

        ntpBackgroundImagesBridge.onSponsoredSitesUpdated();

        assertEquals(1, sponsoredSitesUpdatedCount.get());
    }
}
