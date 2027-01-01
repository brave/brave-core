/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.screenshot_protection;

import static org.junit.Assert.assertTrue;

import org.junit.Rule;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.Mock;
import org.mockito.junit.MockitoJUnit;
import org.mockito.junit.MockitoRule;

import org.chromium.base.BravePreferenceKeys;
import org.chromium.base.test.BaseRobolectricTestRunner;
import org.chromium.chrome.browser.preferences.ChromeSharedPreferences;
import org.chromium.chrome.browser.profiles.Profile;
import org.chromium.chrome.browser.tab.MockTab;

/**
 * Regression test: {@link ScreenshotProtectionController#isScreenshotBlocked} must also block a
 * normal (non-incognito) tab when {@link
 * org.chromium.chrome.browser.privacy.BraveBrowserLockManager}'s "Entire application" lock +
 * "Prevent capture" combination is active, not just for the per-tab/enterprise-policy decision — it
 * is the sole gate for the share sheet's "Long screenshot" option, which bypasses FLAG_SECURE
 * entirely (it re-renders the page via paint preview instead of capturing the window).
 */
@RunWith(BaseRobolectricTestRunner.class)
public class BraveScreenshotProtectionControllerTest {
    @Rule public final MockitoRule mMockitoRule = MockitoJUnit.rule();

    @Mock private Profile mProfile;

    @Test
    public void isScreenshotBlocked_browserLockEntireApplication_blocksNormalTab() {
        MockTab tab = new MockTab(1, mProfile);
        ChromeSharedPreferences.getInstance()
                .writeInt(
                        BravePreferenceKeys.BRAVE_BROWSER_LOCK_SCREENSHOT_MODE,
                        BravePreferenceKeys.BRAVE_BROWSER_LOCK_SCREENSHOT_MODE_EVERYTHING);

        assertTrue(ScreenshotProtectionController.isScreenshotBlocked(tab));
    }
}
