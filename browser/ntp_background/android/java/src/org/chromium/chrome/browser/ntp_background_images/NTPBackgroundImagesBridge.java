/* Copyright (c) 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.ntp_background_images;

import org.jni_zero.CalledByNative;
import org.jni_zero.NativeMethods;

import org.chromium.base.Callback;
import org.chromium.base.ObserverList;
import org.chromium.base.ThreadUtils;
import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.browser.ntp_background_images.model.BackgroundImage;
import org.chromium.chrome.browser.ntp_background_images.model.ImageCredit;
import org.chromium.chrome.browser.ntp_background_images.model.NTPImage;
import org.chromium.chrome.browser.ntp_background_images.model.Wallpaper;
import org.chromium.chrome.browser.profiles.Profile;
import org.chromium.chrome.browser.settings.BraveSolidColorGridPreference;

@NullMarked
public class NTPBackgroundImagesBridge {
    private long mNativeNTPBackgroundImagesBridge;
    private final ObserverList<NTPBackgroundImageServiceObserver> mObservers =
            new ObserverList<NTPBackgroundImageServiceObserver>();

    // Bumped every time onUpdated() fires (background data update, or the user changing the
    // background selection in Settings). SponsoredTab compares this against the value it had
    // when it cached its wallpaper, so an already-resolved tab knows to refetch instead of
    // keeping a background that's now stale.
    private int mBackgroundRevision;

    public abstract static class NTPBackgroundImageServiceObserver {
        public abstract void onUpdated();
    }

    public NTPBackgroundImagesBridge(long nativeNTPBackgroundImagesBridge) {
        ThreadUtils.assertOnUiThread();
        mNativeNTPBackgroundImagesBridge = nativeNTPBackgroundImagesBridge;
    }

    @CalledByNative
    private static NTPBackgroundImagesBridge create(long nativeNTPBackgroundImagesBridge) {
        return new NTPBackgroundImagesBridge(nativeNTPBackgroundImagesBridge);
    }

    /** Destroys this instance so no further calls can be executed. */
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

    public static NTPBackgroundImagesBridge getInstance(Profile profile) {
        return NTPBackgroundImagesBridgeJni.get().getInstance(profile);
    }

    /** See {@link #mBackgroundRevision}. */
    public int getBackgroundRevision() {
        return mBackgroundRevision;
    }

    public void getCurrentWallpaper(
            boolean allowSponsoredContent, Callback<@Nullable NTPImage> callback) {
        ThreadUtils.assertOnUiThread();
        NTPBackgroundImagesBridgeJni.get()
                .getCurrentWallpaper(
                        mNativeNTPBackgroundImagesBridge,
                        NTPBackgroundImagesBridge.this,
                        callback,
                        allowSponsoredContent);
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

    /**
     * One of {@link BackgroundType#BRAVE}, {@link BackgroundType#CUSTOM_IMAGE}, or {@link
     * BackgroundType#COLOR}, matching native NTPBackgroundPrefs::Type.
     */
    public static final class BackgroundType {
        public static final int BRAVE = 0;
        public static final int CUSTOM_IMAGE = 1;
        public static final int COLOR = 2;

        private BackgroundType() {}
    }

    public int getSelectedBackgroundType() {
        return NTPBackgroundImagesBridgeJni.get()
                .getSelectedBackgroundType(
                        mNativeNTPBackgroundImagesBridge, NTPBackgroundImagesBridge.this);
    }

    /** Returns the selected solid color as a "#RRGGBB" string, or "" if not applicable. */
    public String getSelectedColor() {
        return NTPBackgroundImagesBridgeJni.get()
                .getSelectedColor(mNativeNTPBackgroundImagesBridge, NTPBackgroundImagesBridge.this);
    }

    public boolean shouldUseRandomColor() {
        return NTPBackgroundImagesBridgeJni.get()
                .shouldUseRandomColor(
                        mNativeNTPBackgroundImagesBridge, NTPBackgroundImagesBridge.this);
    }

    public void selectBraveBackground() {
        NTPBackgroundImagesBridgeJni.get()
                .selectBraveBackground(
                        mNativeNTPBackgroundImagesBridge, NTPBackgroundImagesBridge.this);
    }

    /**
     * @param color A "#RRGGBB" string; ignored when |random| is true.
     */
    public void selectColorBackground(String color, boolean random) {
        NTPBackgroundImagesBridgeJni.get()
                .selectColorBackground(
                        mNativeNTPBackgroundImagesBridge,
                        NTPBackgroundImagesBridge.this,
                        color,
                        random);
    }

    /**
     * Copies, re-encodes and persists the image at |sourceFilePath| as the new custom background,
     * then selects it. |callback| receives whether the operation succeeded.
     */
    public void saveAndSelectCustomImage(String sourceFilePath, Callback<Boolean> callback) {
        NTPBackgroundImagesBridgeJni.get()
                .saveAndSelectCustomImage(
                        mNativeNTPBackgroundImagesBridge,
                        NTPBackgroundImagesBridge.this,
                        sourceFilePath,
                        callback);
    }

    @CalledByNative
    public static BackgroundImage createWallpaper(String imagePath, String author, String link) {
        return new BackgroundImage(imagePath, 0, 0, new ImageCredit(author, link));
    }

    @CalledByNative
    public static BackgroundImage createColorWallpaper(String color, boolean random) {
        // When |random|, |color| is a native-side sentinel value (not a real color) meaning
        // "pick one every time" - do the pick here since Android has no WebUI to do it for us.
        return new BackgroundImage(random ? BraveSolidColorGridPreference.getRandomColor() : color);
    }

    @CalledByNative
    public static Wallpaper createNewTabTakeoverWallpaper(
            String imagePath,
            int focalPointX,
            int focalPointY,
            @Nullable String logoPath,
            @Nullable String logoDestinationUrl,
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
        mBackgroundRevision++;
        for (NTPBackgroundImageServiceObserver observer : mObservers) {
            observer.onUpdated();
        }
    }

    @NativeMethods
    interface Natives {
        NTPBackgroundImagesBridge getInstance(Profile profile);

        void getCurrentWallpaper(
                long nativeNTPBackgroundImagesBridge,
                NTPBackgroundImagesBridge caller,
                Callback<@Nullable NTPImage> callback,
                boolean allowSponsoredContent);

        void wallpaperLogoClicked(
                long nativeNTPBackgroundImagesBridge,
                NTPBackgroundImagesBridge caller,
                String wallpaperId,
                String creativeInstanceId,
                @Nullable String destinationUrl,
                int metricType);

        int getSelectedBackgroundType(
                long nativeNTPBackgroundImagesBridge, NTPBackgroundImagesBridge caller);

        String getSelectedColor(
                long nativeNTPBackgroundImagesBridge, NTPBackgroundImagesBridge caller);

        boolean shouldUseRandomColor(
                long nativeNTPBackgroundImagesBridge, NTPBackgroundImagesBridge caller);

        void selectBraveBackground(
                long nativeNTPBackgroundImagesBridge, NTPBackgroundImagesBridge caller);

        void selectColorBackground(
                long nativeNTPBackgroundImagesBridge,
                NTPBackgroundImagesBridge caller,
                String color,
                boolean random);

        void saveAndSelectCustomImage(
                long nativeNTPBackgroundImagesBridge,
                NTPBackgroundImagesBridge caller,
                String sourceFilePath,
                Callback<Boolean> callback);
    }
}
