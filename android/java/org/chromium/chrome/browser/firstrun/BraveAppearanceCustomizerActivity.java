/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */
package org.chromium.chrome.browser.firstrun;

import android.content.Intent;
import android.widget.Button;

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
 * steps and moves the onboarding to its next step, tapping close returns to the onboarding without
 * changes.
 */
@NullMarked
public class BraveAppearanceCustomizerActivity extends AsyncInitializationActivity {

    @Override
    protected void triggerLayoutInflation() {
        setContentView(R.layout.activity_appearance_customizer);

        findViewById(R.id.appearance_customizer_close).setOnClickListener(view -> finish());

        final AppearanceCustomizerAdapter adapter = new AppearanceCustomizerAdapter();
        final ViewPager2 pager = findViewById(R.id.appearance_customizer_pager);
        pager.setUserInputEnabled(false);
        pager.setAdapter(adapter);
        final PageBounceAnimator pageBounceAnimator = new PageBounceAnimator(pager);

        final Button next = findViewById(R.id.appearance_customizer_next);
        next.setClipToOutline(true);
        next.setText(adapter.getButtonText(0));
        next.setOnClickListener(
                view -> {
                    // Return early if the animation is still running.
                    if (pageBounceAnimator.isRunning()) {
                        return;
                    }
                    final int nextPosition = pager.getCurrentItem() + 1;
                    if (nextPosition == adapter.getItemCount()) {
                        // Tells the onboarding to move past its customize step.
                        setResult(RESULT_OK);
                        finish();
                        return;
                    }
                    next.setText(adapter.getButtonText(nextPosition));
                    pageBounceAnimator.animateToPosition(nextPosition);
                });

        onInitialLayoutInflationComplete();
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
