/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.settings;

import static org.junit.Assert.assertTrue;

import android.os.Build;
import android.os.Looper;

import androidx.annotation.Nullable;
import androidx.preference.Preference;
import androidx.preference.PreferenceScreen;
import androidx.test.filters.SmallTest;

import org.junit.Assert;
import org.junit.Before;
import org.junit.Rule;
import org.junit.Test;
import org.junit.runner.RunWith;

import org.chromium.base.BraveFeatureList;
import org.chromium.base.BravePreferenceKeys;
import org.chromium.base.shared_preferences.SharedPreferencesManager;
import org.chromium.base.test.util.DoNotBatch;
import org.chromium.base.test.util.Features.DisableFeatures;
import org.chromium.base.test.util.Features.EnableFeatures;
import org.chromium.base.test.util.MinAndroidSdkLevel;
import org.chromium.base.test.util.Restriction;
import org.chromium.chrome.R;
import org.chromium.chrome.browser.appearance.settings.AppearanceSettingsFragment;
import org.chromium.chrome.browser.flags.ChromeFeatureList;
import org.chromium.chrome.browser.homepage.settings.BraveHomepageSettings;
import org.chromium.chrome.browser.preferences.ChromeSharedPreferences;
import org.chromium.chrome.browser.preferences.ProfilePreferenceKeys;
import org.chromium.chrome.browser.profiles.ProfileSharedPreferences;
import org.chromium.chrome.browser.profiles.ProfileTokenProvider;
import org.chromium.chrome.test.ChromeJUnit4ClassRunner;
import org.chromium.components.browser_ui.settings.ChromeSwitchPreference;
import org.chromium.ui.base.DeviceFormFactor;

/** Test for {@link AppearancePreferences}. */
@RunWith(ChromeJUnit4ClassRunner.class)
@DoNotBatch(reason = "Tests cannot run batched because they launch a Settings activity.")
public class BraveAppearancePreferencesTest {

    @Rule
    public final SettingsActivityTestRule<AppearancePreferences> mSettingsActivityTestRule =
            new SettingsActivityTestRule<>(AppearancePreferences.class);

    private AppearancePreferences mAppearancePreferences;

    @Before
    public void setup() {
        Looper.prepare();
    }

    // Verifies that all appearance preferences appear in the correct order. When two preferences
    // share the same order value the AndroidX Preference framework falls back to alphabetical title
    // comparison, producing locale-dependent ordering. This test catches regressions in English;
    // the test infrastructure does not support switching the app locale to reproduce e.g. French
    // or Portuguese failures directly.
    @Test
    @SmallTest
    @DisableFeatures(BraveFeatureList.BRAVE_ANDROID_TAB_GROUPS_SETTINGS)
    public void testAppearancePreferencesOrder() {
        startSettings();

        // All keys from applyOrdering() listed in expected display order. Preferences that are
        // conditionally absent (e.g. address_bar on older devices, toolbar_shortcut when adaptive
        // toolbar is disabled, show_brave_rewards_icon when Rewards is unsupported) are skipped in
        // the comparison when null.
        final String[] sortedPrefKeys = {
            AppearancePreferences.PREF_NAVIGATION_SECTION,
            AppearanceSettingsFragment.PREF_UI_THEME,
            BravePreferenceKeys.BRAVE_ANDROID_DYNAMIC_COLORS_ENABLED,
            AppearancePreferences.PREF_BRAVE_CUSTOMIZE_MENU,
            AppearanceSettingsFragment.PREF_TOOLBAR_SHORTCUT,
            AppearancePreferences.PREF_ADDRESS_BAR,
            // These two share an order value and are mutually exclusive, so one is always null.
            BravePreferenceKeys.BRAVE_BOTTOM_TOOLBAR_ENABLED_KEY,
            AppearanceSettingsFragment.PREF_BOTTOM_BAR_SWITCH,
            AppearanceSettingsFragment.PREF_HOMEPAGE,
            AppearancePreferences.PREF_ENABLE_MULTI_WINDOWS,
            AppearancePreferences.PREF_GENERAL_SECTION,
            AppearancePreferences.PREF_BRAVE_NIGHT_MODE_ENABLED,
            AppearancePreferences.PREF_BRAVE_DISABLE_SHARING_HUB,
            AppearancePreferences.PREF_SHOW_BRAVE_REWARDS_ICON,
            AppearanceSettingsFragment.PREF_BOOKMARK_BAR,
            AppearancePreferences.PREF_BRAVE_ENABLE_TAB_GROUPS,
            AppearancePreferences.PREF_SHOW_UNDO_WHEN_TABS_CLOSED,
        };

        @Nullable Preference prevPref = null;
        for (String key : sortedPrefKeys) {
            Preference pref = mAppearancePreferences.findPreference(key);
            if (pref == null) continue;
            if (prevPref == null) {
                prevPref = pref;
                continue;
            }
            assertTrue(
                    "\"" + prevPref.getTitle() + "\" should precede \"" + pref.getTitle() + "\"",
                    pref.getOrder() > prevPref.getOrder());
            prevPref = pref;
        }
    }

    @Test
    @SmallTest
    public void testDynamicColorsPreferenceAvailability() {
        startSettings();

        Preference dynamicColorsPreference =
                mAppearancePreferences.findPreference(
                        BravePreferenceKeys.BRAVE_ANDROID_DYNAMIC_COLORS_ENABLED);
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            Assert.assertNotNull(dynamicColorsPreference);
            assertTrue(dynamicColorsPreference.isVisible());
        } else {
            Assert.assertNull(dynamicColorsPreference);
        }
    }

    @Test
    @SmallTest
    @MinAndroidSdkLevel(Build.VERSION_CODES.S)
    public void testDynamicColorsInitializationDoesNotPersistDefault() {
        String key = BravePreferenceKeys.BRAVE_ANDROID_DYNAMIC_COLORS_ENABLED;
        ChromeSharedPreferences.getInstance().removeKey(key);

        startSettings();

        Assert.assertFalse(ChromeSharedPreferences.getInstance().contains(key));
    }

    // The bottom bar and Brave's own bottom controls are separate implementations with a setting
    // each, so exactly one of the two rows is on screen at any time.
    @Test
    @SmallTest
    @Restriction(DeviceFormFactor.PHONE)
    @EnableFeatures(ChromeFeatureList.ANDROID_BOTTOM_BAR)
    public void testEnableBottomBarRowShownWithAndroidBottomBar() {
        startSettings();

        Preference enableBottomBar =
                mAppearancePreferences.findPreference(
                        AppearanceSettingsFragment.PREF_BOTTOM_BAR_SWITCH);
        Assert.assertNotNull(enableBottomBar);
        assertTrue(enableBottomBar.isVisible());
        Assert.assertEquals(
                mAppearancePreferences.getString(R.string.brave_bottom_bar_setting_title),
                enableBottomBar.getTitle().toString());
        Assert.assertNull(
                mAppearancePreferences.findPreference(
                        BravePreferenceKeys.BRAVE_BOTTOM_TOOLBAR_ENABLED_KEY));
    }

    // Upstream keeps its own row under the same key while the bottom bar moves the toolbar settings
    // into Appearance, which the framework happily displays twice.
    @Test
    @SmallTest
    @Restriction(DeviceFormFactor.PHONE)
    @EnableFeatures(ChromeFeatureList.ANDROID_BOTTOM_BAR)
    public void testSingleAddressBarRowWithAndroidBottomBar() {
        startSettings();

        PreferenceScreen screen = mAppearancePreferences.getPreferenceScreen();
        int addressBarRows = 0;
        for (int i = 0; i < screen.getPreferenceCount(); i++) {
            if (AppearancePreferences.PREF_ADDRESS_BAR.equals(screen.getPreference(i).getKey())) {
                addressBarRows++;
            }
        }
        Assert.assertEquals(1, addressBarRows);
    }

    // The bottom bar moves upstream's "Homepage" row here from main settings, where it arrives
    // without an icon and pointing at the upstream fragment, which has no on/off switch.
    @Test
    @SmallTest
    @Restriction(DeviceFormFactor.PHONE)
    @EnableFeatures(ChromeFeatureList.ANDROID_BOTTOM_BAR)
    public void testHomepageRowWithAndroidBottomBar() {
        startSettings();

        Preference homepage =
                mAppearancePreferences.findPreference(AppearanceSettingsFragment.PREF_HOMEPAGE);
        Assert.assertNotNull(homepage);
        Assert.assertEquals(BraveHomepageSettings.class.getName(), homepage.getFragment());
        Assert.assertNotNull(homepage.getIcon());
    }

    @Test
    @SmallTest
    @Restriction(DeviceFormFactor.PHONE)
    @DisableFeatures(ChromeFeatureList.ANDROID_BOTTOM_BAR)
    public void testEnableBottomBarRowHiddenWithoutAndroidBottomBar() {
        startSettings();

        Assert.assertNull(
                mAppearancePreferences.findPreference(
                        AppearanceSettingsFragment.PREF_BOTTOM_BAR_SWITCH));
        Preference bottomToolbar =
                mAppearancePreferences.findPreference(
                        BravePreferenceKeys.BRAVE_BOTTOM_TOOLBAR_ENABLED_KEY);
        Assert.assertNotNull(bottomToolbar);
        assertTrue(bottomToolbar.isVisible());
    }

    // While unset the switch inherits the bottom navigation toolbar setting, so displaying it must
    // not write it out and freeze that inheritance.
    @Test
    @SmallTest
    @Restriction(DeviceFormFactor.PHONE)
    @EnableFeatures(ChromeFeatureList.ANDROID_BOTTOM_BAR)
    public void testEnableBottomBarInitializationDoesNotPersistDefault() {
        String key = ProfilePreferenceKeys.BOTTOM_BAR_ENABLED;
        SharedPreferencesManager profilePrefs =
                ProfileSharedPreferences.getForProfileToken(
                        ProfileTokenProvider.DEFAULT_PROFILE_TOKEN);
        profilePrefs.removeKey(key);
        ChromeSharedPreferences.getInstance()
                .writeBoolean(BravePreferenceKeys.BRAVE_BOTTOM_TOOLBAR_ENABLED_KEY, false);

        startSettings();

        Assert.assertFalse(profilePrefs.contains(key));
        ChromeSwitchPreference enableBottomBar =
                mAppearancePreferences.findPreference(
                        AppearanceSettingsFragment.PREF_BOTTOM_BAR_SWITCH);
        Assert.assertFalse(enableBottomBar.isChecked());

        ChromeSharedPreferences.getInstance()
                .removeKey(BravePreferenceKeys.BRAVE_BOTTOM_TOOLBAR_ENABLED_KEY);
    }

    @Test
    @SmallTest
    @DisableFeatures(BraveFeatureList.BRAVE_ANDROID_TAB_GROUPS_SETTINGS)
    public void testLegacyTabRowsShownWhenTabGroupSettingsFeatureDisabled() {
        startSettings();

        Preference enableTabGroupsPreference =
                mAppearancePreferences.findPreference(
                        AppearancePreferences.PREF_BRAVE_ENABLE_TAB_GROUPS);
        Preference showUndoWhenTabsClosedPreference =
                mAppearancePreferences.findPreference(
                        AppearancePreferences.PREF_SHOW_UNDO_WHEN_TABS_CLOSED);

        Assert.assertNotNull(enableTabGroupsPreference);
        Assert.assertNotNull(showUndoWhenTabsClosedPreference);
        assertTrue(enableTabGroupsPreference.isVisible());
        assertTrue(showUndoWhenTabsClosedPreference.isVisible());
    }

    @Test
    @SmallTest
    @EnableFeatures(BraveFeatureList.BRAVE_ANDROID_TAB_GROUPS_SETTINGS)
    public void testLegacyTabRowsHiddenWhenTabGroupSettingsFeatureEnabled() {
        startSettings();

        Assert.assertNull(
                mAppearancePreferences
                        .getPreferenceScreen()
                        .findPreference(AppearancePreferences.PREF_BRAVE_ENABLE_TAB_GROUPS));
        Assert.assertNull(
                mAppearancePreferences
                        .getPreferenceScreen()
                        .findPreference(AppearancePreferences.PREF_SHOW_UNDO_WHEN_TABS_CLOSED));
    }

    private void startSettings() {
        mSettingsActivityTestRule.startSettingsActivity();
        mAppearancePreferences = mSettingsActivityTestRule.getFragment();
        Assert.assertNotNull("SettingsActivity failed to launch.", mAppearancePreferences);
    }
}
