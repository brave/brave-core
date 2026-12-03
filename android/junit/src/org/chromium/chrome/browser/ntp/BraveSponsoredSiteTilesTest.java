/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.ntp;

import static org.junit.Assert.assertEquals;
import static org.mockito.ArgumentMatchers.any;
import static org.mockito.ArgumentMatchers.argThat;
import static org.mockito.Mockito.doReturn;
import static org.mockito.Mockito.never;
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

import org.chromium.base.ContextUtils;
import org.chromium.base.test.BaseRobolectricTestRunner;
import org.chromium.chrome.browser.preferences.BravePref;
import org.chromium.chrome.browser.profiles.Profile;
import org.chromium.chrome.browser.suggestions.tile.Tile;
import org.chromium.chrome.browser.suggestions.tile.TileGroup;
import org.chromium.chrome.browser.suggestions.tile.TilesLinearLayout;
import org.chromium.chrome.browser.tab.Tab;
import org.chromium.components.prefs.PrefService;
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

    @Mock private Profile mProfile;
    @Mock private TileGroup.TileSetupDelegate mTileSetupDelegate;
    @Mock private Tile mTile;
    @Mock private PrefService mPrefService;
    @Mock private Tab mTab;

    private TilesLinearLayout mParent;

    @Before
    public void setUp() {
        mParent = new TilesLinearLayout(ContextUtils.getApplicationContext(), /* attrs= */ null);
    }

    @Test
    public void doesNotAddSponsoredTilesWhenProfileIsNull() {
        BraveSponsoredSiteTiles.addTo(
                mParent,
                List.of(mTile),
                mTileSetupDelegate,
                /* tileLayoutResId= */ 0,
                TILE_WIDTH,
                TITLE_LINES,
                /* profile= */ null);

        assertEquals(0, mParent.getChildCount());
    }

    @Test
    public void doesNotAddSponsoredTilesWhenPageIsNotRegistered() {
        BraveSponsoredSiteTiles.addTo(
                mParent,
                List.of(mTile),
                mTileSetupDelegate,
                /* tileLayoutResId= */ 0,
                TILE_WIDTH,
                TITLE_LINES,
                mProfile);

        assertEquals(0, mParent.getChildCount());
    }

    @Test
    public void doesNotAddSponsoredTilesWhenThereAreNoSponsoredSites() {
        BraveSponsoredSiteTiles.addTo(
                mParent,
                List.of(mTile),
                SponsoredSiteTileViewTestUtil::createTileView,
                TILE_WIDTH,
                TITLE_LINES,
                mProfile,
                /* sponsoredSites= */ List.of(),
                /* replacedTopSites= */ Set.of());

        assertEquals(0, mParent.getChildCount());
    }

    @Test
    public void doesNotAddSponsoredTilesWhenRenderedTilesContainReplacedTopSite() {
        doReturn(new GURL("https://bar.com")).when(mTile).getUrl();

        BraveSponsoredSiteTiles.addTo(
                mParent,
                List.of(mTile),
                SponsoredSiteTileViewTestUtil::createTileView,
                TILE_WIDTH,
                TITLE_LINES,
                mProfile,
                List.of(createSponsoredSite("https://bar.com")),
                Set.of(new GURL("https://bar.com")));

        assertEquals(0, mParent.getChildCount());
    }

    @Test
    public void turnsOffSponsoredContentWhenNewTabPageAdsAreDisabled() {
        BraveSponsoredSiteTiles.SponsoredSiteMenuDelegate sponsoredSiteMenuDelegate =
                new BraveSponsoredSiteTiles.SponsoredSiteMenuDelegate(
                        new View(ContextUtils.getApplicationContext()), mPrefService);

        sponsoredSiteMenuDelegate.disableNewTabPageAds();

        verify(mPrefService).setBoolean(BravePref.SPONSORED_ENABLED, false);
    }

    @Test
    public void addsOneSponsoredTileForEachSponsoredSite() {
        doReturn(new GURL("https://foo.com")).when(mTile).getUrl();

        BraveSponsoredSiteTiles.addTo(
                mParent,
                List.of(mTile),
                SponsoredSiteTileViewTestUtil::createTileView,
                TILE_WIDTH,
                TITLE_LINES,
                mProfile,
                List.of(
                        createSponsoredSite("https://bar.com"),
                        createSponsoredSite("https://baz.com")),
                /* replacedTopSites= */ Set.of());

        assertEquals(2, mParent.getChildCount());
    }

    @Test
    public void doesNotAddSponsoredTilesToMostVisitedTileList() {
        doReturn(new GURL("https://foo.com")).when(mTile).getUrl();

        BraveSponsoredSiteTiles.addTo(
                mParent,
                List.of(mTile),
                SponsoredSiteTileViewTestUtil::createTileView,
                TILE_WIDTH,
                TITLE_LINES,
                mProfile,
                List.of(createSponsoredSite("https://bar.com")),
                /* replacedTopSites= */ Set.of());

        assertEquals(1, mParent.getChildCount());
        assertEquals(0, mParent.getTileCount());
    }

    @Test
    public void doesNotNavigateWhenTargetUrlIsNotHttpOrHttps() {
        BraveSponsoredSiteTiles.loadInTab(mTab, new GURL("javascript:alert(1)"));
        BraveSponsoredSiteTiles.loadInTab(mTab, new GURL("chrome://settings"));
        BraveSponsoredSiteTiles.loadInTab(mTab, new GURL("file:///sdcard/foo.html"));
        BraveSponsoredSiteTiles.loadInTab(mTab, new GURL("data:text/html,foo"));

        verify(mTab, never()).loadUrl(any());
    }

    @Test
    public void loadsTargetUrlAsAutoBookmarkWhenTileIsClicked() {
        BraveSponsoredSiteTiles.loadInTab(mTab, new GURL("https://bar.com"));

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
                /* replacedTopSites= */ List.of());
    }
}
