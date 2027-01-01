/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.settings;

import android.content.Context;
import android.util.AttributeSet;
import android.widget.RadioButton;

import androidx.preference.Preference;
import androidx.preference.PreferenceViewHolder;

import org.chromium.build.annotations.NullMarked;

/**
 * A Preference row with a trailing RadioButton reflecting whether it is the current choice in a
 * single-select list (e.g. the active new tab page background source). Unlike {@link
 * androidx.preference.TwoStatePreference}, selection isn't auto-persisted or auto-toggled on click
 * - it's driven by native bridge state, and each row keeps its own {@link
 * #setOnPreferenceClickListener}, so this only reflects state rather than owning it.
 */
@NullMarked
public class BraveSelectableRowPreference extends Preference {
    private boolean mChecked;

    public BraveSelectableRowPreference(Context context, AttributeSet attrs) {
        super(context, attrs);
        setWidgetLayoutResource(R.layout.radio_button_widget);
    }

    public void setChecked(boolean checked) {
        if (mChecked == checked) return;
        mChecked = checked;
        notifyChanged();
    }

    @Override
    public void onBindViewHolder(PreferenceViewHolder holder) {
        super.onBindViewHolder(holder);
        RadioButton radioButton = (RadioButton) holder.findViewById(R.id.radio_button);
        if (radioButton != null) {
            radioButton.setChecked(mChecked);
        }
    }
}
