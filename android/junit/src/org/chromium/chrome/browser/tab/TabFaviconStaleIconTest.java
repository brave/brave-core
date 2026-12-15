/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.tab;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertNotEquals;
import static org.junit.Assert.assertTrue;
import static org.mockito.ArgumentMatchers.any;
import static org.mockito.ArgumentMatchers.anyBoolean;
import static org.mockito.ArgumentMatchers.anyInt;
import static org.mockito.ArgumentMatchers.eq;
import static org.mockito.Mockito.doReturn;
import static org.mockito.Mockito.verify;

import android.content.Context;
import android.content.res.Resources;
import android.graphics.Bitmap;
import android.graphics.Color;

import androidx.annotation.ColorInt;

import org.junit.Before;
import org.junit.Rule;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.ArgumentCaptor;
import org.mockito.Mock;
import org.mockito.junit.MockitoJUnit;
import org.mockito.junit.MockitoRule;

import org.chromium.base.ObserverList;
import org.chromium.base.Promise;
import org.chromium.base.UserDataHost;
import org.chromium.base.test.BaseRobolectricTestRunner;
import org.chromium.chrome.browser.ui.favicon.FaviconHelper;
import org.chromium.content_public.browser.NavigationController;
import org.chromium.content_public.browser.NavigationEntry;
import org.chromium.content_public.browser.RenderFrameHost;
import org.chromium.content_public.browser.WebContents;
import org.chromium.url.GURL;
import org.chromium.url.JUnitTestGURLs;

/**
 * Tests that a tab's favicon belongs to the page on screen. Each test models the native flow:
 * {@code TabFavicon::OnFaviconUpdated} calls {@code shouldUpdateFaviconForBrowserUi} and then
 * {@code onFaviconAvailable}, with the icon of the last committed entry, while {@code Tab#getUrl()}
 * already returns the URL of a pending navigation.
 */
@RunWith(BaseRobolectricTestRunner.class)
public class TabFaviconStaleIconTest {
    private static final int IDEAL_SIZE = 16;

    // The page the tab is leaving, and the page it is navigating to.
    private static final GURL OLD_PAGE = JUnitTestGURLs.URL_1;
    private static final GURL NEW_PAGE = JUnitTestGURLs.URL_2;

    @Rule public final MockitoRule mMockitoRule = MockitoJUnit.rule();
    @Mock private TabFavicon.Natives mTabFaviconJni;
    @Mock private TabImpl mTab;
    @Mock private Context mContext;
    @Mock private Resources mResources;
    @Mock private WebContents mWebContents;
    @Mock private RenderFrameHost mMainFrame;
    @Mock private NavigationController mNavigationController;
    @Mock private NavigationEntry mCommittedEntry;
    @Mock private NavigationEntry mPendingEntry;
    @Mock private FaviconHelper mFaviconHelper;

    private TabFavicon mTabFavicon;

    @Before
    public void setUp() {
        TabFaviconJni.setInstanceForTesting(mTabFaviconJni);
        doReturn(12345L).when(mTabFaviconJni).init(any(), anyInt());

        doReturn(new UserDataHost()).when(mTab).getUserDataHost();
        doReturn(mContext).when(mTab).getContext();
        doReturn(mResources).when(mContext).getResources();
        doReturn(IDEAL_SIZE).when(mResources).getDimensionPixelSize(anyInt());
        doReturn(false).when(mTab).isNativePage();
        doReturn(true).when(mTab).isInitialized();
        doReturn(mWebContents).when(mTab).getWebContents();
        doReturn(null).when(mTab).getPendingLoadParams();
        doReturn(new ObserverList<>()).when(mTab).getTabObservers();
        doReturn(mMainFrame).when(mWebContents).getMainFrame();
        doReturn(mNavigationController).when(mWebContents).getNavigationController();
        doReturn(0).when(mNavigationController).getLastCommittedEntryIndex();
        doReturn(mCommittedEntry).when(mNavigationController).getEntryAtIndex(0);

        mTabFavicon = TabFavicon.from(mTab);
    }

    private static final @ColorInt int OLD_PAGE_COLOR = Color.BLUE;
    private static final @ColorInt int NEW_PAGE_COLOR = Color.RED;

    /** The color of the served icon, or TRANSPARENT if none. Bitmap identity isn't preserved. */
    private static @ColorInt int colorOf(Bitmap bitmap) {
        return bitmap == null ? Color.TRANSPARENT : bitmap.getPixel(0, 0);
    }

    private static Bitmap makeBitmap(int size, @ColorInt int color) {
        Bitmap image = Bitmap.createBitmap(size, size, Bitmap.Config.ARGB_8888);
        image.eraseColor(color);
        return image;
    }

    /** Mimics TabFavicon::OnFaviconUpdated: the native side gates on shouldUpdate first. */
    private void deliverFromNative(Bitmap icon, GURL iconUrl) {
        if (mTabFavicon.shouldUpdateFaviconForBrowserUi(icon.getWidth(), icon.getHeight())) {
            mTabFavicon.onFaviconAvailable(icon, iconUrl, /* isFallback= */ false);
        }
    }

    /** The committed document is {@code committed}; the tab's visible URL is {@code visible}. */
    private void setUrls(GURL committed, GURL visible) {
        doReturn(committed).when(mMainFrame).getLastCommittedURL();
        doReturn(committed).when(mCommittedEntry).getVirtualUrl();
        // A browser-initiated navigation has a pending entry, and the visible URL is its URL.
        doReturn(committed.equals(visible) ? null : mPendingEntry)
                .when(mNavigationController)
                .getPendingEntry();
        doReturn(visible).when(mTab).getUrl();
    }

    /** While a navigation is pending the old page is still on screen, so it keeps its icon. */
    @Test
    public void iconOfPageBeingLeftIsServedWhileNavigationIsPending() {
        setUrls(OLD_PAGE, OLD_PAGE);
        deliverFromNative(makeBitmap(IDEAL_SIZE, OLD_PAGE_COLOR), OLD_PAGE);

        setUrls(OLD_PAGE, NEW_PAGE);

        assertEquals(OLD_PAGE_COLOR, colorOf(mTabFavicon.getFavicon()));
    }

    /** An icon that arrives after the visible URL moved on still belongs to the displayed page. */
    @Test
    public void lateIconIsServedForTheDisplayedPageAndNotTheNewOne() {
        setUrls(OLD_PAGE, NEW_PAGE);
        deliverFromNative(makeBitmap(IDEAL_SIZE, OLD_PAGE_COLOR), OLD_PAGE);
        assertEquals(OLD_PAGE_COLOR, colorOf(mTabFavicon.getFavicon()));

        // The new page commits. It has no icon of its own, so the old one must not be shown.
        setUrls(NEW_PAGE, NEW_PAGE);

        assertNotEquals(
                "The old page's icon is being served for the new page",
                OLD_PAGE_COLOR,
                colorOf(mTabFavicon.getFavicon()));
    }

    /** The new page's own icon must replace the old page's even if it is not the ideal size. */
    @Test
    public void newPageIconReplacesOldPageIconAfterCommit() {
        setUrls(OLD_PAGE, NEW_PAGE);
        deliverFromNative(makeBitmap(IDEAL_SIZE * 2, OLD_PAGE_COLOR), OLD_PAGE);

        setUrls(NEW_PAGE, NEW_PAGE);
        deliverFromNative(makeBitmap(IDEAL_SIZE + IDEAL_SIZE / 2, NEW_PAGE_COLOR), NEW_PAGE);

        assertEquals(NEW_PAGE_COLOR, colorOf(mTabFavicon.getFavicon()));
    }

    /** A database result for the displayed page is accepted while another page is loading. */
    @Test
    public void databaseFallbackResultIsAcceptedWhileNavigationIsPending() {
        setUrls(OLD_PAGE, NEW_PAGE);
        mTabFavicon.mFaviconHelper = mFaviconHelper;
        doReturn(true)
                .when(mFaviconHelper)
                .getLocalFaviconImageForURL(any(), any(), anyInt(), anyBoolean(), any());
        Promise<Bitmap> promise = mTabFavicon.getFaviconOrFallback();

        ArgumentCaptor<FaviconHelper.FaviconImageCallback> callback =
                ArgumentCaptor.forClass(FaviconHelper.FaviconImageCallback.class);
        verify(mFaviconHelper)
                .getLocalFaviconImageForURL(
                        any(), eq(OLD_PAGE), anyInt(), anyBoolean(), callback.capture());
        callback.getValue().onFaviconAvailable(makeBitmap(IDEAL_SIZE, OLD_PAGE_COLOR), OLD_PAGE);

        assertTrue(promise.isFulfilled());
    }
}
