/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */
package org.chromium.chrome.browser.firstrun;

import static org.chromium.build.NullUtil.assumeNonNull;

import android.content.Intent;
import android.os.Bundle;
import android.util.SparseBooleanArray;
import android.widget.Button;

import androidx.annotation.IdRes;
import androidx.annotation.StringRes;
import androidx.viewpager2.widget.ViewPager2;

import org.chromium.base.BraveFeatureList;
import org.chromium.base.BravePreferenceKeys;
import org.chromium.base.DeviceInfo;
import org.chromium.base.supplier.OneshotSupplier;
import org.chromium.brave.browser.customize_menu.CustomizeBraveMenu;
import org.chromium.brave.browser.customize_menu.MenuItemData;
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
import org.chromium.chrome.browser.tabbed_mode.BraveCustomizeMenuItems;
import org.chromium.chrome.browser.toolbar.ToolbarPositionController;
import org.chromium.chrome.browser.toolbar.ToolbarPositionController.ToolbarPositionAndSource;
import org.chromium.chrome.browser.toolbar.adaptive.AdaptiveToolbarButtonVariant;
import org.chromium.chrome.browser.toolbar.adaptive.AdaptiveToolbarFeatures;
import org.chromium.chrome.browser.toolbar.adaptive.AdaptiveToolbarPrefs;
import org.chromium.chrome.browser.toolbar.adaptive.BraveAdaptiveToolbarPrefs;
import org.chromium.chrome.browser.toolbar.bottom.BottomToolbarConfiguration;
import org.chromium.chrome.browser.toolbar.settings.AddressBarPreference;
import org.chromium.ui.base.DeviceFormFactor;
import org.chromium.ui.modelutil.MVCListAdapter;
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
    private static final String KEY_STEP = "BraveAppearanceCustomizerActivity.Step";
    private static final String KEY_ADDRESS_BAR_ON_TOP =
            "BraveAppearanceCustomizerActivity.AddressBarOnTop";
    private static final String KEY_BOTTOM_TOOLBAR_ENABLED =
            "BraveAppearanceCustomizerActivity.BottomToolbarEnabled";
    private static final String KEY_TOOLBAR_SHORTCUT_ENABLED =
            "BraveAppearanceCustomizerActivity.ToolbarShortcutEnabled";
    private static final String KEY_TOOLBAR_SHORTCUT =
            "BraveAppearanceCustomizerActivity.ToolbarShortcut";
    private static final String KEY_MENU_ITEM_IDS = "BraveAppearanceCustomizerActivity.MenuItemIds";
    private static final String KEY_MENU_ITEM_VISIBILITY =
            "BraveAppearanceCustomizerActivity.MenuItemVisibility";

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
    // The toolbar shortcut settings are profile prefs, so they are only read once native is up.
    private boolean mToolbarShortcutLoaded;

    /** The menu item IDs the user switched on or off. */
    private final SparseBooleanArray mMenuItemVisibility = new SparseBooleanArray();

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

        // Restores the choices and the page after a configuration change such as a rotation.
        final Bundle savedState = getSavedInstanceState();
        if (savedState != null) {
            mAddressBarOnTop = savedState.getBoolean(KEY_ADDRESS_BAR_ON_TOP, mAddressBarOnTop);
            mBottomToolbarEnabled =
                    savedState.getBoolean(KEY_BOTTOM_TOOLBAR_ENABLED, mBottomToolbarEnabled);
            if (savedState.containsKey(KEY_TOOLBAR_SHORTCUT)) {
                mToolbarShortcutEnabled = savedState.getBoolean(KEY_TOOLBAR_SHORTCUT_ENABLED);
                mToolbarShortcut = savedState.getInt(KEY_TOOLBAR_SHORTCUT);
                mToolbarShortcutLoaded = true;
            }
            final int[] menuItemIds = savedState.getIntArray(KEY_MENU_ITEM_IDS);
            final boolean[] menuItemVisibility =
                    savedState.getBooleanArray(KEY_MENU_ITEM_VISIBILITY);
            if (menuItemIds != null && menuItemVisibility != null) {
                for (int i = 0; i < menuItemIds.length; i++) {
                    mMenuItemVisibility.put(menuItemIds[i], menuItemVisibility[i]);
                }
            }
            // Saved as a layout rather than an index, as the steps can change after a recreation.
            mRestoredPageIndex = Math.max(0, mSteps.indexOf(savedState.getInt(KEY_STEP)));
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
        // Same check as the settings default toolbar shortcut.
        final boolean isTablet = DeviceFormFactor.isNonMultiDisplayContextOnTablet(this);

        final Profile profile =
                assumeNonNull(getProfileProviderSupplier().get()).getOriginalProfile();
        if (!mToolbarShortcutLoaded) {
            mToolbarShortcutEnabled =
                    BraveAdaptiveToolbarPrefs.isCustomizationPreferenceEnabled(profile);
            mToolbarShortcut = BraveAdaptiveToolbarPrefs.getCustomizationSetting(profile);
            mToolbarShortcutLoaded = true;
        }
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

        // The same items as the Customize menu settings, as for a regular tab.
        final BraveCustomizeMenuItems menuItems = new BraveCustomizeMenuItems(this, profile, false);

        mPager.setAdapter(
                new AppearanceCustomizerAdapter(
                        mSteps,
                        isTablet,
                        unavailable,
                        mAddressBarOnTop,
                        mBottomToolbarEnabled,
                        mToolbarShortcutEnabled,
                        mToolbarShortcut,
                        getMenuItemData(menuItems.buildMainMenuModelListWithPolicy()),
                        getMenuItemData(menuItems.buildPageActionsModelList()),
                        this));
        mPager.setCurrentItem(mRestoredPageIndex, false);

        super.finishNativeInitialization();
    }

    /** Returns the data of the given menu items, with the user choices over the saved ones. */
    private List<MenuItemData> getMenuItemData(final MVCListAdapter.ModelList menuItems) {
        final List<MenuItemData> menuItemData = new ArrayList<>();
        CustomizeBraveMenu.populateMenuItemData(getResources(), menuItemData, menuItems);
        for (int i = 0; i < menuItemData.size(); i++) {
            final MenuItemData item = menuItemData.get(i);
            final boolean visible = mMenuItemVisibility.get(item.id, item.checked);
            if (visible != item.checked) {
                menuItemData.set(i, new MenuItemData(item.id, item.title, visible));
            }
        }
        return menuItemData;
    }

    /** Returns the text ID of the next button while the step at the given position is shown. */
    private @StringRes int getButtonText(final int position) {
        final int step = mSteps.get(position);

        if (step == R.layout.appearance_customizer_address_bar) {
            return R.string.appearance_customizer_next_toolbar_shortcut;
        }

        if (step == R.layout.appearance_customizer_toolbar_shortcut) {
            return R.string.appearance_customizer_next_menu;
        }

        if (step == R.layout.appearance_customizer_menu) {
            return R.string.appearance_customizer_next_theme;
        }

        if (step == R.layout.appearance_customizer_theme) {
            return R.string.appearance_customizer_finish;
        }

        assert false : "Text not found for step " + step;
        return R.string.next;
    }

    private void applyCustomizationSteps() {
        if (!mSkipAddressBar) {
            // Same as choosing the position in the address bar settings.
            AddressBarPreference.setToolbarPositionAndSource(
                    mAddressBarOnTop
                            ? ToolbarPositionAndSource.TOP_SETTINGS
                            : ToolbarPositionAndSource.BOTTOM_SETTINGS);

            // Marks the bottom toolbar setting as set, otherwise BottomToolbarConfiguration
            // replaces it with its default the first time it reads it.
            ChromeSharedPreferences.getInstance()
                    .writeBoolean(BravePreferenceKeys.BRAVE_BOTTOM_TOOLBAR_SET_KEY, true);
            ChromeSharedPreferences.getInstance()
                    .writeBoolean(
                            BravePreferenceKeys.BRAVE_BOTTOM_TOOLBAR_ENABLED_KEY,
                            mBottomToolbarEnabled);
        }

        // Like settings, save only on change, so an untouched step keeps the default shortcut,
        // which depends on the window size.
        final Profile profile =
                assumeNonNull(getProfileProviderSupplier().get()).getOriginalProfile();
        if (mToolbarShortcutEnabled
                != BraveAdaptiveToolbarPrefs.isCustomizationPreferenceEnabled(profile)) {
            AdaptiveToolbarPrefs.saveToolbarSettingsToggleState(profile, mToolbarShortcutEnabled);
        }
        if (mToolbarShortcut != BraveAdaptiveToolbarPrefs.getCustomizationSetting(profile)) {
            AdaptiveToolbarPrefs.saveToolbarButtonManualOverride(profile, mToolbarShortcut);
        }

        // Saved only on change too, so the untouched items keep following their default.
        for (int i = 0; i < mMenuItemVisibility.size(); i++) {
            final int menuItemId = mMenuItemVisibility.keyAt(i);
            final boolean visible = mMenuItemVisibility.valueAt(i);
            if (visible != CustomizeBraveMenu.isVisible(getResources(), menuItemId)) {
                CustomizeBraveMenu.setVisible(getResources(), menuItemId, visible);
            }
        }
    }

    @Override
    protected void onSaveInstanceState(Bundle outState) {
        super.onSaveInstanceState(outState);
        // If the activity is recreated before finishNativeInitialization() sets the adapter, keep
        // the restored page instead of the empty pager's position.
        final int pageIndex =
                mPager.getAdapter() != null ? mPager.getCurrentItem() : mRestoredPageIndex;
        outState.putInt(KEY_STEP, mSteps.get(pageIndex));
        outState.putBoolean(KEY_ADDRESS_BAR_ON_TOP, mAddressBarOnTop);
        outState.putBoolean(KEY_BOTTOM_TOOLBAR_ENABLED, mBottomToolbarEnabled);
        if (mToolbarShortcutLoaded) {
            outState.putBoolean(KEY_TOOLBAR_SHORTCUT_ENABLED, mToolbarShortcutEnabled);
            outState.putInt(KEY_TOOLBAR_SHORTCUT, mToolbarShortcut);
        }
        final int[] menuItemIds = new int[mMenuItemVisibility.size()];
        final boolean[] menuItemVisibility = new boolean[mMenuItemVisibility.size()];
        for (int i = 0; i < mMenuItemVisibility.size(); i++) {
            menuItemIds[i] = mMenuItemVisibility.keyAt(i);
            menuItemVisibility[i] = mMenuItemVisibility.valueAt(i);
        }
        outState.putIntArray(KEY_MENU_ITEM_IDS, menuItemIds);
        outState.putBooleanArray(KEY_MENU_ITEM_VISIBILITY, menuItemVisibility);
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
    public void onMenuItemVisibilityChanged(final @IdRes int menuItemId, final boolean visible) {
        mMenuItemVisibility.put(menuItemId, visible);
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
        return new ActivityProfileProvider(getLifecycleDispatcher(), /* profileToken= */ null);
    }
}
