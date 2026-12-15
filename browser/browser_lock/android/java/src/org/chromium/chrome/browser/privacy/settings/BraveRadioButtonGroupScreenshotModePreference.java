/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.privacy.settings;

import android.content.Context;
import android.util.AttributeSet;
import android.view.View;
import android.widget.RadioGroup;

import androidx.annotation.VisibleForTesting;
import androidx.preference.PreferenceViewHolder;

import org.chromium.base.BravePreferenceKeys;
import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.browser.privacy.R;
import org.chromium.components.browser_ui.settings.ContainedRadioButtonGroupPreference;
import org.chromium.components.browser_ui.widget.RadioButtonWithDescription;
import org.chromium.components.browser_ui.widget.RadioButtonWithDescriptionLayout;

import java.util.ArrayList;

/**
 * A 3-way radio choice for {@link org.chromium.chrome.browser.privacy.BraveBrowserLockManager}'s
 * screen-capture setting ({@link BravePreferenceKeys#BRAVE_BROWSER_LOCK_SCREENSHOT_MODE}).
 *
 * <p>Selecting an option requires authentication (see {@link BraveBrowserLockSettingsFragment}), so
 * the owning fragment defers persisting the new value until reauth succeeds, and calls {@link
 * #updateSelection} to confirm or revert the visual selection once the async result is known.
 */
@NullMarked
public class BraveRadioButtonGroupScreenshotModePreference
        extends ContainedRadioButtonGroupPreference implements RadioGroup.OnCheckedChangeListener {
    private static final int OPTIONS_SIZE = 3;

    private int mSetting;

    // Native RadioGroup selection re-fires onCheckedChanged for a programmatic setChecked() call
    // (unlike SwitchPreferenceCompat, which nulls its listener around such calls) — this guards
    // updateSelection() against re-entering onCheckedChanged/the preference's change listener.
    private boolean mIsProgrammaticUpdate;

    // Cached from the most recent bind. If this row is scrolled off-screen and recycled while a
    // reauth result is pending, updateSelection() below would briefly apply to these now-stale,
    // detached views instead of the live ones — but since they're off-screen, that's invisible
    // to the user, and mSetting (always updated alongside) is what the next real bind reads from,
    // so the row shows correctly the moment it's visible again.
    private final ArrayList<@Nullable RadioButtonWithDescription> mButtons;

    public BraveRadioButtonGroupScreenshotModePreference(Context context, AttributeSet attrs) {
        super(context, attrs);
        setLayoutResource(R.layout.radio_button_group_browser_lock_screenshot_preference);
        mButtons = new ArrayList<>(OPTIONS_SIZE);
        for (int i = 0; i < OPTIONS_SIZE; i++) mButtons.add(null);
    }

    /** Sets the initially-selected option, read once by the fragment before the view binds. */
    public void initialize(int option) {
        mSetting = option;
    }

    @Override
    public void onBindViewHolder(PreferenceViewHolder holder) {
        super.onBindViewHolder(holder);
        View groupView = holder.findViewById(R.id.browser_lock_screenshot_radio_group);
        if (!(groupView instanceof RadioButtonWithDescriptionLayout)) return;
        RadioButtonWithDescriptionLayout group = (RadioButtonWithDescriptionLayout) groupView;
        group.setOnCheckedChangeListener(this);

        mButtons.set(
                BravePreferenceKeys.BRAVE_BROWSER_LOCK_SCREENSHOT_MODE_ALLOW,
                (RadioButtonWithDescription)
                        holder.findViewById(R.id.browser_lock_screenshot_allow));
        mButtons.set(
                BravePreferenceKeys.BRAVE_BROWSER_LOCK_SCREENSHOT_MODE_PRIVATE_TABS_ONLY,
                (RadioButtonWithDescription)
                        holder.findViewById(R.id.browser_lock_screenshot_private_tabs_only));
        mButtons.set(
                BravePreferenceKeys.BRAVE_BROWSER_LOCK_SCREENSHOT_MODE_EVERYTHING,
                (RadioButtonWithDescription)
                        holder.findViewById(R.id.browser_lock_screenshot_everything));

        setCheckedButton(mSetting);
    }

    @Override
    public void onCheckedChanged(RadioGroup group, int checkedId) {
        if (mIsProgrammaticUpdate) return;
        for (int i = 0; i < OPTIONS_SIZE; i++) {
            RadioButtonWithDescription button = mButtons.get(i);
            if (button != null && button.isChecked()) {
                mSetting = i;
                break;
            }
        }
        callChangeListener(mSetting);
    }

    /**
     * Confirms or reverts the visually-selected option without re-triggering {@link
     * #onCheckedChanged}/the preference's change listener. Used by the owning fragment after an
     * async reauth result comes back.
     */
    public void updateSelection(int option) {
        mIsProgrammaticUpdate = true;
        try {
            setCheckedButton(option);
        } finally {
            mIsProgrammaticUpdate = false;
        }
    }

    /** Returns the button for the given mode, for direct interaction in tests. */
    @VisibleForTesting
    @Nullable RadioButtonWithDescription getButton(int mode) {
        return mButtons.get(mode);
    }

    private void setCheckedButton(int option) {
        mSetting = option;
        for (int i = 0; i < OPTIONS_SIZE; i++) {
            RadioButtonWithDescription button = mButtons.get(i);
            if (button != null) button.setChecked(i == option);
        }
    }
}
