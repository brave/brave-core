/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.ntp;

import android.graphics.Bitmap;

import org.jni_zero.CalledByNative;
import org.jni_zero.JniType;

import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;
import org.chromium.url.GURL;

@NullMarked
public final class SponsoredSite {
    private final String mTitle;
    private final String mAdDisclosure;
    private final GURL mTargetUrl;
    private final String mImagePath;
    private final boolean mHasGenuineVisit;
    private final @Nullable Bitmap mIcon;

    @CalledByNative
    public SponsoredSite(
            @JniType("std::string") String title,
            @JniType("std::string") String adDisclosure,
            @JniType("GURL") GURL targetUrl,
            @JniType("std::string") String imagePath,
            boolean hasGenuineVisit) {
        this(title, adDisclosure, targetUrl, imagePath, hasGenuineVisit, /* icon= */ null);
    }

    private SponsoredSite(
            String title,
            String adDisclosure,
            GURL targetUrl,
            String imagePath,
            boolean hasGenuineVisit,
            @Nullable Bitmap icon) {
        mTitle = title;
        mAdDisclosure = adDisclosure;
        mTargetUrl = targetUrl;
        mImagePath = imagePath;
        mHasGenuineVisit = hasGenuineVisit;
        mIcon = icon;
    }

    /** Returns a copy of this sponsored site with {@code icon} decoded from its image. */
    public SponsoredSite withIcon(Bitmap icon) {
        return new SponsoredSite(
                mTitle, mAdDisclosure, mTargetUrl, mImagePath, mHasGenuineVisit, icon);
    }

    public String getTitle() {
        return mTitle;
    }

    public String getAdDisclosure() {
        return mAdDisclosure;
    }

    public GURL getTargetUrl() {
        return mTargetUrl;
    }

    public String getImagePath() {
        return mImagePath;
    }

    public boolean hasGenuineVisit() {
        return mHasGenuineVisit;
    }

    /** Returns the icon decoded by {@link SponsoredSiteTileViewBinder#loadIcons}, if any. */
    public @Nullable Bitmap getIcon() {
        return mIcon;
    }
}
