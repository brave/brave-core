/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.privacy.settings;

import static org.chromium.build.NullUtil.assumeNonNull;

import android.content.Context;
import android.os.Bundle;

import org.chromium.base.BravePreferenceKeys;
import org.chromium.base.supplier.MonotonicObservableSupplier;
import org.chromium.base.supplier.ObservableSuppliers;
import org.chromium.base.supplier.SettableMonotonicObservableSupplier;
import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.browser.incognito.reauth.IncognitoReauthManager;
import org.chromium.chrome.browser.incognito.reauth.IncognitoReauthSettingUtils;
import org.chromium.chrome.browser.preferences.ChromeSharedPreferences;
import org.chromium.chrome.browser.preferences.Pref;
import org.chromium.chrome.browser.privacy.BraveBrowserLockManager;
import org.chromium.chrome.browser.privacy.R;
import org.chromium.chrome.browser.profiles.Profile;
import org.chromium.chrome.browser.settings.ChromeBaseSettingsFragment;
import org.chromium.components.browser_ui.settings.ChromeSwitchPreference;
import org.chromium.components.browser_ui.settings.SettingsUtils;
import org.chromium.components.browser_ui.settings.search.BaseSearchIndexProvider;
import org.chromium.components.browser_ui.settings.search.SettingsIndexData;
import org.chromium.components.user_prefs.UserPrefs;

/**
 * Settings screen for the browser-wide biometric lock. Each lock target (entire application,
 * private tabs only) has its own independent toggle — both can be enabled simultaneously.
 *
 * <p>The "Private tabs" toggle is backed by Chromium's own {@link
 * Pref#INCOGNITO_REAUTHENTICATION_FOR_ANDROID} pref (the same pref driving {@link
 * org.chromium.chrome.browser.incognito.reauth.IncognitoReauthControllerImpl}), not a Brave-only
 * pref — this is the pref that actually gates per-tab incognito reauth.
 *
 * <p>A "Screen capture" section presents a 3-way radio choice ({@link
 * BraveBrowserLockManager#getScreenshotMode()}), independent of the two lock toggles above —
 * changing it also requires authentication, so there is no need to gate its availability on
 * anything else being locked first.
 *
 * <p>This fragment is only reachable when a device screen lock is configured; the main settings
 * item redirects to OS security settings instead when none is set up.
 *
 * <p>Only one reauth flow runs at a time across all three controls — rapid taps while one is
 * pending are rejected (and any control that optimistically changed on tap is reverted) rather than
 * launching a second, concurrent {@link IncognitoReauthManager}.
 */
@NullMarked
public class BraveBrowserLockSettingsFragment extends ChromeBaseSettingsFragment {
    private static final String PREF_ENTIRE_APPLICATION = "browser_lock_entire_application";
    private static final String PREF_PRIVATE_TABS = "browser_lock_private_tabs";
    private static final String PREF_SCREENSHOT_MODE = "browser_lock_screenshot_mode";

    private final SettableMonotonicObservableSupplier<String> mPageTitle =
            ObservableSuppliers.createMonotonic();

    // Guards against rapid taps across any of the three controls below launching concurrent
    // reauth flows (each would create its own IncognitoReauthManager/biometric prompt).
    private boolean mReauthInFlight;

    // This fragment's preferences are indexed from brave_browser_lock_preferences.xml.
    public static final BaseSearchIndexProvider SEARCH_INDEX_DATA_PROVIDER =
            new BaseSearchIndexProvider(
                    BraveBrowserLockSettingsFragment.class.getName(),
                    R.xml.brave_browser_lock_preferences) {
                @Override
                public void updateDynamicPreferences(Context context, SettingsIndexData indexData) {
                    // BraveMainPreferencesBase already removes the "Browser lock" entry point
                    // when unreachable, which also orphans these sub-items via
                    // SettingsIndexData#resolveIndex's reachability pruning — but that's an
                    // indirect mechanism this provider doesn't control. Removing them explicitly
                    // here keeps them hidden even if that pruning ever stops applying.
                    if (!IncognitoReauthManager.isIncognitoReauthFeatureAvailable()
                            || !IncognitoReauthSettingUtils.isDeviceScreenLockEnabled()) {
                        indexData.removeEntry(getUniqueId(PREF_ENTIRE_APPLICATION));
                        indexData.removeEntry(getUniqueId(PREF_PRIVATE_TABS));
                        indexData.removeEntry(getUniqueId(PREF_SCREENSHOT_MODE));
                    }
                }
            };

    @Override
    public MonotonicObservableSupplier<String> getPageTitle() {
        return mPageTitle;
    }

    @Override
    public @AnimationType int getAnimationType() {
        return AnimationType.PROPERTY;
    }

    @Override
    public void onCreatePreferences(@Nullable Bundle savedInstanceState, @Nullable String rootKey) {
        SettingsUtils.addPreferencesFromResource(this, R.xml.brave_browser_lock_preferences);
        mPageTitle.set(getString(R.string.brave_browser_lock_settings_title));

        boolean available =
                IncognitoReauthManager.isIncognitoReauthFeatureAvailable()
                        && IncognitoReauthSettingUtils.isDeviceScreenLockEnabled();

        ChromeSwitchPreference entireAppPref =
                (ChromeSwitchPreference) findPreference(PREF_ENTIRE_APPLICATION);
        ChromeSwitchPreference privateTabsPref =
                (ChromeSwitchPreference) findPreference(PREF_PRIVATE_TABS);
        BraveRadioButtonGroupScreenshotModePreference screenshotPref =
                (BraveRadioButtonGroupScreenshotModePreference)
                        findPreference(PREF_SCREENSHOT_MODE);
        assumeNonNull(entireAppPref);
        assumeNonNull(privateTabsPref);
        assumeNonNull(screenshotPref);

        entireAppPref.setEnabled(available);
        privateTabsPref.setEnabled(available);
        screenshotPref.setEnabled(available);

        entireAppPref.setChecked(isEntireAppEnabled());
        privateTabsPref.setChecked(isPrivateTabsEnabled(getProfile()));
        screenshotPref.initialize(BraveBrowserLockManager.getScreenshotMode());

        entireAppPref.setOnPreferenceChangeListener(
                (preference, newValue) ->
                        onToggleChanged(
                                entireAppPref,
                                BravePreferenceKeys.BRAVE_BROWSER_LOCK,
                                (boolean) newValue));
        privateTabsPref.setOnPreferenceChangeListener(
                (preference, newValue) ->
                        onPrivateTabsToggleChanged(privateTabsPref, (boolean) newValue));
        screenshotPref.setOnPreferenceChangeListener(
                (preference, newValue) -> {
                    onScreenshotModeChanged(screenshotPref, (int) newValue);
                    return false;
                });
    }

    // Returns the value TwoStatePreference.onClick() should apply: true lets it optimistically
    // flip to isChecked; false leaves the switch exactly as it was. onIncognitoReauthSuccess
    // below never calls preference.setChecked() itself — the "true" return is the only apply on
    // that path, by design — but IncognitoReauthManager may resolve either synchronously or
    // asynchronously, and finish() (shared by the failure/not-possible paths) must handle both:
    // if it runs asynchronously, this method has already returned true and the switch has
    // already optimistically flipped, so finish()'s own preference.setChecked(previous) call is
    // what reverts it; if it runs synchronously (e.g. in tests, where the reauth bridge is
    // mocked), this method hasn't returned yet, and acceptFlip's false is what's needed instead
    // — returning true there would make onClick() clobber finish()'s revert right after.
    // The same contract applies to onPrivateTabsToggleChanged below.
    private boolean onToggleChanged(
            ChromeSwitchPreference preference, String prefKey, boolean isChecked) {
        boolean previous = ChromeSharedPreferences.getInstance().readBoolean(prefKey, false);
        if (previous == isChecked) return true;
        if (mReauthInFlight) return false;
        mReauthInFlight = true;

        boolean[] acceptFlip = {true};
        IncognitoReauthManager reauth = new IncognitoReauthManager(requireActivity(), getProfile());
        reauth.startReauthenticationFlow(
                new IncognitoReauthManager.IncognitoReauthCallback() {
                    @Override
                    public void onIncognitoReauthNotPossible() {
                        finish();
                    }

                    @Override
                    public void onIncognitoReauthSuccess() {
                        mReauthInFlight = false;
                        reauth.destroy();
                        ChromeSharedPreferences.getInstance().writeBoolean(prefKey, isChecked);
                    }

                    @Override
                    public void onIncognitoReauthFailure() {
                        finish();
                    }

                    private void finish() {
                        mReauthInFlight = false;
                        reauth.destroy();
                        acceptFlip[0] = false;
                        if (isAdded()) preference.setChecked(previous);
                    }
                });
        return acceptFlip[0];
    }

    private boolean onPrivateTabsToggleChanged(
            ChromeSwitchPreference preference, boolean isChecked) {
        Profile profile = getProfile();
        boolean previous = isPrivateTabsEnabled(profile);
        if (previous == isChecked) return true;
        if (mReauthInFlight) return false;
        mReauthInFlight = true;

        boolean[] acceptFlip = {true};
        IncognitoReauthManager reauth = new IncognitoReauthManager(requireActivity(), profile);
        reauth.startReauthenticationFlow(
                new IncognitoReauthManager.IncognitoReauthCallback() {
                    @Override
                    public void onIncognitoReauthNotPossible() {
                        finish();
                    }

                    @Override
                    public void onIncognitoReauthSuccess() {
                        mReauthInFlight = false;
                        reauth.destroy();
                        UserPrefs.get(profile)
                                .setBoolean(Pref.INCOGNITO_REAUTHENTICATION_FOR_ANDROID, isChecked);
                    }

                    @Override
                    public void onIncognitoReauthFailure() {
                        finish();
                    }

                    private void finish() {
                        mReauthInFlight = false;
                        reauth.destroy();
                        acceptFlip[0] = false;
                        if (isAdded()) preference.setChecked(previous);
                    }
                });
        return acceptFlip[0];
    }

    private void onScreenshotModeChanged(
            BraveRadioButtonGroupScreenshotModePreference preference, int newMode) {
        int previous = BraveBrowserLockManager.getScreenshotMode();
        if (previous == newMode) return;
        if (mReauthInFlight) {
            preference.updateSelection(previous);
            return;
        }
        mReauthInFlight = true;
        // This intentionally behaves unlike the two switches above, which stay optimistically
        // flipped while reauth is pending (matching upstream's own IncognitoReauthSettingSwitch
        // Preference): a native RadioButton/RadioGroup flips its own checked state on tap before
        // any listener runs, with no "ask, then apply" gate to lean on like TwoStatePreference
        // has, so there's no way to keep the tapped option showing selected during the pending
        // window — it's reverted immediately here and only re-applied below once reauth
        // actually succeeds.
        preference.updateSelection(previous);

        IncognitoReauthManager reauth = new IncognitoReauthManager(requireActivity(), getProfile());
        reauth.startReauthenticationFlow(
                new IncognitoReauthManager.IncognitoReauthCallback() {
                    @Override
                    public void onIncognitoReauthNotPossible() {
                        finish();
                    }

                    @Override
                    public void onIncognitoReauthSuccess() {
                        mReauthInFlight = false;
                        reauth.destroy();
                        BraveBrowserLockManager.setScreenshotMode(newMode, getActivity());
                        if (isAdded()) preference.updateSelection(newMode);
                    }

                    @Override
                    public void onIncognitoReauthFailure() {
                        finish();
                    }

                    private void finish() {
                        mReauthInFlight = false;
                        reauth.destroy();
                        if (isAdded()) preference.updateSelection(previous);
                    }
                });
    }

    private static boolean isEntireAppEnabled() {
        return ChromeSharedPreferences.getInstance()
                .readBoolean(BravePreferenceKeys.BRAVE_BROWSER_LOCK, false);
    }

    private static boolean isPrivateTabsEnabled(Profile profile) {
        return UserPrefs.get(profile).getBoolean(Pref.INCOGNITO_REAUTHENTICATION_FOR_ANDROID);
    }
}
