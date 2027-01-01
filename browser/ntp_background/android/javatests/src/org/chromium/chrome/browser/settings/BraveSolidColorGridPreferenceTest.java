/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.settings;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertTrue;

import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.annotation.Config;

import org.chromium.base.test.BaseRobolectricTestRunner;

import java.util.Arrays;
import java.util.HashSet;
import java.util.List;
import java.util.Set;

/** Tests {@link BraveSolidColorGridPreference}'s static color-palette helpers. */
@RunWith(BaseRobolectricTestRunner.class)
@Config(manifest = Config.NONE)
public class BraveSolidColorGridPreferenceTest {
    // Mirrors desktop's `solidBackgrounds` palette
    // (browser/resources/brave_new_tab_page_refresh/state/background_store.ts). Keep in sync
    // manually if that palette ever changes.
    private static final List<String> EXPECTED_COLORS =
            Arrays.asList(
                    "#5B5C63", "#000000", "#151E9A", "#2197F9", "#1FC3DC", "#086582", "#67D4B4",
                    "#077D5A", "#3C790B", "#AFCE57", "#F0CB44", "#F28A29", "#FC798F", "#C1226E",
                    "#FAB5EE", "#C0C4FF", "#9677EE", "#5433B0", "#4A000C");

    @Test
    public void getDefaultColor_matchesDesktopSolidPreviewBackground() {
        assertEquals("#151E9A", BraveSolidColorGridPreference.getDefaultColor());
    }

    @Test
    public void getRandomColor_alwaysReturnsAColorFromThePalette() {
        for (int i = 0; i < 100; i++) {
            String color = BraveSolidColorGridPreference.getRandomColor();
            assertTrue(
                    "getRandomColor() returned " + color + ", not in the expected palette",
                    EXPECTED_COLORS.contains(color));
        }
    }

    @Test
    public void getRandomColor_eventuallyProducesMoreThanOneDistinctValue() {
        Set<String> seen = new HashSet<>();
        for (int i = 0; i < 100; i++) {
            seen.add(BraveSolidColorGridPreference.getRandomColor());
        }
        assertTrue(
                "getRandomColor() returned the same value on every one of 100 calls",
                seen.size() > 1);
    }
}
