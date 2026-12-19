/* Copyright (c) 2025 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.toolbar.adaptive.settings;

import static org.mockito.Mockito.when;

import static org.chromium.chrome.browser.preferences.ProfilePreferenceKeys.BOTTOM_BAR_ENABLED;

import android.os.Bundle;
import android.util.Pair;
import android.view.View;

import androidx.annotation.NonNull;
import androidx.fragment.app.Fragment;
import androidx.fragment.app.FragmentFactory;
import androidx.fragment.app.testing.FragmentScenario;

import org.junit.After;
import org.junit.Assert;
import org.junit.Before;
import org.junit.Rule;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.Mock;
import org.mockito.junit.MockitoJUnit;
import org.mockito.junit.MockitoRule;
import org.robolectric.annotation.Config;

import org.chromium.base.test.BaseRobolectricTestRunner;
import org.chromium.base.test.util.Features.EnableFeatures;
import org.chromium.chrome.browser.flags.ChromeFeatureList;
import org.chromium.chrome.browser.glic.GlicEnabling;
import org.chromium.chrome.browser.glic.GlicEnablingJni;
import org.chromium.chrome.browser.omnibox.voice.VoiceRecognitionUtil;
import org.chromium.chrome.browser.preferences.Pref;
import org.chromium.chrome.browser.profiles.Profile;
import org.chromium.chrome.browser.profiles.ProfileManager;
import org.chromium.chrome.browser.profiles.ProfileSharedPreferences;
import org.chromium.chrome.browser.profiles.ProfileTokenProvider;
import org.chromium.chrome.browser.search_engines.TemplateUrlServiceFactory;
import org.chromium.chrome.browser.settings.ProfileDependentSetting;
import org.chromium.chrome.browser.signin.services.UnifiedConsentServiceBridge;
import org.chromium.chrome.browser.toolbar.R;
import org.chromium.chrome.browser.toolbar.adaptive.AdaptiveToolbarButtonVariant;
import org.chromium.chrome.browser.toolbar.adaptive.AdaptiveToolbarStatePredictor;
import org.chromium.chrome.browser.toolbar.adaptive.BraveAdaptiveToolbarPrefs;
import org.chromium.components.browser_ui.settings.ChromeSwitchPreference;
import org.chromium.components.browser_ui.widget.RadioButtonWithDescription;
import org.chromium.components.prefs.PrefService;
import org.chromium.components.search_engines.TemplateUrlService;
import org.chromium.components.user_prefs.UserPrefs;

import java.util.List;

/** Tests for {@link AdaptiveToolbarSettingsFragment}. */
@RunWith(BaseRobolectricTestRunner.class)
@Config(manifest = Config.NONE)
public class BraveAdaptiveToolbarSettingsFragmentTest {

    @Rule public final MockitoRule mMockitoRule = MockitoJUnit.rule();
    @Mock Profile mProfile;
    @Mock private TemplateUrlService mTemplateUrlService;
    @Mock private GlicEnabling.Natives mGlicEnablingNatives;

    // Unset prefs read as unset, so Brave's defaults apply.
    private final PrefService mPrefService = PrefService.createForTesting();
    private ChromeSwitchPreference mSwitchPreference;
    private RadioButtonGroupAdaptiveToolbarPreference mRadioPreference;

    @Before
    public void setUpTest() throws Exception {
        UserPrefs.setPrefServiceForTesting(mProfile, mPrefService);
        when(mProfile.getOriginalProfile()).thenReturn(mProfile);
        when(mProfile.getBaseName()).thenReturn(ProfileManager.DEFAULT_PROFILE_BASE_NAME);

        GlicEnablingJni.setInstanceForTesting(mGlicEnablingNatives);

        AdaptiveToolbarStatePredictor.setSegmentationResultsForTesting(
                new Pair<>(
                        false,
                        List.of(
                                AdaptiveToolbarButtonVariant.NEW_TAB,
                                AdaptiveToolbarButtonVariant.SHARE)));

        VoiceRecognitionUtil.setIsVoiceSearchEnabledForTesting(true);
        UnifiedConsentServiceBridge.setUrlKeyedAnonymizedDataCollectionEnabled(true);

        TemplateUrlServiceFactory.setInstanceForTesting(mTemplateUrlService);
        BraveRadioButtonGroupAdaptiveToolbarPreference.setIsJunitTesting(true);
    }

    @After
    public void tearDownTest() throws Exception {
        AdaptiveToolbarStatePredictor.setSegmentationResultsForTesting(null);
        ProfileSharedPreferences.getForProfileToken(ProfileTokenProvider.DEFAULT_PROFILE_TOKEN)
                .removeKey(BOTTOM_BAR_ENABLED);
        BraveRadioButtonGroupAdaptiveToolbarPreference.setWalletDisabledByPolicy(false);
    }

    @Test
    public void testWalletHiddenWhenDisabledByPolicy() {
        BraveRadioButtonGroupAdaptiveToolbarPreference.setWalletDisabledByPolicy(true);

        FragmentScenario<AdaptiveToolbarSettingsFragment> scenario = buildFragmentScenario();
        scenario.onFragment(
                fragment -> {
                    mRadioPreference =
                            (RadioButtonGroupAdaptiveToolbarPreference)
                                    fragment.findPreference(
                                            AdaptiveToolbarSettingsFragment
                                                    .PREF_ADAPTIVE_RADIO_GROUP);

                    Assert.assertEquals(
                            View.GONE,
                            getButton(AdaptiveToolbarButtonVariant.WALLET).getVisibility());
                });
    }

    @Test
    @EnableFeatures(ChromeFeatureList.ANDROID_BOTTOM_BAR)
    public void testNewTabAvailableWithBottomBar() {
        ProfileSharedPreferences.getForProfileToken(ProfileTokenProvider.DEFAULT_PROFILE_TOKEN)
                .writeBoolean(BOTTOM_BAR_ENABLED, true);
        mPrefService.setBoolean(Pref.ADAPTIVE_TOOLBAR_CUSTOMIZATION_ENABLED, true);
        mPrefService.setInteger(
                Pref.ADAPTIVE_TOOLBAR_CUSTOMIZATION_SETTING, AdaptiveToolbarButtonVariant.NEW_TAB);

        FragmentScenario<AdaptiveToolbarSettingsFragment> scenario = buildFragmentScenario();
        scenario.onFragment(
                fragment -> {
                    mRadioPreference =
                            (RadioButtonGroupAdaptiveToolbarPreference)
                                    fragment.findPreference(
                                            AdaptiveToolbarSettingsFragment
                                                    .PREF_ADAPTIVE_RADIO_GROUP);

                    Assert.assertEquals(
                            View.VISIBLE,
                            getButton(AdaptiveToolbarButtonVariant.NEW_TAB).getVisibility());
                    assertButtonCheckedCorrectly("New tab", AdaptiveToolbarButtonVariant.NEW_TAB);
                    Assert.assertEquals(
                            AdaptiveToolbarButtonVariant.NEW_TAB, mRadioPreference.getSelection());
                });
    }

    @Test
    public void testSelectShortcuts() {
        FragmentScenario<AdaptiveToolbarSettingsFragment> scenario = buildFragmentScenario();
        scenario.onFragment(
                fragment -> {
                    mSwitchPreference =
                            (ChromeSwitchPreference)
                                    fragment.findPreference(
                                            AdaptiveToolbarSettingsFragment
                                                    .PREF_TOOLBAR_SHORTCUT_SWITCH);
                    mRadioPreference =
                            (RadioButtonGroupAdaptiveToolbarPreference)
                                    fragment.findPreference(
                                            AdaptiveToolbarSettingsFragment
                                                    .PREF_ADAPTIVE_RADIO_GROUP);

                    Assert.assertFalse(
                            mPrefService.hasPrefPath(Pref.ADAPTIVE_TOOLBAR_CUSTOMIZATION_ENABLED));
                    Assert.assertFalse(
                            BraveAdaptiveToolbarPrefs.isCustomizationPreferenceEnabled(mProfile));

                    mSwitchPreference.performClick();
                    Assert.assertTrue(
                            BraveAdaptiveToolbarPrefs.isCustomizationPreferenceEnabled(mProfile));
                    Assert.assertTrue(
                            mPrefService.getBoolean(Pref.ADAPTIVE_TOOLBAR_CUSTOMIZATION_ENABLED));

                    int expectedDefaultShortcut = AdaptiveToolbarButtonVariant.NEW_TAB;
                    Assert.assertEquals(
                            "Incorrect default setting.",
                            expectedDefaultShortcut,
                            BraveAdaptiveToolbarPrefs.getCustomizationSetting(mProfile));
                    assertButtonCheckedCorrectly("Based on your usage", expectedDefaultShortcut);

                    // Check that Auto button is not visible.
                    Assert.assertEquals(
                            R.id.adaptive_option_based_on_usage,
                            getButton(AdaptiveToolbarButtonVariant.AUTO).getId());
                    Assert.assertFalse(
                            getButton(AdaptiveToolbarButtonVariant.AUTO).isVisibleToUser());

                    // Select New tab
                    Assert.assertEquals(
                            R.id.adaptive_option_new_tab,
                            getButton(AdaptiveToolbarButtonVariant.NEW_TAB).getId());
                    selectButton(AdaptiveToolbarButtonVariant.NEW_TAB);
                    assertButtonCheckedCorrectly("New tab", AdaptiveToolbarButtonVariant.NEW_TAB);
                    Assert.assertEquals(
                            AdaptiveToolbarButtonVariant.NEW_TAB, mRadioPreference.getSelection());
                    Assert.assertEquals(
                            AdaptiveToolbarButtonVariant.NEW_TAB,
                            mPrefService.getInteger(Pref.ADAPTIVE_TOOLBAR_CUSTOMIZATION_SETTING));

                    // Select Share
                    Assert.assertEquals(
                            R.id.adaptive_option_share,
                            getButton(AdaptiveToolbarButtonVariant.SHARE).getId());
                    selectButton(AdaptiveToolbarButtonVariant.SHARE);
                    assertButtonCheckedCorrectly("Share", AdaptiveToolbarButtonVariant.SHARE);
                    Assert.assertEquals(
                            AdaptiveToolbarButtonVariant.SHARE, mRadioPreference.getSelection());
                    Assert.assertEquals(
                            AdaptiveToolbarButtonVariant.SHARE,
                            mPrefService.getInteger(Pref.ADAPTIVE_TOOLBAR_CUSTOMIZATION_SETTING));

                    // Select Voice search
                    Assert.assertEquals(
                            R.id.adaptive_option_voice_search,
                            getButton(AdaptiveToolbarButtonVariant.VOICE).getId());
                    selectButton(AdaptiveToolbarButtonVariant.VOICE);
                    assertButtonCheckedCorrectly(
                            "Voice search", AdaptiveToolbarButtonVariant.VOICE);
                    Assert.assertEquals(
                            AdaptiveToolbarButtonVariant.VOICE, mRadioPreference.getSelection());
                    Assert.assertEquals(
                            AdaptiveToolbarButtonVariant.VOICE,
                            mPrefService.getInteger(Pref.ADAPTIVE_TOOLBAR_CUSTOMIZATION_SETTING));

                    // All toolbar variants (upstream and Brave) are persisted to prefs as
                    // integers. Upstream guards against shifts by using explicit numeric
                    // assignments in the header. Brave values must do the same — if they are
                    // defined implicitly and upstream inserts a new entry above them, the whole
                    // range shifts and users lose their saved setting.
                    Assert.assertEquals(17, AdaptiveToolbarButtonVariant.BOOKMARKS);
                    Assert.assertEquals(18, AdaptiveToolbarButtonVariant.HISTORY);
                    Assert.assertEquals(19, AdaptiveToolbarButtonVariant.DOWNLOADS);
                    Assert.assertEquals(20, AdaptiveToolbarButtonVariant.PLAYLIST);
                    Assert.assertEquals(21, AdaptiveToolbarButtonVariant.LEO);
                    Assert.assertEquals(22, AdaptiveToolbarButtonVariant.WALLET);
                    Assert.assertEquals(23, AdaptiveToolbarButtonVariant.NEWS);
                    Assert.assertEquals(24, AdaptiveToolbarButtonVariant.GLIC);
                    Assert.assertEquals(25, AdaptiveToolbarButtonVariant.TTC);
                    Assert.assertEquals(26, AdaptiveToolbarButtonVariant.ASK_GOOGLE);
                    Assert.assertEquals(
                            AdaptiveToolbarButtonVariant.ASK_GOOGLE,
                            AdaptiveToolbarButtonVariant.MAX_VALUE);

                    // Test Bookmarks button
                    Assert.assertEquals(
                            R.id.adaptive_option_bookmarks,
                            getButton(AdaptiveToolbarButtonVariant.BOOKMARKS).getId());
                    selectButton(AdaptiveToolbarButtonVariant.BOOKMARKS);
                    assertButtonCheckedCorrectly(
                            "Bookmarks", AdaptiveToolbarButtonVariant.BOOKMARKS);
                    Assert.assertEquals(
                            AdaptiveToolbarButtonVariant.BOOKMARKS,
                            mRadioPreference.getSelection());
                    Assert.assertEquals(
                            AdaptiveToolbarButtonVariant.BOOKMARKS,
                            mPrefService.getInteger(Pref.ADAPTIVE_TOOLBAR_CUSTOMIZATION_SETTING));

                    // Test History button
                    Assert.assertEquals(
                            R.id.adaptive_option_history,
                            getButton(AdaptiveToolbarButtonVariant.HISTORY).getId());
                    selectButton(AdaptiveToolbarButtonVariant.HISTORY);
                    assertButtonCheckedCorrectly("History", AdaptiveToolbarButtonVariant.HISTORY);
                    Assert.assertEquals(
                            AdaptiveToolbarButtonVariant.HISTORY, mRadioPreference.getSelection());
                    Assert.assertEquals(
                            AdaptiveToolbarButtonVariant.HISTORY,
                            mPrefService.getInteger(Pref.ADAPTIVE_TOOLBAR_CUSTOMIZATION_SETTING));

                    // Test Downloads button
                    Assert.assertEquals(
                            R.id.adaptive_option_downloads,
                            getButton(AdaptiveToolbarButtonVariant.DOWNLOADS).getId());
                    selectButton(AdaptiveToolbarButtonVariant.DOWNLOADS);
                    assertButtonCheckedCorrectly(
                            "Downloads", AdaptiveToolbarButtonVariant.DOWNLOADS);
                    Assert.assertEquals(
                            AdaptiveToolbarButtonVariant.DOWNLOADS,
                            mRadioPreference.getSelection());
                    Assert.assertEquals(
                            AdaptiveToolbarButtonVariant.DOWNLOADS,
                            mPrefService.getInteger(Pref.ADAPTIVE_TOOLBAR_CUSTOMIZATION_SETTING));

                    // Test Leo AI button
                    Assert.assertEquals(
                            R.id.adaptive_option_brave_leo,
                            getButton(AdaptiveToolbarButtonVariant.LEO).getId());
                    selectButton(AdaptiveToolbarButtonVariant.LEO);
                    assertButtonCheckedCorrectly("Leo AI", AdaptiveToolbarButtonVariant.LEO);
                    Assert.assertEquals(
                            AdaptiveToolbarButtonVariant.LEO, mRadioPreference.getSelection());
                    Assert.assertEquals(
                            AdaptiveToolbarButtonVariant.LEO,
                            mPrefService.getInteger(Pref.ADAPTIVE_TOOLBAR_CUSTOMIZATION_SETTING));

                    // Test Wallet button
                    Assert.assertEquals(
                            R.id.adaptive_option_brave_wallet,
                            getButton(AdaptiveToolbarButtonVariant.WALLET).getId());
                    selectButton(AdaptiveToolbarButtonVariant.WALLET);
                    assertButtonCheckedCorrectly(
                            "Brave Wallet", AdaptiveToolbarButtonVariant.WALLET);
                    Assert.assertEquals(
                            AdaptiveToolbarButtonVariant.WALLET, mRadioPreference.getSelection());
                    Assert.assertEquals(
                            AdaptiveToolbarButtonVariant.WALLET,
                            mPrefService.getInteger(Pref.ADAPTIVE_TOOLBAR_CUSTOMIZATION_SETTING));
                });
    }

    private RadioButtonWithDescription getButton(@AdaptiveToolbarButtonVariant int type) {
        return (RadioButtonWithDescription) mRadioPreference.getButton(type);
    }

    private void selectButton(@AdaptiveToolbarButtonVariant int type) {
        getButton(type).onClick(null);
    }

    private boolean isRestUnchecked(@AdaptiveToolbarButtonVariant int selectedType) {
        for (int i = 0; i <= AdaptiveToolbarButtonVariant.MAX_VALUE; i++) {
            RadioButtonWithDescription button = getButton(i);
            if (i != selectedType && button != null && button.isChecked()) {
                return false;
            }
        }
        return true;
    }

    private void assertButtonCheckedCorrectly(
            String buttonTitle, @AdaptiveToolbarButtonVariant int type) {
        Assert.assertTrue(buttonTitle + " button should be checked.", getButton(type).isChecked());
        Assert.assertTrue(
                "Buttons except " + buttonTitle + " should be unchecked.", isRestUnchecked(type));
    }

    private FragmentScenario<AdaptiveToolbarSettingsFragment> buildFragmentScenario() {
        return FragmentScenario.launchInContainer(
                AdaptiveToolbarSettingsFragment.class,
                Bundle.EMPTY,
                R.style.Theme_Chromium_Settings,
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
