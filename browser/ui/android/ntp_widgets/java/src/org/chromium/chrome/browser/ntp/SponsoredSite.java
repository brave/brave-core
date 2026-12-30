/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.ntp;

import org.jni_zero.CalledByNative;
import org.jni_zero.JniType;

import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;
import org.chromium.url.GURL;

import java.util.List;
import java.util.Objects;

@NullMarked
public final class SponsoredSite {
    private final String mTitle;
    private final String mAdDisclosure;
    private final GURL mTargetUrl;
    private final String mImagePath;
    private final List<GURL> mReplacedTopSites;

    @CalledByNative
    public SponsoredSite(
            @JniType("std::string") String title,
            @JniType("std::string") String adDisclosure,
            @JniType("GURL") GURL targetUrl,
            @JniType("std::string") String imagePath,
            @JniType("std::vector<GURL>") List<GURL> replacedTopSites) {
        mTitle = title;
        mAdDisclosure = adDisclosure;
        mTargetUrl = targetUrl;
        mImagePath = imagePath;
        mReplacedTopSites = replacedTopSites;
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

    /** Returns the top sites this sponsored site replaces on the new tab page. */
    public List<GURL> getReplacedTopSites() {
        return mReplacedTopSites;
    }

    @Override
    public boolean equals(@Nullable Object other) {
        if (this == other) return true;
        if (!(other instanceof SponsoredSite sponsoredSite)) return false;
        return mTitle.equals(sponsoredSite.mTitle)
                && mAdDisclosure.equals(sponsoredSite.mAdDisclosure)
                && mTargetUrl.equals(sponsoredSite.mTargetUrl)
                && mImagePath.equals(sponsoredSite.mImagePath)
                && mReplacedTopSites.equals(sponsoredSite.mReplacedTopSites);
    }

    @Override
    public int hashCode() {
        return Objects.hash(mTitle, mAdDisclosure, mTargetUrl, mImagePath, mReplacedTopSites);
    }
}
