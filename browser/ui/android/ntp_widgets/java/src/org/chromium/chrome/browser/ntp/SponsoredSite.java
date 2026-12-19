/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.ntp;

import org.jni_zero.CalledByNative;
import org.jni_zero.JniType;

import org.chromium.build.annotations.NullMarked;
import org.chromium.url.GURL;

@NullMarked
public final class SponsoredSite {
    private final String mTitle;
    private final String mAdDisclosure;
    private final GURL mTargetUrl;
    private final String mImagePath;
    private final boolean mHasGenuineVisit;

    @CalledByNative
    public SponsoredSite(
            @JniType("std::string") String title,
            @JniType("std::string") String adDisclosure,
            @JniType("GURL") GURL targetUrl,
            @JniType("std::string") String imagePath,
            boolean hasGenuineVisit) {
        mTitle = title;
        mAdDisclosure = adDisclosure;
        mTargetUrl = targetUrl;
        mImagePath = imagePath;
        mHasGenuineVisit = hasGenuineVisit;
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
}
