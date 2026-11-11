/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */
package org.chromium.chrome.browser.firstrun;

import android.content.Intent;

import androidx.viewpager2.widget.ViewPager2;

import org.chromium.base.supplier.OneshotSupplier;
import org.chromium.build.annotations.NullMarked;
import org.chromium.chrome.R;
import org.chromium.chrome.browser.init.ActivityProfileProvider;
import org.chromium.chrome.browser.init.AsyncInitializationActivity;
import org.chromium.chrome.browser.profiles.ProfileProvider;

/**
 * Activity started from the first run onboarding to customize the appearance of Brave, one step per
 * page of {@link AppearanceCustomizerAdapter}. Finishing the last step applies the customization
 * steps, tapping close returns to the onboarding without changes.
 */
@NullMarked
public class BraveAppearanceCustomizerActivity extends AsyncInitializationActivity
        implements AppearanceCustomizerAdapter.AppearanceCustomizerListener {

    @Override
    protected void triggerLayoutInflation() {
        setContentView(R.layout.activity_appearance_customizer);

        findViewById(R.id.appearance_customizer_close).setOnClickListener(view -> finish());

        final ViewPager2 pager = findViewById(R.id.appearance_customizer_pager);
        pager.setUserInputEnabled(false);
        pager.setAdapter(new AppearanceCustomizerAdapter(new PageBounceAnimator(pager), this));

        onInitialLayoutInflationComplete();
    }

    @Override
    public void onCustomizationFinished() {
        finish();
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
