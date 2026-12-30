/* Copyright (c) 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.ntp_background_images.model;

import org.chromium.base.Callback;
import org.chromium.chrome.browser.ntp_background_images.NTPBackgroundImagesBridge;
import org.chromium.chrome.browser.ntp_background_images.util.NTPImageUtil;
import org.chromium.chrome.browser.ntp_background_images.util.SponsoredContentUtil;

public class SponsoredTab {
    private final NTPBackgroundImagesBridge mNTPBackgroundImagesBridge;
    private NTPImage mNtpImage;
    private boolean mNTPImageReady;
    // The bridge's background revision at the time |mNtpImage| was cached. Compared on every
    // access so a tab that resolved its background before the user changed the background
    // selection in Settings picks up the change, instead of keeping it for the tab's whole
    // lifetime (see NTPBackgroundImagesBridge#getBackgroundRevision).
    private int mCachedBackgroundRevision = -1;

    public SponsoredTab(
            NTPBackgroundImagesBridge mNTPBackgroundImagesBridge, boolean allowSponsoredContent) {
        this.mNTPBackgroundImagesBridge = mNTPBackgroundImagesBridge;
    }

    public void getNTPImage(boolean allowSponsoredContent, Callback<NTPImage> callback) {
        // Return cached NTP image if available and still fresh. We maintain only one NTP image
        // per tab, but it must be re-resolved once the background selection changes.
        int backgroundRevision = mNTPBackgroundImagesBridge.getBackgroundRevision();
        if (mNTPImageReady && mCachedBackgroundRevision == backgroundRevision) {
            callback.onResult(mNtpImage);
            return;
        }
        mCachedBackgroundRevision = backgroundRevision;

        NTPImageUtil.getNTPImage(
                mNTPBackgroundImagesBridge,
                allowSponsoredContent,
                ntpImage -> getNTPImageCallback(ntpImage, callback));
    }

    private void getNTPImageCallback(NTPImage ntpImage, Callback<NTPImage> callback) {
        mNtpImage = ntpImage;

        if (mNtpImage == null) {
            mNtpImage = SponsoredContentUtil.getBackgroundImage();
        } else if (mNtpImage instanceof Wallpaper) {
            Wallpaper wallpaper = (Wallpaper) mNtpImage;
            if (wallpaper == null) {
                mNtpImage = SponsoredContentUtil.getBackgroundImage();
            }
        }

        mNTPImageReady = true;
        callback.onResult(mNtpImage);
    }
}
