/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.ntp;

import static org.mockito.ArgumentMatchers.any;
import static org.mockito.ArgumentMatchers.anyFloat;
import static org.mockito.ArgumentMatchers.argThat;
import static org.mockito.ArgumentMatchers.eq;
import static org.mockito.Mockito.doReturn;
import static org.mockito.Mockito.never;
import static org.mockito.Mockito.times;
import static org.mockito.Mockito.verify;

import android.view.View;

import org.junit.Before;
import org.junit.Rule;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.Mock;
import org.mockito.junit.MockitoJUnit;
import org.mockito.junit.MockitoRule;
import org.robolectric.annotation.Config;

import org.chromium.base.test.BaseRobolectricTestRunner;
import org.chromium.chrome.browser.app.ChromeActivity;
import org.chromium.chrome.browser.ntp_background_images.NTPBackgroundImagesBridge;
import org.chromium.chrome.browser.preferences.BravePref;
import org.chromium.chrome.browser.profiles.Profile;
import org.chromium.chrome.browser.suggestions.tile.Tile;
import org.chromium.chrome.browser.suggestions.tile.TilesLinearLayout;
import org.chromium.chrome.browser.tab.Tab;
import org.chromium.components.prefs.PrefService;
import org.chromium.components.user_prefs.UserPrefsJni;
import org.chromium.ui.base.PageTransition;
import org.chromium.url.GURL;

import java.util.List;
import java.util.Set;

@RunWith(BaseRobolectricTestRunner.class)
@Config(manifest = Config.NONE)
public class BraveSponsoredSiteTilesTest {
    private static final float TILE_WIDTH = 42f;
    private static final int TITLE_LINES = 1;

    @Rule public final MockitoRule mMockitoRule = MockitoJUnit.rule();

    @Mock private TilesLinearLayout mParent;
    @Mock private Profile mProfile;
    @Mock private NTPBackgroundImagesBridge mNtpBackgroundImagesBridge;
    @Mock private Tile mTile;
    @Mock private View mAnchorView;
    @Mock private UserPrefsJni mUserPrefsNatives;
    @Mock private PrefService mPrefService;
    @Mock private ChromeActivity mChromeActivity;
    @Mock private Tab mTab;

    @Before
    public void setUp() {
        UserPrefsJni.setInstanceForTesting(mUserPrefsNatives);
        doReturn(mPrefService).when(mUserPrefsNatives).get(any());
    }

    @Test
    public void doesNotAddSponsoredTilesWhenProfileIsNull() {
        BraveSponsoredSiteTiles.addTo(
                mParent,
                List.of(mTile),
                /* tileLayoutResId= */ 0,
                TILE_WIDTH,
                TITLE_LINES,
                /* profile= */ null);

        verify(mParent, never()).addUiView(any(), anyFloat());
    }

    @Test
    public void doesNotAddSponsoredTilesWhenNtpBackgroundImagesBridgeIsUnavailable() {
        BraveSponsoredSiteTiles.addTo(
                mParent,
                List.of(mTile),
                SponsoredSiteTileViewTestUtil::createTileView,
                TILE_WIDTH,
                TITLE_LINES,
                mProfile,
                /* ntpBackgroundImagesBridge= */ null);

        verify(mParent, never()).addUiView(any(), anyFloat());
    }

    @Test
    public void doesNotAddSponsoredTilesWhenThereAreNoSponsoredSites() {
        doReturn(List.of()).when(mNtpBackgroundImagesBridge).getCachedSponsoredSites();

        BraveSponsoredSiteTiles.addTo(
                mParent,
                List.of(mTile),
                SponsoredSiteTileViewTestUtil::createTileView,
                TILE_WIDTH,
                TITLE_LINES,
                mProfile,
                mNtpBackgroundImagesBridge);

        verify(mParent, never()).addUiView(any(), anyFloat());
    }

    @Test
    public void doesNotAddSponsoredTilesWhenRenderedTilesContainReplacedTopSite() {
        doReturn(
                        List.of(
                                new SponsoredSite(
                                        "Bar",
                                        "Sponsored",
                                        new GURL("https://bar.com"),
                                        "/bar.webp",
                                        /* hasGenuineVisit= */ true)))
                .when(mNtpBackgroundImagesBridge)
                .getCachedSponsoredSites();
        doReturn(Set.of(new GURL("https://bar.com")))
                .when(mNtpBackgroundImagesBridge)
                .getCachedReplacedTopSites();
        doReturn(new GURL("https://bar.com")).when(mTile).getUrl();

        BraveSponsoredSiteTiles.addTo(
                mParent,
                List.of(mTile),
                SponsoredSiteTileViewTestUtil::createTileView,
                TILE_WIDTH,
                TITLE_LINES,
                mProfile,
                mNtpBackgroundImagesBridge);

        verify(mParent, never()).addUiView(any(), anyFloat());
    }

    @Test
    public void turnsOffSponsoredContentWhenNewTabPageAdsAreDisabled() {
        BraveSponsoredSiteTiles.SponsoredSiteMenuDelegate sponsoredSiteMenuDelegate =
                new BraveSponsoredSiteTiles.SponsoredSiteMenuDelegate(mAnchorView, mProfile);

        sponsoredSiteMenuDelegate.disableNewTabPageAds();

        verify(mPrefService).setBoolean(BravePref.SPONSORED_ENABLED, false);
    }

    @Test
    public void addsOneSponsoredTileForEachSponsoredSite() {
        doReturn(
                        List.of(
                                createSponsoredSite("https://bar.com"),
                                createSponsoredSite("https://baz.com")))
                .when(mNtpBackgroundImagesBridge)
                .getCachedSponsoredSites();
        doReturn(Set.of()).when(mNtpBackgroundImagesBridge).getCachedReplacedTopSites();
        doReturn(new GURL("https://foo.com")).when(mTile).getUrl();

        BraveSponsoredSiteTiles.addTo(
                mParent,
                List.of(mTile),
                SponsoredSiteTileViewTestUtil::createTileView,
                TILE_WIDTH,
                TITLE_LINES,
                mProfile,
                mNtpBackgroundImagesBridge);

        verify(mParent, times(2)).addUiView(any(), eq(TILE_WIDTH));
    }

    @Test
    public void doesNotNavigateWhenTargetUrlIsNotHttpOrHttps() {
        doReturn(mChromeActivity).when(mAnchorView).getContext();
        doReturn(mTab).when(mChromeActivity).getActivityTab();

        BraveSponsoredSiteTiles.openInCurrentTab(mAnchorView, new GURL("javascript:alert(1)"));

        verify(mTab, never()).loadUrl(any());
    }

    @Test
    public void loadsTargetUrlAsAutoBookmarkWhenTileIsClicked() {
        doReturn(mChromeActivity).when(mAnchorView).getContext();
        doReturn(mTab).when(mChromeActivity).getActivityTab();

        BraveSponsoredSiteTiles.openInCurrentTab(mAnchorView, new GURL("https://bar.com"));

        verify(mTab)
                .loadUrl(
                        argThat(
                                loadUrlParams ->
                                        loadUrlParams.getUrl().equals("https://bar.com/")
                                                && loadUrlParams.getTransitionType()
                                                        == PageTransition.AUTO_BOOKMARK));
    }

    private static SponsoredSite createSponsoredSite(String targetUrl) {
        return new SponsoredSite(
                "Bar",
                "Sponsored",
                new GURL(targetUrl),
                "/nonexistent.webp",
                /* hasGenuineVisit= */ true);
    }
}
