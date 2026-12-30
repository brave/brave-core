/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.ntp_background_images.model;

import static org.mockito.ArgumentMatchers.any;
import static org.mockito.ArgumentMatchers.anyBoolean;
import static org.mockito.Mockito.doAnswer;
import static org.mockito.Mockito.times;
import static org.mockito.Mockito.verify;
import static org.mockito.Mockito.when;

import org.junit.Before;
import org.junit.Rule;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.Mock;
import org.mockito.junit.MockitoJUnit;
import org.mockito.junit.MockitoRule;
import org.robolectric.annotation.Config;

import org.chromium.base.Callback;
import org.chromium.base.test.BaseRobolectricTestRunner;
import org.chromium.chrome.browser.ntp_background_images.NTPBackgroundImagesBridge;

/**
 * Tests {@link SponsoredTab}'s revision-based image caching.
 *
 * <p>This is regression coverage for a real bug fixed in this CL: a tab's background silently went
 * stale after the user changed the selection on the "Customize background images" settings screen,
 * because the cache never invalidated for the lifetime of the tab. See {@link
 * NTPBackgroundImagesBridge#getBackgroundRevision}.
 */
@RunWith(BaseRobolectricTestRunner.class)
@Config(manifest = Config.NONE)
public class SponsoredTabTest {
    @Rule public MockitoRule mMockitoRule = MockitoJUnit.rule();

    @Mock private NTPBackgroundImagesBridge mBridge;
    @Mock private Callback<NTPImage> mCallback;

    private SponsoredTab mSponsoredTab;

    @Before
    public void setUp() {
        mSponsoredTab = new SponsoredTab(mBridge, /* allowSponsoredContent= */ true);
    }

    /** Stubs getCurrentWallpaper() to synchronously hand back |image|. */
    private void stubWallpaper(NTPImage image) {
        doAnswer(
                        invocation -> {
                            Callback<NTPImage> callback = invocation.getArgument(1);
                            callback.onResult(image);
                            return null;
                        })
                .when(mBridge)
                .getCurrentWallpaper(anyBoolean(), any());
    }

    @Test
    public void getNTPImage_firstCall_fetchesFromBridge() {
        when(mBridge.getBackgroundRevision()).thenReturn(1);
        BackgroundImage image = new BackgroundImage("#151E9A");
        stubWallpaper(image);

        mSponsoredTab.getNTPImage(/* allowSponsoredContent= */ true, mCallback);

        verify(mBridge, times(1)).getCurrentWallpaper(anyBoolean(), any());
        verify(mCallback).onResult(image);
    }

    @Test
    public void getNTPImage_sameRevision_returnsCachedImageWithoutRefetching() {
        when(mBridge.getBackgroundRevision()).thenReturn(1);
        BackgroundImage image = new BackgroundImage("#151E9A");
        stubWallpaper(image);

        mSponsoredTab.getNTPImage(/* allowSponsoredContent= */ true, mCallback);
        mSponsoredTab.getNTPImage(/* allowSponsoredContent= */ true, mCallback);

        // Still only fetched once - the second call was served from cache.
        verify(mBridge, times(1)).getCurrentWallpaper(anyBoolean(), any());
        verify(mCallback, times(2)).onResult(image);
    }

    @Test
    public void getNTPImage_revisionChanged_refetchesInsteadOfServingStaleCache() {
        when(mBridge.getBackgroundRevision()).thenReturn(1);
        BackgroundImage firstImage = new BackgroundImage("#151E9A");
        stubWallpaper(firstImage);
        mSponsoredTab.getNTPImage(/* allowSponsoredContent= */ true, mCallback);

        // Simulate the user changing the background selection in Settings: the bridge bumps
        // its revision and now returns a different wallpaper.
        when(mBridge.getBackgroundRevision()).thenReturn(2);
        BackgroundImage secondImage = new BackgroundImage("#2197F9");
        stubWallpaper(secondImage);

        mSponsoredTab.getNTPImage(/* allowSponsoredContent= */ true, mCallback);

        verify(mBridge, times(2)).getCurrentWallpaper(anyBoolean(), any());
        verify(mCallback).onResult(firstImage);
        verify(mCallback).onResult(secondImage);
    }
}
