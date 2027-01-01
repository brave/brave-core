/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.settings;

import android.content.Context;
import android.util.AttributeSet;
import android.widget.TextView;

import androidx.preference.PreferenceViewHolder;

import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.R;
import org.chromium.components.browser_ui.settings.ChromeBasePreference;

/** A preference whose title uses the fixed destructive-action color. */
@NullMarked
public class BraveDestructivePreference extends ChromeBasePreference {
    private static final float DISABLED_ALPHA = 0.38f;

    public BraveDestructivePreference(Context context, @Nullable AttributeSet attrs) {
        super(context, attrs);
    }

    @Override
    public void onBindViewHolder(PreferenceViewHolder holder) {
        super.onBindViewHolder(holder);

        if (holder.findViewById(android.R.id.title) instanceof TextView titleView) {
            titleView.setTextAppearance(
                    R.style.TextAppearance_Brave_PreferenceTitle_DestructiveAction);
            // The fixed destructive color has no disabled state, so dim the title here.
            titleView.setAlpha(isEnabled() ? 1.0f : DISABLED_ALPHA);
        }
    }
}
