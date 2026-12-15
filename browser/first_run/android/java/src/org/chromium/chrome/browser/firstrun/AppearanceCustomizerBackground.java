/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */
package org.chromium.chrome.browser.firstrun;

import android.content.res.Resources;
import android.graphics.drawable.GradientDrawable;
import android.util.AttributeSet;

import org.xmlpull.v1.XmlPullParser;
import org.xmlpull.v1.XmlPullParserException;

import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;
import org.chromium.build.annotations.UsedByReflection;

import java.io.IOException;

/**
 * Background of the appearance customizer previews, inflated from appearance_customizer_background
 * by class name. It keeps the start color of the radial gradient solid for the first 60% of the
 * radius.
 */
@NullMarked
@UsedByReflection("appearance_customizer_background.xml")
public class AppearanceCustomizerBackground extends GradientDrawable {
    @UsedByReflection("appearance_customizer_background.xml")
    public AppearanceCustomizerBackground() {}

    @Override
    public void inflate(
            Resources resources,
            XmlPullParser parser,
            AttributeSet attrs,
            Resources.@Nullable Theme theme)
            throws XmlPullParserException, IOException {
        super.inflate(resources, parser, attrs, theme);

        final int[] colors = getColors();
        if (colors == null || colors.length != 2) {
            assert false : "The gradient must have a start and an end color.";
            return;
        }
        // Set once on the inflated state, which the resources cache shares with later loads.
        setColors(new int[] {colors[0], colors[0], colors[1]}, new float[] {0f, 0.6f, 1f});
    }
}
