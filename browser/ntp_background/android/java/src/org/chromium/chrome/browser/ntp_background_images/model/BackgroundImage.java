/* Copyright (c) 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.ntp_background_images.model;

import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;

@NullMarked
public class BackgroundImage extends NTPImage {
    private final int mImageDrawable;
    private final int mCenterPointX;
    private final int mCenterPointY;
    private @Nullable String mImagePath;
    private @Nullable ImageCredit mImageCredit;
    // Set when the user has selected a solid color instead of an image; mutually exclusive
    // with mImagePath/mImageDrawable. Format is a "#RRGGBB" css hex string.
    private @Nullable String mColor;

    public BackgroundImage(
            int imageDrawable, int centerPointX, int centerPointY, ImageCredit imageCredit) {
        mImageDrawable = imageDrawable;
        mCenterPointX = centerPointX;
        mCenterPointY = centerPointY;
        mImageCredit = imageCredit;
        mImagePath = null;
    }

    public BackgroundImage(
            String imagePath, int centerPointX, int centerPointY, ImageCredit imageCredit) {
        mImageDrawable = 0;
        mCenterPointX = centerPointX;
        mCenterPointY = centerPointY;
        mImageCredit = imageCredit;
        mImagePath = imagePath;
    }

    public BackgroundImage(int imageDrawable, int centerPointX, int centerPointY) {
        mImageDrawable = imageDrawable;
        mCenterPointX = centerPointX;
        mCenterPointY = centerPointY;
    }

    /** Creates a flat-color background (no image). */
    public BackgroundImage(String color) {
        mImageDrawable = 0;
        mCenterPointX = 0;
        mCenterPointY = 0;
        mColor = color;
    }

    public int getImageDrawable() {
        return mImageDrawable;
    }

    public @Nullable String getImagePath() {
        return mImagePath;
    }

    public int getCenterPointX() {
        return mCenterPointX;
    }

    public int getCenterPointY() {
        return mCenterPointY;
    }

    public @Nullable ImageCredit getImageCredit() {
        return mImageCredit;
    }

    /** Returns the selected solid color as a "#RRGGBB" string, or null if this is an image. */
    public @Nullable String getColor() {
        return mColor;
    }

    public boolean isColor() {
        return mColor != null;
    }
}
