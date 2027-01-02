/* Copyright (c) 2019 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.settings;

import android.content.Context;
import android.os.Build;
import android.os.Bundle;

import androidx.preference.Preference;
import androidx.preference.PreferenceGroupAdapter;
import androidx.preference.PreferenceScreen;

import org.chromium.base.BraveFeatureList;
import org.chromium.base.BravePreferenceKeys;
import org.chromium.base.ContextUtils;
import org.chromium.brave.browser.customize_menu.CustomizeBraveMenu;
import org.chromium.build.annotations.NonNull;
import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.R;
import org.chromium.chrome.browser.BraveFeatureUtil;
import org.chromium.chrome.browser.BraveRelaunchUtils;
import org.chromium.chrome.browser.BraveRewardsNativeWorker;
import org.chromium.chrome.browser.BraveRewardsObserver;
import org.chromium.chrome.browser.BraveRewardsPolicy;
import org.chromium.chrome.browser.appearance.settings.AppearanceSettingsFragment;
import org.chromium.chrome.browser.bookmarks.bar.BookmarkBarUtils;
import org.chromium.chrome.browser.brave_leo.BraveLeoPrefUtils;
import org.chromium.chrome.browser.crypto_wallet.BraveWalletPolicy;
import org.chromium.chrome.browser.flags.ChromeFeatureList;
import org.chromium.chrome.browser.flags.ChromeFeatures;
import org.chromium.chrome.browser.homepage.HomepageManager;
import org.chromium.chrome.browser.homepage.settings.BraveHomepageSettings;
import org.chromium.chrome.browser.multiwindow.BraveMultiWindowDialogFragment;
import org.chromium.chrome.browser.multiwindow.BraveMultiWindowUtils;
import org.chromium.chrome.browser.multiwindow.MultiInstanceManager.PersistedInstanceType;
import org.chromium.chrome.browser.multiwindow.MultiWindowUtils;
import org.chromium.chrome.browser.ntp.NtpUtil;
import org.chromium.chrome.browser.preferences.ChromeSharedPreferences;
import org.chromium.chrome.browser.profiles.Profile;
import org.chromium.chrome.browser.settings.search.ChromeBaseSearchIndexProvider;
import org.chromium.chrome.browser.tasks.tab_management.BraveTabUiFeatureUtilities;
import org.chromium.chrome.browser.theme.BraveDynamicColors;
import org.chromium.chrome.browser.toolbar.ToolbarPositionController;
import org.chromium.chrome.browser.toolbar.adaptive.AdaptiveToolbarButtonVariant;
import org.chromium.chrome.browser.toolbar.adaptive.AdaptiveToolbarPrefs;
import org.chromium.chrome.browser.toolbar.adaptive.BraveAdaptiveToolbarPrefs;
import org.chromium.chrome.browser.toolbar.adaptive.settings.BraveRadioButtonGroupAdaptiveToolbarPreference;
import org.chromium.chrome.browser.toolbar.bottom.BottomToolbarConfiguration;
import org.chromium.chrome.browser.toolbar.settings.AddressBarSettingsFragment;
import org.chromium.chrome.browser.ui.bottombar.BottomBarConfigUtils;
import org.chromium.chrome.browser.ui.vertical_tabs.VerticalTabUtils;
import org.chromium.components.browser_ui.settings.ChromeSwitchPreference;
import org.chromium.components.browser_ui.settings.SettingsUtils;
import org.chromium.components.browser_ui.settings.search.PreferenceParser;
import org.chromium.components.browser_ui.settings.search.SearchIndexProvider;
import org.chromium.components.browser_ui.settings.search.SettingsIndexData;
import org.chromium.ui.base.DeviceFormFactor;

import java.util.Map;

public class AppearancePreferences extends AppearanceSettingsFragment
        implements Preference.OnPreferenceChangeListener, BraveRewardsObserver {
    /* package */ static final String PREF_NAVIGATION_SECTION = "navigation_section";
    /* package */ static final String PREF_GENERAL_SECTION = "general_section";
    public static final String PREF_SHOW_BRAVE_REWARDS_ICON = "show_brave_rewards_icon";
    public static final String PREF_ADDRESS_BAR = "address_bar";
    /* package */ static final String PREF_BRAVE_NIGHT_MODE_ENABLED =
            "brave_night_mode_enabled_key";
    /* package */ static final String PREF_BRAVE_DISABLE_SHARING_HUB = "brave_disable_sharing_hub";
    /* package */ static final String PREF_BRAVE_ENABLE_TAB_GROUPS = "brave_enable_tab_groups";
    /* package */ static final String PREF_ENABLE_MULTI_WINDOWS = "enable_multi_windows";
    /* package */ static final String PREF_SHOW_UNDO_WHEN_TABS_CLOSED =
            "show_undo_when_tabs_closed";
    /* package */ static final String PREF_BRAVE_CUSTOMIZE_MENU = "brave_customize_menu";

    private BraveRewardsNativeWorker mBraveRewardsNativeWorker;

    @Override
    protected @NonNull PreferenceGroupAdapter onCreateAdapter(
            @NonNull PreferenceScreen preferenceScreen) {
        return new BraveSettingsPreferenceGroupAdapter(preferenceScreen);
    }

    @Override
    public void onCreatePreferences(@Nullable Bundle savedInstanceState, @Nullable String rootKey) {
        super.onCreatePreferences(savedInstanceState, rootKey);

        // Upstream has its own "Address bar" row under the same key, kept while kAndroidBottomBar
        // moves the toolbar settings into Appearance. Drop it, otherwise the screen shows both and
        // findPreference() below resolves to upstream's row, leaving Brave's unstyled.
        removePreferenceIfPresent(PREF_ADDRESS_BAR);

        SettingsUtils.addPreferencesFromResource(this, R.xml.brave_appearance_preferences);

        // Forward the custom menu item keys from appearance to custom menu item preference screen.
        CustomizeBraveMenu.propagateMenuItemExtras(
                findPreference(PREF_BRAVE_CUSTOMIZE_MENU), getArguments());

        boolean isTablet =
                DeviceFormFactor.isNonMultiDisplayContextOnTablet(
                        ContextUtils.getApplicationContext());
        // The bottom navigation toolbar is not available on tablets. Off tablets it has two
        // implementations with a switch each - Brave's own bottom controls, and upstream's bottom
        // bar, whose switch upstream removes itself while the flag is off.
        if (isTablet || BottomToolbarConfiguration.isAndroidBottomBarEnabled()) {
            removePreferenceIfPresent(BravePreferenceKeys.BRAVE_BOTTOM_TOOLBAR_ENABLED_KEY);
        }

        mBraveRewardsNativeWorker = BraveRewardsNativeWorker.getInstance();
        if (mBraveRewardsNativeWorker == null || !mBraveRewardsNativeWorker.isSupported()) {
            removePreferenceIfPresent(PREF_SHOW_BRAVE_REWARDS_ICON);
        }

        if (!new BraveMultiWindowUtils().shouldShowEnableWindow(getActivity())) {
            removePreferenceIfPresent(PREF_ENABLE_MULTI_WINDOWS);
        }

        if (!ToolbarPositionController.isToolbarPositionCustomizationEnabled(getContext(), false)) {
            removePreferenceIfPresent(PREF_ADDRESS_BAR);
        }

        // The bottom bar moves upstream's "Homepage" row here from main settings, where Brave
        // points it at its own fragment to expose the on/off switch.
        Preference homepage = findPreference(AppearanceSettingsFragment.PREF_HOMEPAGE);
        if (homepage != null) {
            homepage.setFragment(BraveHomepageSettings.class.getName());
        }

        setPreferenceVisibleIfPresent(
                PREF_BRAVE_DISABLE_SHARING_HUB, shouldShowSharingHubPreference());

        if (BraveDynamicColors.isDynamicColorsAvailable()) {
            setPreferenceVisibleIfPresent(
                    BravePreferenceKeys.BRAVE_ANDROID_DYNAMIC_COLORS_ENABLED, true);
        } else {
            removePreferenceIfPresent(BravePreferenceKeys.BRAVE_ANDROID_DYNAMIC_COLORS_ENABLED);
        }

        if (BraveTabUiFeatureUtilities.isBraveAndroidTabGroupsSettingsFeatureEnabled()) {
            removePreferenceIfPresent(PREF_BRAVE_ENABLE_TAB_GROUPS);
            removePreferenceIfPresent(PREF_SHOW_UNDO_WHEN_TABS_CLOSED);
        } else {
            setPreferenceVisibleIfPresent(PREF_BRAVE_ENABLE_TAB_GROUPS, true);
            setPreferenceVisibleIfPresent(PREF_SHOW_UNDO_WHEN_TABS_CLOSED, true);
        }

        applyOrdering();
    }

    @Override
    public String getMainMenuKey() {
        return "brave_appearance";
    }

    private void removePreferenceIfPresent(String key) {
        Preference preference = getPreferenceScreen().findPreference(key);
        if (preference != null) getPreferenceScreen().removePreference(preference);
    }

    private void setPreferenceVisibleIfPresent(String key, boolean visible) {
        Preference preference = getPreferenceScreen().findPreference(key);
        if (preference != null) {
            preference.setVisible(visible);
        }
    }

    @Override
    public void onActivityCreated(Bundle savedInstanceState) {
        super.onActivityCreated(savedInstanceState);

        ChromeSwitchPreference showBraveRewardsIconPref =
                (ChromeSwitchPreference) findPreference(PREF_SHOW_BRAVE_REWARDS_ICON);
        if (showBraveRewardsIconPref != null) {
            showBraveRewardsIconPref.setChecked(NtpUtil.shouldShowRewardsIcon());
            showBraveRewardsIconPref.setOnPreferenceChangeListener(this);
        }

        Preference nightModeEnabled = findPreference(PREF_BRAVE_NIGHT_MODE_ENABLED);
        nightModeEnabled.setOnPreferenceChangeListener(this);
        if (nightModeEnabled instanceof ChromeSwitchPreference) {
            ((ChromeSwitchPreference) nightModeEnabled)
                    .setChecked(ChromeFeatureList.isEnabled(
                            BraveFeatureList.FORCE_WEB_CONTENTS_DARK_MODE));
        }

        Preference enableBottomToolbar =
                findPreference(BravePreferenceKeys.BRAVE_BOTTOM_TOOLBAR_ENABLED_KEY);
        if (enableBottomToolbar != null) {
            enableBottomToolbar.setOnPreferenceChangeListener(this);
        }

        ChromeSwitchPreference dynamicColorsPref =
                (ChromeSwitchPreference)
                        findPreference(BravePreferenceKeys.BRAVE_ANDROID_DYNAMIC_COLORS_ENABLED);
        if (dynamicColorsPref != null) {
            dynamicColorsPref.setChecked(BraveDynamicColors.isDynamicColorsEnabled());
            dynamicColorsPref.setOnPreferenceChangeListener(this);
        }

        Preference sharingHub = findPreference(PREF_BRAVE_DISABLE_SHARING_HUB);
        if (sharingHub != null) {
            sharingHub.setOnPreferenceChangeListener(this);
            if (sharingHub instanceof ChromeSwitchPreference) {
                ((ChromeSwitchPreference) sharingHub).setChecked(isSharingHubEnabled());
            }
        }

        Preference enableTabGroups = findPreference(PREF_BRAVE_ENABLE_TAB_GROUPS);
        if (enableTabGroups != null) {
            enableTabGroups.setOnPreferenceChangeListener(this);
            if (enableTabGroups instanceof ChromeSwitchPreference) {
                ((ChromeSwitchPreference) enableTabGroups)
                        .setChecked(BraveTabUiFeatureUtilities.isBraveTabGroupsEnabled());
            }
        }

        Preference enableMultiWindow = findPreference(PREF_ENABLE_MULTI_WINDOWS);
        if (enableMultiWindow != null) {
            enableMultiWindow.setOnPreferenceChangeListener(this);
            if (enableMultiWindow instanceof ChromeSwitchPreference) {
                ((ChromeSwitchPreference) enableMultiWindow)
                        .setChecked(BraveMultiWindowUtils.shouldEnableMultiWindows());
            }
        }

        ChromeSwitchPreference showUndoButtonOnTabClosed =
                (ChromeSwitchPreference) findPreference(PREF_SHOW_UNDO_WHEN_TABS_CLOSED);
        if (showUndoButtonOnTabClosed != null) {
            showUndoButtonOnTabClosed.setOnPreferenceChangeListener(this);
            ((ChromeSwitchPreference) showUndoButtonOnTabClosed)
                    .setChecked(
                            ChromeSharedPreferences.getInstance()
                                    .readBoolean(
                                            BravePreferenceKeys.SHOW_UNDO_WHEN_TABS_CLOSED, true));
        }
    }

    @Override
    public void onStart() {
        if (mBraveRewardsNativeWorker != null) {
            mBraveRewardsNativeWorker.addObserver(this);
        }
        super.onStart();

        // Check if Brave Rewards is disabled by policy and hide the icon preference if so
        checkRewardsPolicyAndUpdatePreference();

        // Check if Leo or Wallet are disabled by policy for toolbar shortcut settings
        checkLeoPolicyForToolbarShortcut();
        checkWalletPolicyForToolbarShortcut();

        if (ToolbarPositionController.isToolbarPositionCustomizationEnabled(getContext(), false)) {
            updatePreferenceTitle(
                    PREF_ADDRESS_BAR, AddressBarSettingsFragment.getTitle(getContext()));
            updatePreferenceIcon(
                    PREF_ADDRESS_BAR,
                    BottomToolbarConfiguration.isToolbarTopAnchored()
                            ? R.drawable.ic_browser_mobile_tabs_top
                            : R.drawable.ic_browser_mobile_tabs_bottom);
        }

        Preference enableBottomToolbar =
                findPreference(BravePreferenceKeys.BRAVE_BOTTOM_TOOLBAR_ENABLED_KEY);
        if (enableBottomToolbar instanceof ChromeSwitchPreference) {
            if (BottomToolbarConfiguration.isToolbarTopAnchored()) {
                boolean isTablet =
                        DeviceFormFactor.isNonMultiDisplayContextOnTablet(
                                ContextUtils.getApplicationContext());
                ((ChromeSwitchPreference) enableBottomToolbar)
                        .setChecked(
                                !isTablet
                                        && BottomToolbarConfiguration
                                                .isBraveBottomControlsEnabled());
            }
            if (BottomToolbarConfiguration.isToolbarBottomAnchored()) {
                updatePreferenceSummary(
                        BravePreferenceKeys.BRAVE_BOTTOM_TOOLBAR_ENABLED_KEY,
                        R.string.brave_bottom_navigation_toolbar_disabled_summary);
            } else {
                updatePreferenceSummary(
                        BravePreferenceKeys.BRAVE_BOTTOM_TOOLBAR_ENABLED_KEY,
                        R.string.bottom_toolbar_summary);
            }
            ((ChromeSwitchPreference) enableBottomToolbar)
                    .setEnabled(BottomToolbarConfiguration.isToolbarTopAnchored());
        }

        updatePreferenceTitle(
                AppearanceSettingsFragment.PREF_BOTTOM_BAR_SWITCH,
                getString(R.string.brave_bottom_bar_setting_title));
        updatePreferenceIcon(
                AppearanceSettingsFragment.PREF_BOTTOM_BAR_SWITCH,
                R.drawable.ic_browser_mobile_bottom_toolbar);

        updatePreferenceIcon(
                AppearanceSettingsFragment.PREF_TOOLBAR_SHORTCUT,
                R.drawable.ic_browser_customizable_shortcut);

        updatePreferenceIcon(AppearanceSettingsFragment.PREF_HOMEPAGE, R.drawable.ic_browser_home);

        // Update the UI theme preference icon.
        updatePreferenceIcon(AppearanceSettingsFragment.PREF_UI_THEME, R.drawable.ic_theme_system);

        // The bookmarks bar NTP feature picks which of these two rows is on the screen (a page
        // link when enabled, a switch when disabled). The other is not found and is skipped.
        updatePreferenceIcon(
                AppearanceSettingsFragment.PREF_BOOKMARK_BAR, R.drawable.ic_product_bookmarks);
        updatePreferenceIcon(
                AppearanceSettingsFragment.PREF_BOOKMARK_BAR_SWITCH,
                R.drawable.ic_product_bookmarks);
    }

    @Override
    public void onStop() {
        if (mBraveRewardsNativeWorker != null) {
            mBraveRewardsNativeWorker.removeObserver(this);
        }
        super.onStop();
    }

    @Override
    public boolean onPreferenceChange(Preference preference, Object newValue) {
        String key = preference.getKey();
        boolean shouldRelaunch = false;
        if (BravePreferenceKeys.BRAVE_BOTTOM_TOOLBAR_ENABLED_KEY.equals(key)) {
            Boolean originalStatus = BottomToolbarConfiguration.isBraveBottomControlsEnabled();
            updatePreferenceSummary(
                    BravePreferenceKeys.BRAVE_BOTTOM_TOOLBAR_ENABLED_KEY,
                    R.string.bottom_toolbar_summary);
            ChromeSharedPreferences.getInstance()
                    .writeBoolean(
                            BravePreferenceKeys.BRAVE_BOTTOM_TOOLBAR_ENABLED_KEY, !originalStatus);
            shouldRelaunch = true;
        } else if (PREF_SHOW_BRAVE_REWARDS_ICON.equals(key)) {
            ChromeSharedPreferences.getInstance()
                    .writeBoolean(PREF_SHOW_BRAVE_REWARDS_ICON, (boolean) newValue);
            shouldRelaunch = true;
        } else if (PREF_BRAVE_NIGHT_MODE_ENABLED.equals(key)) {
            BraveFeatureUtil.enableFeature(
                    BraveFeatureList.ENABLE_FORCE_DARK, (boolean) newValue, true);
            shouldRelaunch = true;
        } else if (BravePreferenceKeys.BRAVE_ANDROID_DYNAMIC_COLORS_ENABLED.equals(key)) {
            ChromeSharedPreferences.getInstance().writeBoolean(key, (boolean) newValue);
            shouldRelaunch = true;
        } else if (PREF_BRAVE_DISABLE_SHARING_HUB.equals(key)) {
            setSharingHubEnabled((boolean) newValue);
        } else if (PREF_BRAVE_ENABLE_TAB_GROUPS.equals(key)) {
            ChromeSharedPreferences.getInstance()
                    .writeBoolean(BravePreferenceKeys.BRAVE_TAB_GROUPS_ENABLED, (boolean) newValue);
        } else if (PREF_ENABLE_MULTI_WINDOWS.equals(key)) {
            if (!(boolean) newValue) {
                if (MultiWindowUtils.getInstanceCount(PersistedInstanceType.ACTIVE) > 1) {
                    BraveMultiWindowDialogFragment dialogFragment =
                            BraveMultiWindowDialogFragment.newInstance();
                    BraveMultiWindowDialogFragment.DismissListener dismissListener =
                            new BraveMultiWindowDialogFragment.DismissListener() {
                                @Override
                                public void onDismiss() {
                                    if (MultiWindowUtils.getInstanceCount(
                                                    PersistedInstanceType.ACTIVE)
                                            == 1) {
                                        if (preference instanceof ChromeSwitchPreference) {
                                            ((ChromeSwitchPreference) preference).setChecked(false);
                                            BraveMultiWindowUtils.updateEnableMultiWindows(false);
                                        }
                                    }
                                }
                            };
                    dialogFragment.setDismissListener(dismissListener);

                    dialogFragment.show(
                            getActivity().getSupportFragmentManager(),
                            "BraveMultiWindowDialogFragment");

                    return false;
                }
            }
            BraveMultiWindowUtils.updateEnableMultiWindows((boolean) newValue);
        } else if (PREF_SHOW_UNDO_WHEN_TABS_CLOSED.equals(key)) {
            ChromeSharedPreferences.getInstance()
                    .writeBoolean(
                            BravePreferenceKeys.SHOW_UNDO_WHEN_TABS_CLOSED, (boolean) newValue);
        }
        if (shouldRelaunch) {
            BraveRelaunchUtils.askForRelaunch(getActivity());
        }

        return true;
    }

    private static boolean isSharingHubEnabled() {
        return !ChromeSharedPreferences.getInstance()
                .readBoolean(BravePreferenceKeys.BRAVE_DISABLE_SHARING_HUB, false);
    }

    private static void setSharingHubEnabled(boolean enabled) {
        // The persisted pref predates the positive "Sharing Hub" UI label, so we invert the value.
        ChromeSharedPreferences.getInstance()
                .writeBoolean(BravePreferenceKeys.BRAVE_DISABLE_SHARING_HUB, !enabled);
    }

    private static boolean shouldShowSharingHubPreference() {
        return Build.VERSION.SDK_INT < Build.VERSION_CODES.UPSIDE_DOWN_CAKE;
    }

    private void updatePreferenceIcon(String preferenceString, int drawable) {
        Preference preference = findPreference(preferenceString);
        if (preference != null) {
            preference.setIcon(drawable);
        }
    }

    private void updatePreferenceTitle(String preferenceString, CharSequence title) {
        Preference preference = findPreference(preferenceString);
        if (preference != null) {
            preference.setTitle(title);
        }
    }

    private void updatePreferenceSummary(String preferenceString, int summaryId) {
        Preference preference = findPreference(preferenceString);
        if (preference != null) {
            preference.setSummary(summaryId);
        }
    }

    // Both XMLs (upstream and brave) independently assign sequential order values starting from 0,
    // causing collisions. Setting all preferences to explicit unique values prevents alphabetical
    // tie-breaking, which would otherwise produce language-dependent ordering.
    private void applyOrdering() {
        setPreferenceOrder(PREF_NAVIGATION_SECTION, 0);
        setPreferenceOrder(AppearanceSettingsFragment.PREF_UI_THEME, 1);
        setPreferenceOrder(BravePreferenceKeys.BRAVE_ANDROID_DYNAMIC_COLORS_ENABLED, 2);
        setPreferenceOrder(PREF_BRAVE_CUSTOMIZE_MENU, 3);
        setPreferenceOrder(AppearanceSettingsFragment.PREF_TOOLBAR_SHORTCUT, 4);
        setPreferenceOrder(PREF_ADDRESS_BAR, 5);
        // Only one of the two bottom navigation toolbar switches is present, so they share a slot.
        setPreferenceOrder(BravePreferenceKeys.BRAVE_BOTTOM_TOOLBAR_ENABLED_KEY, 6);
        setPreferenceOrder(AppearanceSettingsFragment.PREF_BOTTOM_BAR_SWITCH, 6);
        setPreferenceOrder(AppearanceSettingsFragment.PREF_HOMEPAGE, 7);
        setPreferenceOrder(PREF_ENABLE_MULTI_WINDOWS, 8);
        setPreferenceOrder(PREF_GENERAL_SECTION, 9);
        setPreferenceOrder(PREF_BRAVE_NIGHT_MODE_ENABLED, 10);
        setPreferenceOrder(PREF_BRAVE_DISABLE_SHARING_HUB, 11);
        setPreferenceOrder(PREF_SHOW_BRAVE_REWARDS_ICON, 12);
        setPreferenceOrder(AppearanceSettingsFragment.PREF_BOOKMARK_BAR, 13);
        setPreferenceOrder(PREF_BRAVE_ENABLE_TAB_GROUPS, 14);
        setPreferenceOrder(PREF_SHOW_UNDO_WHEN_TABS_CLOSED, 15);
    }

    private void setPreferenceOrder(String key, int order) {
        Preference preference = findPreference(key);
        if (preference != null) {
            preference.setOrder(order);
        }
    }

    /**
     * Checks if Brave Rewards is disabled by policy and removes related preferences if so. This
     * ensures that when Brave Rewards is disabled, users cannot toggle rewards-related settings in
     * the appearance settings.
     */
    private void checkRewardsPolicyAndUpdatePreference() {
        if (BraveRewardsPolicy.isDisabledByPolicy(getProfile())) {
            // Policy disables Brave Rewards - remove rewards-related preferences
            removePreferenceIfPresent(PREF_SHOW_BRAVE_REWARDS_ICON);
        }
    }

    /**
     * Checks if Leo AI is disabled by policy and updates the static flag in
     * BraveRadioButtonGroupAdaptiveToolbarPreference. This is checked before the user can navigate
     * to toolbar shortcut settings, so the flag will be set when the preference screen opens.
     */
    private void checkLeoPolicyForToolbarShortcut() {
        boolean isDisabled = BraveLeoPrefUtils.isLeoDisabledByPolicy(getProfile());
        BraveRadioButtonGroupAdaptiveToolbarPreference.setLeoDisabledByPolicy(isDisabled);
        if (isDisabled) {
            resetToolbarShortcutIfSelected(getProfile(), AdaptiveToolbarButtonVariant.LEO);
        }
    }

    /**
     * Checks if Wallet is disabled by policy and updates the static flag in
     * BraveRadioButtonGroupAdaptiveToolbarPreference. This is checked before the user can navigate
     * to toolbar shortcut settings, so the flag will be set when the preference screen opens.
     */
    private void checkWalletPolicyForToolbarShortcut() {
        boolean isDisabled = BraveWalletPolicy.isDisabledByPolicy(getProfile());
        BraveRadioButtonGroupAdaptiveToolbarPreference.setWalletDisabledByPolicy(isDisabled);
        if (isDisabled) {
            resetToolbarShortcutIfSelected(getProfile(), AdaptiveToolbarButtonVariant.WALLET);
        }
    }

    /** Resets the toolbar shortcut to its default if the given one, now disabled, was selected. */
    private static void resetToolbarShortcutIfSelected(
            Profile profile, @AdaptiveToolbarButtonVariant int disabledVariant) {
        if (BraveAdaptiveToolbarPrefs.getCustomizationSetting(profile) != disabledVariant) {
            return;
        }
        @AdaptiveToolbarButtonVariant
        int defaultVariant =
                DeviceFormFactor.isNonMultiDisplayContextOnTablet(
                                ContextUtils.getApplicationContext())
                        ? AdaptiveToolbarButtonVariant.SHARE
                        : AdaptiveToolbarButtonVariant.NEW_TAB;
        AdaptiveToolbarPrefs.saveToolbarButtonManualOverride(profile, defaultVariant);
    }

    public static final ChromeBaseSearchIndexProvider SEARCH_INDEX_DATA_PROVIDER =
            new ChromeBaseSearchIndexProvider(
                    AppearancePreferences.class.getName(), R.xml.appearance_preferences) {

                @Override
                public void initPreferenceXml(
                        Context context,
                        Profile profile,
                        SettingsIndexData indexData,
                        Map<String, SearchIndexProvider> providerMap) {
                    super.initPreferenceXml(context, profile, indexData, providerMap);
                    // Brave's appearance XML carries its own "Address bar" row, which upstream
                    // also has now. Drop the upstream entry so re-parsing the key below is not a
                    // duplicate ID.
                    indexData.removeEntryForKey(
                            AppearancePreferences.class.getName(), PREF_ADDRESS_BAR);
                    // Brave never offers Gemini, so its toolbar toggle is never shown.
                    indexData.removeEntryForKey(
                            AppearancePreferences.class.getName(),
                            AppearanceSettingsFragment.PREF_GLIC_BOTTOM_BAR_BUTTON_SWITCH);
                    // Unless the bottom bar moves the "Homepage" row here, Brave keeps it in main
                    // settings and the upstream copy would be a second search result for the same
                    // screen.
                    if (!BottomBarConfigUtils.shouldMoveToolbarSettingsToAppearance(context)
                            || !HomepageManager.getForProfile(profile)
                                    .shouldShowHomepageSettings()) {
                        indexData.removeEntryForKey(
                                AppearancePreferences.class.getName(),
                                AppearanceSettingsFragment.PREF_HOMEPAGE);
                    }
                    PreferenceParser.parseAndPopulate(
                            context,
                            R.xml.brave_appearance_preferences,
                            indexData,
                            AppearancePreferences.class.getName(),
                            new Bundle(),
                            providerMap);
                }

                @Override
                public void updateDynamicPreferences(
                        Context context, SettingsIndexData indexData, Profile profile) {
                    String frag = AppearancePreferences.class.getName();
                    // The row is retitled "Address bar shortcut" when the bottom bar brings the
                    // address bar settings here.
                    if (BottomBarConfigUtils.shouldMoveToolbarSettingsToAppearance(context)) {
                        indexData.updateEntryForKey(
                                frag,
                                AppearanceSettingsFragment.PREF_TOOLBAR_SHORTCUT,
                                R.string.address_bar_shortcut);
                    }
                    AppearanceSettingsFragment.shouldShowToolbarShortcutPrefAsync(
                            context,
                            profile,
                            (shouldShow) -> {
                                if (!shouldShow) {
                                    indexData.removeEntryForKey(
                                            frag, AppearanceSettingsFragment.PREF_TOOLBAR_SHORTCUT);
                                    indexData.resolveIndex();
                                }
                            });
                    // The screen keeps at most one of the two bookmark bar rows. Upstream also
                    // puts the visibility state in the summary, but that helper is package-private.
                    if (!BookmarkBarUtils.isDeviceBookmarkBarCompatible(context)) {
                        indexData.removeEntryForKey(
                                frag, AppearanceSettingsFragment.PREF_BOOKMARK_BAR);
                        indexData.removeEntryForKey(
                                frag, AppearanceSettingsFragment.PREF_BOOKMARK_BAR_SWITCH);
                    } else if (ChromeFeatures.BookmarksBarNTP.isEnabled()) {
                        indexData.removeEntryForKey(
                                frag, AppearanceSettingsFragment.PREF_BOOKMARK_BAR_SWITCH);
                        indexData.updateEntrySummaryForKey(
                                frag,
                                AppearanceSettingsFragment.PREF_BOOKMARK_BAR,
                                AppearanceSettingsFragment.getBookmarkBarVisibilityStateSummaryRes(
                                        profile));
                    } else {
                        indexData.removeEntryForKey(
                                frag, AppearanceSettingsFragment.PREF_BOOKMARK_BAR);
                    }

                    if (!VerticalTabUtils.isVerticalTabsEligible(context)) {
                        indexData.removeEntryForKey(
                                frag, AppearanceSettingsFragment.PREF_TAB_POSITION);
                    }

                    if (!BottomBarConfigUtils.shouldShowSettingsToggle(context)) {
                        indexData.removeEntryForKey(
                                frag, AppearanceSettingsFragment.PREF_BOTTOM_BAR_SWITCH);
                    } else {
                        indexData.updateEntryForKey(
                                frag,
                                AppearanceSettingsFragment.PREF_BOTTOM_BAR_SWITCH,
                                R.string.brave_bottom_bar_setting_title);
                    }

                    if (BraveRewardsPolicy.isDisabledByPolicy(profile)) {
                        indexData.removeEntryForKey(frag, PREF_SHOW_BRAVE_REWARDS_ICON);
                    }

                    if (!shouldShowSharingHubPreference()) {
                        indexData.removeEntryForKey(frag, PREF_BRAVE_DISABLE_SHARING_HUB);
                    }

                    if (!BraveDynamicColors.isDynamicColorsAvailable()) {
                        indexData.removeEntryForKey(
                                frag, BravePreferenceKeys.BRAVE_ANDROID_DYNAMIC_COLORS_ENABLED);
                    }

                    if (BraveTabUiFeatureUtilities
                            .isBraveAndroidTabGroupsSettingsFeatureEnabled()) {
                        indexData.removeEntryForKey(frag, PREF_BRAVE_ENABLE_TAB_GROUPS);
                        indexData.removeEntryForKey(frag, PREF_SHOW_UNDO_WHEN_TABS_CLOSED);
                    }

                    if (!ToolbarPositionController.isToolbarPositionCustomizationEnabled(
                            context, false)) {
                        indexData.removeEntryForKey(frag, PREF_ADDRESS_BAR);
                    }
                }
            };
}
