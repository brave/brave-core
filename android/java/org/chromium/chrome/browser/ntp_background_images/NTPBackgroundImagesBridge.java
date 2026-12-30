/* Copyright (c) 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.ntp_background_images;

import androidx.annotation.VisibleForTesting;

import org.jni_zero.CalledByNative;
import org.jni_zero.JniType;
import org.jni_zero.NativeMethods;

import org.chromium.base.Callback;
import org.chromium.base.ObserverList;
import org.chromium.base.ThreadUtils;
import org.chromium.base.task.PostTask;
import org.chromium.base.task.TaskTraits;
import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.browser.ntp.SponsoredSite;
import org.chromium.chrome.browser.ntp_background_images.model.BackgroundImage;
import org.chromium.chrome.browser.ntp_background_images.model.ImageCredit;
import org.chromium.chrome.browser.ntp_background_images.model.NTPImage;
import org.chromium.chrome.browser.ntp_background_images.model.Wallpaper;
import org.chromium.chrome.browser.profiles.Profile;
import org.chromium.url.GURL;

import java.util.ArrayList;
import java.util.List;

public class NTPBackgroundImagesBridge {
    private long mNativeNTPBackgroundImagesBridge;
    private final ObserverList<NTPBackgroundImageServiceObserver> mObservers =
            new ObserverList<NTPBackgroundImageServiceObserver>();

    public abstract static class NTPBackgroundImageServiceObserver {
        public abstract void onUpdated();

        /**
         * Called when sponsored sites data or related prefs change, or when a genuine visit to a
         * sponsored site is found. Observers should call {@link
         * NTPBackgroundImagesBridge#getSponsoredSitesForTopSites} again for new results.
         */
        public void onSponsoredSitesUpdated() {}
    }

    public NTPBackgroundImagesBridge(long nativeNTPBackgroundImagesBridge) {
        ThreadUtils.assertOnUiThread();
        mNativeNTPBackgroundImagesBridge = nativeNTPBackgroundImagesBridge;
    }

    @CalledByNative
    private static NTPBackgroundImagesBridge create(long nativeNTPBackgroundImagesBridge) {
        return new NTPBackgroundImagesBridge(nativeNTPBackgroundImagesBridge);
    }

    /**
     * Destroys this instance so no further calls can be executed.
     */
    @CalledByNative
    public void destroy() {
        mNativeNTPBackgroundImagesBridge = 0;
        mObservers.clear();
    }

    /**
     * @param observer The observer to be added.
     */
    public void addObserver(NTPBackgroundImageServiceObserver observer) {
        mObservers.addObserver(observer);
    }

    /**
     * @param observer The observer to be removed.
     */
    public void removeObserver(NTPBackgroundImageServiceObserver observer) {
        mObservers.removeObserver(observer);
    }

    public static @Nullable NTPBackgroundImagesBridge getInstance(Profile profile) {
        return NTPBackgroundImagesBridgeJni.get().getInstance(profile);
    }

    public void getCurrentWallpaper(boolean allowSponsoredContent, Callback<NTPImage> callback) {
        ThreadUtils.assertOnUiThread();
        NTPBackgroundImagesBridgeJni.get()
                .getCurrentWallpaper(
                        mNativeNTPBackgroundImagesBridge,
                        NTPBackgroundImagesBridge.this,
                        callback,
                        allowSponsoredContent);
    }

    /**
     * Returns the sponsored sites to show alongside {@code topSites}, each with the top sites it
     * replaces, asynchronously to {@code callback}.
     */
    public void getSponsoredSitesForTopSites(
            List<GURL> topSites, Callback<List<SponsoredSite>> callback) {
        ThreadUtils.assertOnUiThread();
        if (mNativeNTPBackgroundImagesBridge == 0) {
            List<SponsoredSite> sponsoredSites = new ArrayList<>();
            PostTask.postTask(TaskTraits.UI_DEFAULT, callback.bind(sponsoredSites));
            return;
        }

        NTPBackgroundImagesBridgeJni.get()
                .getSponsoredSitesForTopSites(
                        mNativeNTPBackgroundImagesBridge,
                        NTPBackgroundImagesBridge.this,
                        topSites,
                        callback);
    }

    public void wallpaperLogoClicked(Wallpaper wallpaper) {
        NTPBackgroundImagesBridgeJni.get()
                .wallpaperLogoClicked(
                        mNativeNTPBackgroundImagesBridge,
                        NTPBackgroundImagesBridge.this,
                        wallpaper.getWallpaperId(),
                        wallpaper.getCreativeInstanceId(),
                        wallpaper.getLogoDestinationUrl(),
                        wallpaper.metricType());
    }

    @CalledByNative
    public static BackgroundImage createWallpaper(String imagePath, String author, String link) {
        return new BackgroundImage(imagePath, 0, 0, new ImageCredit(author, link));
    }

    @CalledByNative
    public static Wallpaper createNewTabTakeoverWallpaper(
            String imagePath,
            int focalPointX,
            int focalPointY,
            String logoPath,
            String logoDestinationUrl,
            boolean isSponsored,
            String creativeInstanceId,
            String wallpaperId,
            boolean isRichMedia,
            int metricType,
            boolean shouldDisplayNewTabTakeoverDisclosure) {
        // The metricType int value can be passed directly since @IntDef just validates the value
        return new Wallpaper(
                imagePath,
                focalPointX,
                focalPointY,
                logoPath,
                logoDestinationUrl,
                isSponsored,
                creativeInstanceId,
                wallpaperId,
                isRichMedia,
                metricType,
                shouldDisplayNewTabTakeoverDisclosure);
    }

    @CalledByNative
    public void onUpdated() {
        for (NTPBackgroundImageServiceObserver observer : mObservers) {
            observer.onUpdated();
        }
    }

    @VisibleForTesting
    @CalledByNative
    void onSponsoredSitesUpdated() {
        for (NTPBackgroundImageServiceObserver observer : mObservers) {
            observer.onSponsoredSitesUpdated();
        }
    }

    @NativeMethods
    interface Natives {
        @Nullable NTPBackgroundImagesBridge getInstance(Profile profile);

        void getCurrentWallpaper(
                long nativeNTPBackgroundImagesBridge,
                NTPBackgroundImagesBridge caller,
                Callback<NTPImage> callback,
                boolean allowSponsoredContent);

        void getSponsoredSitesForTopSites(
                long nativeNTPBackgroundImagesBridge,
                NTPBackgroundImagesBridge caller,
                @JniType("std::vector<GURL>") List<GURL> topSites,
                Callback<List<SponsoredSite>> callback);

        void wallpaperLogoClicked(
                long nativeNTPBackgroundImagesBridge,
                NTPBackgroundImagesBridge caller,
                String wallpaperId,
                String creativeInstanceId,
                String destinationUrl,
                int metricType);
    }
}
