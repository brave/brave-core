/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.ntp;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertTrue;

import android.content.res.Resources;
import android.graphics.Color;
import android.view.ViewGroup;
import android.widget.TextView;

import org.junit.After;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.annotation.Config;

import org.chromium.base.ContextUtils;
import org.chromium.base.test.BaseRobolectricTestRunner;
import org.chromium.components.browser_ui.widget.R;
import org.chromium.components.browser_ui.widget.tile.TileView;
import org.chromium.url.GURL;

import java.util.concurrent.atomic.AtomicBoolean;

@RunWith(BaseRobolectricTestRunner.class)
@Config(manifest = Config.NONE)
public class SponsoredSiteTileViewBinderTest {
    private static final String NONEXISTENT_IMAGE_PATH = "/nonexistent/foo.webp";

    @After
    public void tearDown() {
        SponsoredSiteTileViewBinder.clearIconCacheForTesting();
    }

    @Test
    public void contentDescriptionIncludesAdDisclosureWhenAdDisclosureIsSet() {
        SponsoredSite sponsoredSite = createSponsoredSite(/* adDisclosure= */ "Sponsored");

        assertEquals(
                "Foo, Sponsored",
                SponsoredSiteTileViewBinder.getContentDescription(
                        ContextUtils.getApplicationContext(), sponsoredSite));
    }

    @Test
    public void contentDescriptionIsTitleWhenAdDisclosureIsEmpty() {
        SponsoredSite sponsoredSite = createSponsoredSite(/* adDisclosure= */ "");

        assertEquals(
                "Foo",
                SponsoredSiteTileViewBinder.getContentDescription(
                        ContextUtils.getApplicationContext(), sponsoredSite));
    }

    @Test
    public void addsAdDisclosureBelowTitleWithTitleBottomPadding() {
        TileView tileView = SponsoredSiteTileViewTestUtil.createTileView();

        SponsoredSiteTileViewBinder.bind(
                tileView, createSponsoredSite(/* adDisclosure= */ "Sponsored"), () -> {}, () -> {});

        ViewGroup textContainer = tileView.findViewById(R.id.tile_text_container);
        TextView titleView = tileView.findViewById(R.id.tile_view_title);
        assertEquals(3, textContainer.getChildCount());
        TextView adDisclosureView = (TextView) textContainer.getChildAt(2);
        assertEquals("Sponsored", adDisclosureView.getText().toString());
        assertEquals(
                SponsoredSiteTileViewTestUtil.TITLE_BOTTOM_PADDING,
                adDisclosureView.getPaddingBottom());
        assertEquals(0, titleView.getPaddingBottom());
    }

    @Test
    public void stylesAdDisclosureAsFadedTitleColorText() {
        TileView tileView = SponsoredSiteTileViewTestUtil.createTileView();

        SponsoredSiteTileViewBinder.bind(
                tileView, createSponsoredSite(/* adDisclosure= */ "Sponsored"), () -> {}, () -> {});

        ViewGroup textContainer = tileView.findViewById(R.id.tile_text_container);
        TextView titleView = tileView.findViewById(R.id.tile_view_title);
        TextView adDisclosureView = (TextView) textContainer.getChildAt(2);
        Resources resources = tileView.getResources();
        assertEquals(
                resources.getDimension(
                        org.chromium.brave.browser.ntp_widgets.R.dimen
                                .brave_ntp_sponsored_site_ad_disclosure_text_size),
                adDisclosureView.getTextSize(),
                /* delta= */ 0f);
        assertEquals(
                resources.getDimensionPixelSize(
                        org.chromium.brave.browser.ntp_widgets.R.dimen
                                .brave_ntp_sponsored_site_ad_disclosure_line_height),
                adDisclosureView.getLineHeight());
        assertEquals(0.01f, adDisclosureView.getLetterSpacing(), /* delta= */ 0f);
        int titleColor = titleView.getCurrentTextColor();
        assertEquals(
                Color.argb(
                        Math.round(Color.alpha(titleColor) * 0.6f),
                        Color.red(titleColor),
                        Color.green(titleColor),
                        Color.blue(titleColor)),
                adDisclosureView.getCurrentTextColor());
    }

    @Test
    public void doesNotAddAdDisclosureWhenAdDisclosureIsEmpty() {
        TileView tileView = SponsoredSiteTileViewTestUtil.createTileView();

        SponsoredSiteTileViewBinder.bind(
                tileView, createSponsoredSite(/* adDisclosure= */ ""), () -> {}, () -> {});

        ViewGroup textContainer = tileView.findViewById(R.id.tile_text_container);
        assertEquals(2, textContainer.getChildCount());
    }

    @Test
    public void setsContentDescriptionWhenBound() {
        TileView tileView = SponsoredSiteTileViewTestUtil.createTileView();

        SponsoredSiteTileViewBinder.bind(
                tileView, createSponsoredSite(/* adDisclosure= */ "Sponsored"), () -> {}, () -> {});

        assertEquals("Foo, Sponsored", tileView.getContentDescription().toString());
    }

    @Test
    public void runsClickRunnableWhenTileIsClicked() {
        TileView tileView = SponsoredSiteTileViewTestUtil.createTileView();
        AtomicBoolean wasClicked = new AtomicBoolean();
        SponsoredSiteTileViewBinder.bind(
                tileView,
                createSponsoredSite(/* adDisclosure= */ "Sponsored"),
                () -> wasClicked.set(true),
                () -> {});

        tileView.performClick();

        assertTrue(wasClicked.get());
    }

    @Test
    public void runsLongClickRunnableWhenTileIsLongClicked() {
        TileView tileView = SponsoredSiteTileViewTestUtil.createTileView();
        AtomicBoolean wasLongClicked = new AtomicBoolean();
        SponsoredSiteTileViewBinder.bind(
                tileView,
                createSponsoredSite(/* adDisclosure= */ "Sponsored"),
                () -> {},
                () -> wasLongClicked.set(true));

        tileView.performLongClick();

        assertTrue(wasLongClicked.get());
    }

    private static SponsoredSite createSponsoredSite(String adDisclosure) {
        return new SponsoredSite(
                "Foo",
                adDisclosure,
                new GURL("https://foo.com"),
                NONEXISTENT_IMAGE_PATH,
                /* hasGenuineVisit= */ true);
    }
}
