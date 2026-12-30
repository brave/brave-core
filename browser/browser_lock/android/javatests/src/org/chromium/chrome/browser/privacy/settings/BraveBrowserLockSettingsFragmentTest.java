/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.privacy.settings;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;
import static org.mockito.ArgumentMatchers.any;
import static org.mockito.ArgumentMatchers.anyBoolean;
import static org.mockito.ArgumentMatchers.eq;
import static org.mockito.Mockito.doAnswer;
import static org.mockito.Mockito.doReturn;
import static org.mockito.Mockito.never;
import static org.mockito.Mockito.times;
import static org.mockito.Mockito.verify;

import android.os.Bundle;

import androidx.annotation.NonNull;
import androidx.fragment.app.Fragment;
import androidx.fragment.app.FragmentFactory;
import androidx.fragment.app.testing.FragmentScenario;

import org.junit.Before;
import org.junit.Rule;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.Mock;
import org.mockito.junit.MockitoJUnit;
import org.mockito.junit.MockitoRule;
import org.robolectric.annotation.Config;

import org.chromium.base.BravePreferenceKeys;
import org.chromium.base.Callback;
import org.chromium.base.test.BaseRobolectricTestRunner;
import org.chromium.base.test.util.Features.DisableFeatures;
import org.chromium.chrome.browser.device_reauth.BiometricStatus;
import org.chromium.chrome.browser.device_reauth.DeviceAuthAvailabilityCheckerBridge;
import org.chromium.chrome.browser.device_reauth.ReauthenticatorBridge;
import org.chromium.chrome.browser.flags.ChromeFeatureList;
import org.chromium.chrome.browser.incognito.reauth.IncognitoReauthManager;
import org.chromium.chrome.browser.incognito.reauth.IncognitoReauthSettingUtils;
import org.chromium.chrome.browser.preferences.Pref;
import org.chromium.chrome.browser.privacy.BraveBrowserLockManager;
import org.chromium.chrome.browser.profiles.Profile;
import org.chromium.chrome.browser.settings.ProfileDependentSetting;
import org.chromium.components.browser_ui.settings.ChromeSwitchPreference;
import org.chromium.components.browser_ui.widget.RadioButtonWithDescription;
import org.chromium.components.prefs.PrefService;
import org.chromium.components.user_prefs.UserPrefs;

/**
 * Tests for {@link BraveBrowserLockSettingsFragment}.
 *
 * <p>Regression coverage for a bug where the "Private tabs" toggle wrote only a Brave-only pref
 * that nothing read for enforcement, silently making private-tab locking non-functional. The toggle
 * must read/write Chromium's own {@link Pref#INCOGNITO_REAUTHENTICATION_FOR_ANDROID} — the pref
 * {@link org.chromium.chrome.browser.incognito.reauth.IncognitoReauthControllerImpl} actually gates
 * on.
 *
 * <p>Also covers the "Screen capture" 3-way radio choice: it must work independently of the two
 * lock toggles, require authentication to change (except re-selecting the current option, which is
 * a native RadioGroup no-op), and revert on a failed/impossible reauth.
 */
@RunWith(BaseRobolectricTestRunner.class)
@Config(manifest = Config.NONE)
@DisableFeatures(ChromeFeatureList.INCOGNITO_SCREENSHOT)
public class BraveBrowserLockSettingsFragmentTest {
    @Rule public final MockitoRule mMockitoRule = MockitoJUnit.rule();

    @Mock private Profile mProfile;
    @Mock private PrefService mPrefService;
    @Mock private ReauthenticatorBridge mReauthenticatorBridge;

    // Mockito doesn't link a stubbed setter to a getter automatically — back the mock with real
    // state so a write is reflected by the next read, matching how the real PrefService behaves.
    private final boolean[] mIncognitoReauthPref = {false};

    @Before
    public void setUp() {
        UserPrefs.setPrefServiceForTesting(mProfile, mPrefService);
        doAnswer(invocation -> mIncognitoReauthPref[0])
                .when(mPrefService)
                .getBoolean(Pref.INCOGNITO_REAUTHENTICATION_FOR_ANDROID);
        doAnswer(
                        invocation -> {
                            mIncognitoReauthPref[0] = invocation.getArgument(1);
                            return null;
                        })
                .when(mPrefService)
                .setBoolean(eq(Pref.INCOGNITO_REAUTHENTICATION_FOR_ANDROID), anyBoolean());

        IncognitoReauthManager.setIsIncognitoReauthFeatureAvailableForTesting(true);
        IncognitoReauthSettingUtils.setIsDeviceScreenLockEnabledForTesting(true);

        ReauthenticatorBridge.setInstanceForTesting(mReauthenticatorBridge);
        doReturn(BiometricStatus.BIOMETRICS_AVAILABLE)
                .when(mReauthenticatorBridge)
                .getBiometricAvailabilityStatus();
        // IncognitoReauthManager checks whichever of these two is live depending on
        // ChromeFeatureList.DEVICE_REAUTH_REFACTOR; stub both so these tests hold regardless of
        // that flag's state.
        DeviceAuthAvailabilityCheckerBridge.setBiometricAvailabilityStatusForTesting(
                BiometricStatus.BIOMETRICS_AVAILABLE);
    }

    private void stubReauthResult(boolean success) {
        doAnswer(
                        invocation -> {
                            Callback<Boolean> callback = invocation.getArgument(0);
                            callback.onResult(success);
                            return null;
                        })
                .when(mReauthenticatorBridge)
                .reauthenticate(any());
    }

    @Test
    public void privateTabsToggle_onReauthSuccess_writesRealIncognitoReauthPref() {
        stubReauthResult(/* success= */ true);

        buildFragmentScenario()
                .onFragment(
                        fragment -> {
                            ChromeSwitchPreference switchPrivateTabs =
                                    (ChromeSwitchPreference)
                                            fragment.findPreference("browser_lock_private_tabs");
                            switchPrivateTabs.performClick();

                            verify(mPrefService)
                                    .setBoolean(
                                            Pref.INCOGNITO_REAUTHENTICATION_FOR_ANDROID,
                                            /* value= */ true);
                            assertTrue(switchPrivateTabs.isChecked());
                        });
    }

    @Test
    public void privateTabsToggle_onReauthFailure_revertsWithoutWritingPref() {
        stubReauthResult(/* success= */ false);

        buildFragmentScenario()
                .onFragment(
                        fragment -> {
                            ChromeSwitchPreference switchPrivateTabs =
                                    (ChromeSwitchPreference)
                                            fragment.findPreference("browser_lock_private_tabs");
                            switchPrivateTabs.performClick();

                            assertFalse(switchPrivateTabs.isChecked());
                            verify(mPrefService, never())
                                    .setBoolean(
                                            eq(Pref.INCOGNITO_REAUTHENTICATION_FOR_ANDROID),
                                            anyBoolean());
                        });
    }

    @Test
    public void screenshotModeRadio_defaultsToPrivateTabsOnly() {
        // Native uninitialized, and the class disables ChromeFeatures.IncognitoScreenshot as its
        // C++ default does (the field trial testing config would turn it on), so the mode
        // migrates to PRIVATE_TABS_ONLY, matching what every fresh install already had.
        buildFragmentScenario()
                .onFragment(
                        fragment -> {
                            RadioButtonWithDescription button =
                                    getScreenshotPreference(fragment)
                                            .getButton(
                                                    BravePreferenceKeys
                                                            .BRAVE_BROWSER_LOCK_SCREENSHOT_MODE_PRIVATE_TABS_ONLY);
                            assertTrue(button.isChecked());
                        });
    }

    @Test
    public void screenshotModeRadio_tappingAlreadySelected_doesNothing() {
        // Regression coverage for the explicit requirement: re-selecting the current option must
        // not go through authentication at all — a native RadioGroup leaves an already-checked
        // button's state unchanged on tap, so this never reaches the preference's change listener.
        buildFragmentScenario()
                .onFragment(
                        fragment -> {
                            getScreenshotPreference(fragment)
                                    .getButton(
                                            BravePreferenceKeys
                                                    .BRAVE_BROWSER_LOCK_SCREENSHOT_MODE_PRIVATE_TABS_ONLY)
                                    .onClick(null);

                            verify(mReauthenticatorBridge, never()).reauthenticate(any());
                            assertEquals(
                                    BravePreferenceKeys
                                            .BRAVE_BROWSER_LOCK_SCREENSHOT_MODE_PRIVATE_TABS_ONLY,
                                    BraveBrowserLockManager.getScreenshotMode());
                        });
    }

    @Test
    public void screenshotModeRadio_selectEverything_onReauthSuccess_forcesSecureWindow() {
        stubReauthResult(/* success= */ true);

        buildFragmentScenario()
                .onFragment(
                        fragment -> {
                            getScreenshotPreference(fragment)
                                    .getButton(
                                            BravePreferenceKeys
                                                    .BRAVE_BROWSER_LOCK_SCREENSHOT_MODE_EVERYTHING)
                                    .onClick(null);

                            assertEquals(
                                    BravePreferenceKeys
                                            .BRAVE_BROWSER_LOCK_SCREENSHOT_MODE_EVERYTHING,
                                    BraveBrowserLockManager.getScreenshotMode());
                            assertTrue(BraveBrowserLockManager.shouldForceSecureWindow());

                            RadioButtonWithDescription button =
                                    getScreenshotPreference(fragment)
                                            .getButton(
                                                    BravePreferenceKeys
                                                            .BRAVE_BROWSER_LOCK_SCREENSHOT_MODE_EVERYTHING);
                            assertTrue(button.isChecked());
                        });
    }

    @Test
    public void screenshotModeRadio_worksWithNoLocksEnabled() {
        // The radio choice must not require "Entire application" or "Private tabs" to already be
        // enabled — it is independently useful and already gated on its own authentication.
        stubReauthResult(/* success= */ true);

        buildFragmentScenario()
                .onFragment(
                        fragment -> {
                            assertFalse(BraveBrowserLockManager.isBrowserLockEnabled());

                            getScreenshotPreference(fragment)
                                    .getButton(
                                            BravePreferenceKeys
                                                    .BRAVE_BROWSER_LOCK_SCREENSHOT_MODE_ALLOW)
                                    .onClick(null);

                            assertEquals(
                                    BravePreferenceKeys.BRAVE_BROWSER_LOCK_SCREENSHOT_MODE_ALLOW,
                                    BraveBrowserLockManager.getScreenshotMode());
                        });
    }

    @Test
    public void screenshotModeRadio_onReauthFailure_leavesSelectionUnchanged() {
        stubReauthResult(/* success= */ false);

        buildFragmentScenario()
                .onFragment(
                        fragment -> {
                            getScreenshotPreference(fragment)
                                    .getButton(
                                            BravePreferenceKeys
                                                    .BRAVE_BROWSER_LOCK_SCREENSHOT_MODE_ALLOW)
                                    .onClick(null);

                            RadioButtonWithDescription button =
                                    getScreenshotPreference(fragment)
                                            .getButton(
                                                    BravePreferenceKeys
                                                            .BRAVE_BROWSER_LOCK_SCREENSHOT_MODE_PRIVATE_TABS_ONLY);
                            assertTrue(button.isChecked());
                            assertEquals(
                                    BravePreferenceKeys
                                            .BRAVE_BROWSER_LOCK_SCREENSHOT_MODE_PRIVATE_TABS_ONLY,
                                    BraveBrowserLockManager.getScreenshotMode());
                        });
    }

    @Test
    public void screenshotModeRadio_onReauthNotPossible_leavesSelectionUnchanged() {
        doReturn(BiometricStatus.UNAVAILABLE)
                .when(mReauthenticatorBridge)
                .getBiometricAvailabilityStatus();
        DeviceAuthAvailabilityCheckerBridge.setBiometricAvailabilityStatusForTesting(
                BiometricStatus.UNAVAILABLE);

        buildFragmentScenario()
                .onFragment(
                        fragment -> {
                            getScreenshotPreference(fragment)
                                    .getButton(
                                            BravePreferenceKeys
                                                    .BRAVE_BROWSER_LOCK_SCREENSHOT_MODE_EVERYTHING)
                                    .onClick(null);

                            RadioButtonWithDescription button =
                                    getScreenshotPreference(fragment)
                                            .getButton(
                                                    BravePreferenceKeys
                                                            .BRAVE_BROWSER_LOCK_SCREENSHOT_MODE_PRIVATE_TABS_ONLY);
                            assertTrue(button.isChecked());
                            assertFalse(BraveBrowserLockManager.shouldForceSecureWindow());
                        });
    }

    @Test
    public void screenshotModeRadio_whileReauthPending_doesNotChangeSelectionOrPrefYet() {
        // Deliberately do not stub a reauth result, so the callback never fires and the flow
        // stays pending — verifying the selection and the underlying pref only change on
        // confirmed success, never optimistically on tap.
        buildFragmentScenario()
                .onFragment(
                        fragment -> {
                            getScreenshotPreference(fragment)
                                    .getButton(
                                            BravePreferenceKeys
                                                    .BRAVE_BROWSER_LOCK_SCREENSHOT_MODE_EVERYTHING)
                                    .onClick(null);

                            RadioButtonWithDescription button =
                                    getScreenshotPreference(fragment)
                                            .getButton(
                                                    BravePreferenceKeys
                                                            .BRAVE_BROWSER_LOCK_SCREENSHOT_MODE_PRIVATE_TABS_ONLY);
                            assertTrue(button.isChecked());
                            assertEquals(
                                    BravePreferenceKeys
                                            .BRAVE_BROWSER_LOCK_SCREENSHOT_MODE_PRIVATE_TABS_ONLY,
                                    BraveBrowserLockManager.getScreenshotMode());
                            assertFalse(BraveBrowserLockManager.shouldForceSecureWindow());
                        });
    }

    @Test
    public void secondSwitchTap_whileFirstReauthPending_isRejectedAndReverted() {
        // Deliberately do not stub a reauth result, so the first flow never resolves and stays
        // "in flight" — regression coverage for rapid taps across different controls launching
        // concurrent IncognitoReauthManager flows (and therefore concurrent biometric prompts).
        buildFragmentScenario()
                .onFragment(
                        fragment -> {
                            ChromeSwitchPreference switchEntireApp =
                                    (ChromeSwitchPreference)
                                            fragment.findPreference(
                                                    "browser_lock_entire_application");
                            ChromeSwitchPreference switchPrivateTabs =
                                    (ChromeSwitchPreference)
                                            fragment.findPreference("browser_lock_private_tabs");

                            switchEntireApp.performClick();
                            switchPrivateTabs.performClick();

                            verify(mReauthenticatorBridge, times(1)).reauthenticate(any());
                            assertFalse(switchPrivateTabs.isChecked());
                            verify(mPrefService, never())
                                    .setBoolean(
                                            eq(Pref.INCOGNITO_REAUTHENTICATION_FOR_ANDROID),
                                            anyBoolean());
                        });
    }

    @Test
    public void screenshotModeTap_whileSwitchReauthPending_isRejected() {
        buildFragmentScenario()
                .onFragment(
                        fragment -> {
                            ChromeSwitchPreference switchEntireApp =
                                    (ChromeSwitchPreference)
                                            fragment.findPreference(
                                                    "browser_lock_entire_application");

                            switchEntireApp.performClick();
                            getScreenshotPreference(fragment)
                                    .getButton(
                                            BravePreferenceKeys
                                                    .BRAVE_BROWSER_LOCK_SCREENSHOT_MODE_EVERYTHING)
                                    .onClick(null);

                            verify(mReauthenticatorBridge, times(1)).reauthenticate(any());
                            assertEquals(
                                    BravePreferenceKeys
                                            .BRAVE_BROWSER_LOCK_SCREENSHOT_MODE_PRIVATE_TABS_ONLY,
                                    BraveBrowserLockManager.getScreenshotMode());
                        });
    }

    private static BraveRadioButtonGroupScreenshotModePreference getScreenshotPreference(
            BraveBrowserLockSettingsFragment fragment) {
        return (BraveRadioButtonGroupScreenshotModePreference)
                fragment.findPreference("browser_lock_screenshot_mode");
    }

    private FragmentScenario<BraveBrowserLockSettingsFragment> buildFragmentScenario() {
        return FragmentScenario.launchInContainer(
                BraveBrowserLockSettingsFragment.class,
                Bundle.EMPTY,
                org.chromium.chrome.R.style.Theme_Chromium_Settings,
                new FragmentFactory() {
                    @Override
                    public Fragment instantiate(
                            @NonNull ClassLoader classLoader, @NonNull String className) {
                        Fragment fragment = super.instantiate(classLoader, className);
                        if (fragment instanceof ProfileDependentSetting) {
                            ((ProfileDependentSetting) fragment).setProfile(mProfile);
                        }
                        return fragment;
                    }
                });
    }
}
