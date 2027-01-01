/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.util;

import static org.junit.Assert.assertEquals;

import android.graphics.BitmapFactory;

import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.annotation.Config;

import org.chromium.base.test.BaseRobolectricTestRunner;

/**
 * Tests {@link ImageUtils#calculateInSampleSize}, the downsampling math used to avoid decoding
 * full-resolution background images into memory.
 */
@RunWith(BaseRobolectricTestRunner.class)
@Config(manifest = Config.NONE)
public class ImageUtilsTest {
    @Test
    public void calculateInSampleSize_imageSmallerThanTarget_returnsOne() {
        BitmapFactory.Options options = new BitmapFactory.Options();
        options.outWidth = 200;
        options.outHeight = 100;

        assertEquals(1, ImageUtils.calculateInSampleSize(options, 800, 600));
    }

    @Test
    public void calculateInSampleSize_imageFourTimesLargerThanTarget_downsamplesByFour() {
        BitmapFactory.Options options = new BitmapFactory.Options();
        options.outWidth = 4000;
        options.outHeight = 3000;

        assertEquals(4, ImageUtils.calculateInSampleSize(options, 1000, 750));
    }

    @Test
    public void
            calculateInSampleSize_heightAlreadyWithinTarget_doesNotDownsampleDespiteWideWidth() {
        // The loop only keeps halving while BOTH dimensions stay above their own target after
        // halving. Height (100) is already far below its target (1000) before the loop even
        // starts, so it never runs - even though width (3000) alone exceeds its target. This
        // documents real, non-obvious behavior: downsampling is gated by whichever dimension is
        // tighter relative to its own target, not "halve if any dimension exceeds its target".
        BitmapFactory.Options options = new BitmapFactory.Options();
        options.outWidth = 3000;
        options.outHeight = 100;

        assertEquals(1, ImageUtils.calculateInSampleSize(options, 1000, 1000));
    }
}
