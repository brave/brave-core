/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */
package org.chromium.chrome.browser.firstrun;

import static org.chromium.build.NullUtil.assumeNonNull;

import android.content.Intent;
import android.content.res.Resources;
import android.os.Bundle;
import android.widget.Button;

import androidx.annotation.StringRes;
import androidx.viewpager2.widget.ViewPager2;

import org.chromium.base.BraveFeatureList;
import org.chromium.base.BravePreferenceKeys;
import org.chromium.base.DeviceInfo;
import org.chromium.base.supplier.OneshotSupplier;
import org.chromium.build.annotations.NullMarked;
import org.chromium.chrome.R;
import org.chromium.chrome.browser.brave_leo.BraveLeoPrefUtils;
import org.chromium.chrome.browser.crypto_wallet.BraveWalletPolicy;
import org.chromium.chrome.browser.flags.ChromeFeatureList;
import org.chromium.chrome.browser.init.ActivityProfileProvider;
import org.chromium.chrome.browser.init.AsyncInitializationActivity;
import org.chromium.chrome.browser.omnibox.voice.VoiceRecognitionUtil;
import org.chromium.chrome.browser.preferences.ChromeSharedPreferences;
import org.chromium.chrome.browser.profiles.Profile;
import org.chromium.chrome.browser.profiles.ProfileProvider;
import org.chromium.chrome.browser.toolbar.ToolbarPositionController;
import org.chromium.chrome.browser.toolbar.ToolbarPositionController.ToolbarPositionAndSource;
import org.chromium.chrome.browser.toolbar.adaptive.AdaptiveToolbarButtonVariant;
import org.chromium.chrome.browser.toolbar.adaptive.AdaptiveToolbarFeatures;
import org.chromium.chrome.browser.toolbar.adaptive.AdaptiveToolbarPrefs;
import org.chromium.chrome.browser.toolbar.adaptive.BraveAdaptiveToolbarPrefs;
import org.chromium.chrome.browser.toolbar.bottom.BottomToolbarConfiguration;
import org.chromium.chrome.browser.toolbar.settings.AddressBarPreference;
import org.chromium.ui.base.DeviceFormFactor;
import org.chromium.ui.permissions.ActivityAndroidPermissionDelegate;

import java.lang.ref.WeakReference;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Set;

/**
 * Activity started from the first run onboarding to customize the appearance of Brave, one step per
 * page of {@link AppearanceCustomizerAdapter}. Finishing the last step applies the customization
 * steps and moves the onboarding to its next step, tapping close returns to the onboarding without
 * changes.
 */
@NullMarked
public class BraveAppearanceCustomizerActivity extends AsyncInitializationActivity
        implements AppearanceCustomizerAdapter.AppearanceCustomizerListener {
    private static final String KEY_PAGE_INDEX = "BraveAppearanceCustomizerActivity.PageIndex";
    private static final String KEY_ADDRESS_BAR_ON_TOP =
            "BraveAppearanceCustomizerActivity.AddressBarOnTop";
    private static final String KEY_BOTTOM_TOOLBAR_ENABLED =
            "BraveAppearanceCustomizerActivity.BottomToolbarEnabled";
    private static final String KEY_TOOLBAR_SHORTCUT_ENABLED =
            "BraveAppearanceCustomizerActivity.ToolbarShortcutEnabled";
    private static final String KEY_TOOLBAR_SHORTCUT =
            "BraveAppearanceCustomizerActivity.ToolbarShortcut";

    private ViewPager2 mPager;

    /** Layouts of the visible steps, in display order. */
    private final List<Integer> mSteps = new ArrayList<>();

    /** The page to show once native is initialized, restored after a configuration change. */
    private int mRestoredPageIndex;

    private boolean mSkipAddressBar;
    private boolean mAddressBarOnTop;
    private boolean mBottomToolbarEnabled;
    private boolean mToolbarShortcutEnabled;
    private @AdaptiveToolbarButtonVariant int mToolbarShortcut;

    @Override
    protected void triggerLayoutInflation() {
        setContentView(R.layout.activity_appearance_customizer);

        findViewById(R.id.appearance_customizer_close).setOnClickListener(view -> finish());

        // Skipped where the address bar position can't change (i.e. tablets).
        // Foldables keep the step even when unfolded, as the choice applies once folded.
        mSkipAddressBar =
                !ToolbarPositionController.isToolbarPositionCustomizationEnabled(this, false)
                        && !DeviceInfo.isFoldable();
        if (!mSkipAddressBar) {
            mSteps.add(R.layout.appearance_customizer_address_bar);
        }
        mSteps.add(R.layout.appearance_customizer_toolbar_shortcut);
        mSteps.add(R.layout.appearance_customizer_menu);
        mSteps.add(R.layout.appearance_customizer_theme);

        mAddressBarOnTop = BottomToolbarConfiguration.isToolbarTopAnchored();
        mBottomToolbarEnabled =
                ChromeSharedPreferences.getInstance()
                        .readBoolean(BravePreferenceKeys.BRAVE_BOTTOM_TOOLBAR_ENABLED_KEY, true);
        mToolbarShortcutEnabled = BraveAdaptiveToolbarPrefs.isCustomizationPreferenceEnabled();
        mToolbarShortcut = BraveAdaptiveToolbarPrefs.getCustomizationSetting();

        // Restores the choices and the page after a configuration change such as a rotation.
        final Bundle savedState = getSavedInstanceState();
        if (savedState != null) {
            mAddressBarOnTop = savedState.getBoolean(KEY_ADDRESS_BAR_ON_TOP, mAddressBarOnTop);
            mBottomToolbarEnabled =
                    savedState.getBoolean(KEY_BOTTOM_TOOLBAR_ENABLED, mBottomToolbarEnabled);
            mToolbarShortcutEnabled =
                    savedState.getBoolean(KEY_TOOLBAR_SHORTCUT_ENABLED, mToolbarShortcutEnabled);
            mToolbarShortcut = savedState.getInt(KEY_TOOLBAR_SHORTCUT, mToolbarShortcut);
            mRestoredPageIndex = savedState.getInt(KEY_PAGE_INDEX, 0);
        }

        mPager = findViewById(R.id.appearance_customizer_pager);
        mPager.setUserInputEnabled(false);
        final PageBounceAnimator pageBounceAnimator = new PageBounceAnimator(mPager);

        final Button next = findViewById(R.id.appearance_customizer_next);
        next.setClipToOutline(true);
        next.setText(getButtonText(mRestoredPageIndex));
        next.setOnClickListener(
                view -> {
                    // Return early until the steps are shown, or while the animation runs.
                    if (mPager.getAdapter() == null || pageBounceAnimator.isRunning()) {
                        return;
                    }
                    final int nextPosition = mPager.getCurrentItem() + 1;
                    if (nextPosition == mSteps.size()) {
                        // Notify onboarding activity to move past its customize step.
                        setResult(RESULT_OK);
                        applyCustomizationSteps();
                        finish();
                        return;
                    }
                    next.setText(getButtonText(nextPosition));
                    pageBounceAnimator.animateToPosition(nextPosition);
                });

        onInitialLayoutInflationComplete();
    }

    @Override
    public void finishNativeInitialization() {
        // Like for the address bar step, foldables count as phones, as the toolbar shortcuts for
        // small windows work once folded.
        final boolean isTablet =
                DeviceFormFactor.isNonMultiDisplayContextOnTablet(this) && !DeviceInfo.isFoldable();

        final Profile profile =
                assumeNonNull(getProfileProviderSupplier().get()).getOriginalProfile();
        // The toolbar shortcuts to hide, follow the same checks performed in
        // AdaptiveToolbarSettingsFragment class.
        final Set<Integer> unavailable = new HashSet<>();
        if (!ChromeFeatureList.isEnabled(BraveFeatureList.AI_CHAT)
                || BraveLeoPrefUtils.isLeoDisabledByPolicy(profile)) {
            unavailable.add(AdaptiveToolbarButtonVariant.LEO);
        }
        if (BraveWalletPolicy.isDisabledByPolicy(profile)) {
            unavailable.add(AdaptiveToolbarButtonVariant.WALLET);
        }
        if (!VoiceRecognitionUtil.isVoiceSearchEnabled(
                new ActivityAndroidPermissionDelegate(new WeakReference<>(this)), profile)) {
            unavailable.add(AdaptiveToolbarButtonVariant.VOICE);
        }
        if (!AdaptiveToolbarFeatures.isTranslateEnabled(profile)) {
            unavailable.add(AdaptiveToolbarButtonVariant.TRANSLATE);
        }

        mPager.setAdapter(
                new AppearanceCustomizerAdapter(
                        mSteps,
                        isTablet,
                        unavailable,
                        mAddressBarOnTop,
                        mBottomToolbarEnabled,
                        mToolbarShortcutEnabled,
                        mToolbarShortcut,
                        this));
        mPager.setCurrentItem(mRestoredPageIndex, false);

        super.finishNativeInitialization();
    }

    /** Returns the text ID of the next button while the step at the given position is shown. */
    private @StringRes int getButtonText(final int position) {
        final int step = mSteps.get(position);
        @StringRes int resourceId = Resources.ID_NULL;

        if (step == R.layout.appearance_customizer_address_bar) {
            resourceId = R.string.appearance_customizer_next_toolbar_shortcut;
        }

        if (step == R.layout.appearance_customizer_toolbar_shortcut) {
            resourceId = R.string.appearance_customizer_next_menu;
        }

        if (step == R.layout.appearance_customizer_menu) {
            resourceId = R.string.appearance_customizer_next_theme;
        }

        if (step == R.layout.appearance_customizer_theme) {
            resourceId = R.string.appearance_customizer_finish;
        }

        return resourceId;
    }

    private void applyCustomizationSteps() {
        if (!mSkipAddressBar) {
            // Same as choosing the position in the address bar settings.
            AddressBarPreference.setToolbarPositionAndSource(
                    mAddressBarOnTop
                            ? ToolbarPositionAndSource.TOP_SETTINGS
                            : ToolbarPositionAndSource.BOTTOM_SETTINGS);

            // Marks the bottom toolbar setting as set, otherwise BottomToolbarConfiguration
            // replaces
            // it with its default the first time it reads it.
            ChromeSharedPreferences.getInstance()
                    .writeBoolean(BravePreferenceKeys.BRAVE_BOTTOM_TOOLBAR_SET_KEY, true);
            ChromeSharedPreferences.getInstance()
                    .writeBoolean(
                            BravePreferenceKeys.BRAVE_BOTTOM_TOOLBAR_ENABLED_KEY,
                            mBottomToolbarEnabled);
        }

        // Same as the switch and the options of the toolbar shortcut settings, saved only when
        // changed like there, so an untouched step keeps the default shortcut, which depends on
        // the window size.
        if (mToolbarShortcutEnabled
                != BraveAdaptiveToolbarPrefs.isCustomizationPreferenceEnabled()) {
            AdaptiveToolbarPrefs.saveToolbarSettingsToggleState(mToolbarShortcutEnabled);
        }
        if (mToolbarShortcut != BraveAdaptiveToolbarPrefs.getCustomizationSetting()) {
            AdaptiveToolbarPrefs.saveToolbarButtonManualOverride(mToolbarShortcut);
        }
    }

    @Override
    protected void onSaveInstanceState(Bundle outState) {
        super.onSaveInstanceState(outState);
        // If the activity is recreated before finishNativeInitialization() sets the adapter, keep
        // the restored page instead of the empty pager's position.
        final int pageIndex =
                mPager.getAdapter() != null ? mPager.getCurrentItem() : mRestoredPageIndex;
        outState.putInt(KEY_PAGE_INDEX, pageIndex);
        outState.putBoolean(KEY_ADDRESS_BAR_ON_TOP, mAddressBarOnTop);
        outState.putBoolean(KEY_BOTTOM_TOOLBAR_ENABLED, mBottomToolbarEnabled);
        outState.putBoolean(KEY_TOOLBAR_SHORTCUT_ENABLED, mToolbarShortcutEnabled);
        outState.putInt(KEY_TOOLBAR_SHORTCUT, mToolbarShortcut);
    }

    @Override
    public void onAddressBarChanged(
            final boolean addressBarOnTop, final boolean bottomToolbarEnabled) {
        mAddressBarOnTop = addressBarOnTop;
        mBottomToolbarEnabled = bottomToolbarEnabled;
    }

    @Override
    public void onToolbarShortcutChanged(
            final boolean enabled, final @AdaptiveToolbarButtonVariant int shortcut) {
        mToolbarShortcutEnabled = enabled;
        mToolbarShortcut = shortcut;
    }

    @Override
    protected boolean requiresFirstRunToBeCompleted(Intent intent) {
        // Started from the first run onboarding, before first run is complete.
        // Upstream does the same for its own first run screens.
        // It has no effect in other cases. If first run is already complete, or it's turned off by
        // a command line flag or policy, FirstRunFlowSequencer.launch() returns false anyway.
        // So opening this activity from somewhere else later, such as settings, would still work.
        return false;
    }

    @Override
    public boolean shouldStartGpuProcess() {
        return true;
    }

    @Override
    protected OneshotSupplier<ProfileProvider> createProfileProvider() {
        return new ActivityProfileProvider(getLifecycleDispatcher());
    }
}
