/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.accessibility;

import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

import org.junit.After;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.annotation.Config;

import org.chromium.base.BravePreferenceKeys;
import org.chromium.base.test.BaseRobolectricTestRunner;
import org.chromium.chrome.browser.preferences.ChromeSharedPreferences;

/** Unit tests for {@link BraveAccessibilityUtils#shouldLockToolbarForAccessibility}. */
@RunWith(BaseRobolectricTestRunner.class)
@Config(manifest = Config.NONE)
public class BraveAccessibilityUtilsTest {
    @After
    public void tearDown() {
        // Reset to default so tests don't bleed into each other.
        ChromeSharedPreferences.getInstance()
                .removeKey(BravePreferenceKeys.PREF_LOCK_TOOLBAR_FOR_ACCESSIBILITY);
    }

    @Test
    public void testDefaultsToLocked() {
        // Unset: must preserve upstream's always-locked behavior until the user opts out.
        assertTrue(BraveAccessibilityUtils.shouldLockToolbarForAccessibility());
    }

    @Test
    public void testUserCanOptOutOfTheLock() {
        ChromeSharedPreferences.getInstance()
                .writeBoolean(BravePreferenceKeys.PREF_LOCK_TOOLBAR_FOR_ACCESSIBILITY, false);
        assertFalse(BraveAccessibilityUtils.shouldLockToolbarForAccessibility());
    }

    @Test
    public void testUserCanOptBackIntoTheLock() {
        // Set to false first, then true, to prove the write path is actually exercised rather
        // than vacuously matching the fallback default.
        ChromeSharedPreferences.getInstance()
                .writeBoolean(BravePreferenceKeys.PREF_LOCK_TOOLBAR_FOR_ACCESSIBILITY, false);
        ChromeSharedPreferences.getInstance()
                .writeBoolean(BravePreferenceKeys.PREF_LOCK_TOOLBAR_FOR_ACCESSIBILITY, true);
        assertTrue(BraveAccessibilityUtils.shouldLockToolbarForAccessibility());
    }
}
