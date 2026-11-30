/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */
package org.chromium.chrome.browser.firstrun;

import android.content.Intent;
import android.content.res.Resources;
import android.os.Bundle;
import android.widget.Button;

import androidx.viewpager2.widget.ViewPager2;

import org.chromium.base.BravePreferenceKeys;
import org.chromium.base.DeviceInfo;
import org.chromium.base.supplier.OneshotSupplier;
import org.chromium.build.annotations.NullMarked;
import org.chromium.chrome.R;
import org.chromium.chrome.browser.init.ActivityProfileProvider;
import org.chromium.chrome.browser.init.AsyncInitializationActivity;
import org.chromium.chrome.browser.preferences.ChromeSharedPreferences;
import org.chromium.chrome.browser.profiles.ProfileProvider;
import org.chromium.chrome.browser.toolbar.ToolbarPositionController;
import org.chromium.chrome.browser.toolbar.ToolbarPositionController.ToolbarPositionAndSource;
import org.chromium.chrome.browser.toolbar.bottom.BottomToolbarConfiguration;
import org.chromium.chrome.browser.toolbar.settings.AddressBarPreference;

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

    private ViewPager2 mPager;
    private AppearanceCustomizerAdapter mAdapter;

    private boolean mSkipAddressBar;
    private boolean mAddressBarOnTop;
    private boolean mBottomToolbarEnabled;

    @Override
    protected void triggerLayoutInflation() {
        setContentView(R.layout.activity_appearance_customizer);

        findViewById(R.id.appearance_customizer_close).setOnClickListener(view -> finish());

        // Skipped where the address bar position can't change, such as tablets. Like the address
        // bar row in upstream settings, foldables keep the step even when unfolded, as the choice
        // applies once folded.
        mSkipAddressBar =
                !ToolbarPositionController.isToolbarPositionCustomizationEnabled(this, false)
                        && !DeviceInfo.isFoldable();
        mAddressBarOnTop = BottomToolbarConfiguration.isToolbarTopAnchored();
        mBottomToolbarEnabled =
                ChromeSharedPreferences.getInstance()
                        .readBoolean(BravePreferenceKeys.BRAVE_BOTTOM_TOOLBAR_ENABLED_KEY, true);
        int step = Resources.ID_NULL;
        // Restores the choices and the step after a configuration change such as a rotation.
        final Bundle savedState = getSavedInstanceState();
        if (savedState != null) {
            mAddressBarOnTop = savedState.getBoolean(KEY_ADDRESS_BAR_ON_TOP, mAddressBarOnTop);
            mBottomToolbarEnabled =
                    savedState.getBoolean(KEY_BOTTOM_TOOLBAR_ENABLED, mBottomToolbarEnabled);
            step = savedState.getInt(KEY_STEP, step);
        }

        mAdapter =
                new AppearanceCustomizerAdapter(
                        mSkipAddressBar, mAddressBarOnTop, mBottomToolbarEnabled, this);
        mPager = findViewById(R.id.appearance_customizer_pager);
        mPager.setUserInputEnabled(false);
        mPager.setAdapter(mAdapter);
        mPager.setCurrentItem(mAdapter.getStepPosition(step), false);
        final PageBounceAnimator pageBounceAnimator = new PageBounceAnimator(mPager);

        final Button next = findViewById(R.id.appearance_customizer_next);
        next.setClipToOutline(true);
        next.setText(mAdapter.getButtonText(mPager.getCurrentItem()));
        next.setOnClickListener(
                view -> {
                    // Return early if the animation is still running.
                    if (pageBounceAnimator.isRunning()) {
                        return;
                    }
                    final int nextPosition = mPager.getCurrentItem() + 1;
                    if (nextPosition == mAdapter.getItemCount()) {
                        // Notify onboarding activity to move past its customize step.
                        setResult(RESULT_OK);
                        applyCustomizationSteps();
                        finish();
                        return;
                    }
                    next.setText(mAdapter.getButtonText(nextPosition));
                    pageBounceAnimator.animateToPosition(nextPosition);
                });

        onInitialLayoutInflationComplete();
    }

    private void applyCustomizationSteps() {
        if (mSkipAddressBar) {
            return;
        }

        // Same as choosing the position in the address bar settings.
        AddressBarPreference.setToolbarPositionAndSource(
                mAddressBarOnTop
                        ? ToolbarPositionAndSource.TOP_SETTINGS
                        : ToolbarPositionAndSource.BOTTOM_SETTINGS);

        // Marks the bottom toolbar setting as set, otherwise BottomToolbarConfiguration replaces
        // it with its default the first time it reads it.
        ChromeSharedPreferences.getInstance()
                .writeBoolean(BravePreferenceKeys.BRAVE_BOTTOM_TOOLBAR_SET_KEY, true);
        ChromeSharedPreferences.getInstance()
                .writeBoolean(
                        BravePreferenceKeys.BRAVE_BOTTOM_TOOLBAR_ENABLED_KEY,
                        mBottomToolbarEnabled);
    }

    @Override
    protected void onSaveInstanceState(Bundle outState) {
        super.onSaveInstanceState(outState);
        // Saved as a step, as positions shift when resizing the window across the tablet width
        // adds or removes the address bar step.
        outState.putInt(KEY_STEP, mAdapter.getItemViewType(mPager.getCurrentItem()));
        outState.putBoolean(KEY_ADDRESS_BAR_ON_TOP, mAddressBarOnTop);
        outState.putBoolean(KEY_BOTTOM_TOOLBAR_ENABLED, mBottomToolbarEnabled);
    }

    @Override
    public void onAddressBarChanged(final boolean addressBarOnTop,
                                    final boolean bottomToolbarEnabled) {
        mAddressBarOnTop = addressBarOnTop;
        mBottomToolbarEnabled = bottomToolbarEnabled;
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
