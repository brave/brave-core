/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.ui.bottombar;

import static org.junit.Assert.assertEquals;
import static org.mockito.Mockito.when;

import org.junit.After;
import org.junit.Before;
import org.junit.Rule;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.Mock;
import org.mockito.junit.MockitoJUnit;
import org.mockito.junit.MockitoRule;
import org.mockito.quality.Strictness;
import org.robolectric.annotation.Config;

import org.chromium.base.BravePreferenceKeys;
import org.chromium.base.ContextUtils;
import org.chromium.base.test.BaseRobolectricTestRunner;
import org.chromium.base.test.util.Features.DisableFeatures;
import org.chromium.base.test.util.Features.EnableFeatures;
import org.chromium.chrome.browser.flags.ChromeFeatureList;
import org.chromium.chrome.browser.preferences.ChromeSharedPreferences;
import org.chromium.chrome.browser.preferences.ProfilePreferenceKeys;
import org.chromium.chrome.browser.profiles.Profile;
import org.chromium.chrome.browser.profiles.ProfileManager;
import org.chromium.chrome.browser.profiles.ProfileSharedPreferences;
import org.chromium.chrome.browser.toolbar.ToolbarVariationUtils;

/**
 * Unit tests for the bottom bar setting's Brave defaults.
 *
 * <p>These fail if a rebase drops the BottomBarConfigUtils patch.
 */
@RunWith(BaseRobolectricTestRunner.class)
@Config(manifest = Config.NONE)
public class BraveBottomBarUserPrefsTest {
    @Rule public MockitoRule mMockitoRule = MockitoJUnit.rule().strictness(Strictness.STRICT_STUBS);

    @Mock private Profile mProfile;

    @Before
    public void setUp() {
        when(mProfile.getBaseName()).thenReturn(ProfileManager.DEFAULT_PROFILE_BASE_NAME);
    }

    /** Returns the Default profile, as {@link BottomBarConfigUtils} resolves it. */
    private Profile getProfile() {
        when(mProfile.getOriginalProfile()).thenReturn(mProfile);
        return mProfile;
    }

    @After
    public void tearDown() {
        ProfileSharedPreferences.get(mProfile).removeKey(ProfilePreferenceKeys.BOTTOM_BAR_ENABLED);
        ProfileSharedPreferences.get(mProfile)
                .removeKey(ProfilePreferenceKeys.BOTTOM_BAR_DEFAULT_PIN_STATE);
        ChromeSharedPreferences.getInstance()
                .removeKey(BravePreferenceKeys.BRAVE_ENABLE_BOTTOM_BAR);
        ChromeSharedPreferences.getInstance()
                .removeKey(BravePreferenceKeys.BRAVE_BOTTOM_TOOLBAR_ENABLED_KEY);
    }

    private void setFormerBottomBarSetting(boolean enabled) {
        ChromeSharedPreferences.getInstance()
                .writeBoolean(BravePreferenceKeys.BRAVE_ENABLE_BOTTOM_BAR, enabled);
    }

    private void setBottomToolbarSetting(boolean enabled) {
        ChromeSharedPreferences.getInstance()
                .writeBoolean(BravePreferenceKeys.BRAVE_BOTTOM_TOOLBAR_ENABLED_KEY, enabled);
    }

    private void assertBottomBarGates(boolean expected) {
        assertEquals(
                "BottomBarConfigUtils.isBottomBarEnabled",
                expected,
                BottomBarConfigUtils.isBottomBarEnabled(ContextUtils.getApplicationContext()));
        // The refactor has to follow the bottom bar, otherwise neither bar carries the tab switcher
        // and app menu buttons.
        assertEquals(
                "ToolbarVariationUtils.isToolbarUiRefactorEnabled",
                expected,
                ToolbarVariationUtils.isToolbarUiRefactorEnabled(
                        ContextUtils.getApplicationContext()));
    }

    @Test
    @EnableFeatures(ChromeFeatureList.ANDROID_BOTTOM_BAR)
    public void testEnabledWhenNoSettingIsSet() {
        assertBottomBarGates(true);
    }

    @Test
    @EnableFeatures(ChromeFeatureList.ANDROID_BOTTOM_BAR)
    public void testUnsetSettingInheritsFormerBottomBarSettingOff() {
        setFormerBottomBarSetting(false);
        assertBottomBarGates(false);
    }

    @Test
    @EnableFeatures(ChromeFeatureList.ANDROID_BOTTOM_BAR)
    public void testUnsetSettingInheritsBottomToolbarSettingOff() {
        setBottomToolbarSetting(false);
        assertBottomBarGates(false);
    }

    @Test
    @EnableFeatures(ChromeFeatureList.ANDROID_BOTTOM_BAR)
    public void testPinnedDefaultKeepsFormerBottomBarSettingOff() {
        setFormerBottomBarSetting(false);
        BottomBarConfigUtils.maybePinDefaultUserEnabled(getProfile());
        assertBottomBarGates(false);
    }

    @Test
    @EnableFeatures(ChromeFeatureList.ANDROID_BOTTOM_BAR)
    public void testPinnedDefaultKeepsBottomToolbarSettingOn() {
        ChromeFeatureList.sAndroidBottomBarDefaultUserEnabled.setForTesting(false);
        setBottomToolbarSetting(true);
        BottomBarConfigUtils.maybePinDefaultUserEnabled(getProfile());
        assertBottomBarGates(true);
    }

    @Test
    @EnableFeatures(ChromeFeatureList.ANDROID_BOTTOM_BAR)
    public void testFormerBottomBarSettingOverridesBottomToolbarSetting() {
        setBottomToolbarSetting(false);
        setFormerBottomBarSetting(true);
        assertBottomBarGates(true);
    }

    @Test
    @EnableFeatures(ChromeFeatureList.ANDROID_BOTTOM_BAR)
    public void testSettingOverridesBraveDefaults() {
        setFormerBottomBarSetting(false);
        setBottomToolbarSetting(false);
        BottomBarConfigUtils.setBottomBarUserEnabled(getProfile(), true);
        assertBottomBarGates(true);

        BottomBarConfigUtils.setBottomBarUserEnabled(getProfile(), false);
        assertBottomBarGates(false);
    }

    @Test
    @DisableFeatures(ChromeFeatureList.ANDROID_BOTTOM_BAR)
    public void testSettingOnDoesNotEnableBottomBarWithoutFlag() {
        BottomBarConfigUtils.setBottomBarUserEnabled(getProfile(), true);
        assertBottomBarGates(false);
    }
}
