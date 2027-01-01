/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.settings;

import android.os.Bundle;

import org.chromium.base.supplier.MonotonicObservableSupplier;
import org.chromium.base.supplier.ObservableSuppliers;
import org.chromium.base.supplier.SettableMonotonicObservableSupplier;
import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.R;
import org.chromium.chrome.browser.ntp_background_images.NTPBackgroundImagesBridge;
import org.chromium.components.browser_ui.settings.ChromeSwitchPreference;
import org.chromium.components.browser_ui.settings.SettingsUtils;

/** The "Solid colors" new tab page background picker. */
@NullMarked
public class SolidColorsPreferences extends BravePreferenceFragment {
    private static final String PREF_REFRESH_ON_EVERY_NEW_TAB = "refresh_color_on_every_new_tab";
    private static final String PREF_SOLID_COLOR_GRID = "solid_color_grid";

    private final SettableMonotonicObservableSupplier<String> mPageTitle =
            ObservableSuppliers.createMonotonic();

    private ChromeSwitchPreference mRefreshOnEveryNewTabPref;
    private BraveSolidColorGridPreference mColorGridPref;
    private NTPBackgroundImagesBridge mBridge;

    @Override
    public void onCreatePreferences(@Nullable Bundle savedInstanceState, String rootKey) {
        SettingsUtils.addPreferencesFromResource(this, R.xml.solid_colors_preferences);
        mPageTitle.set(getString(R.string.solid_colors));

        mBridge = NTPBackgroundImagesBridge.getInstance(getProfile());

        mRefreshOnEveryNewTabPref = findPreference(PREF_REFRESH_ON_EVERY_NEW_TAB);
        mRefreshOnEveryNewTabPref.setChecked(mBridge.shouldUseRandomColor());
        mRefreshOnEveryNewTabPref.setOnPreferenceChangeListener(
                (preference, newValue) -> {
                    boolean random = (boolean) newValue;
                    mBridge.selectColorBackground(random ? "" : currentOrDefaultColor(), random);
                    updateGridSelection();
                    return true;
                });

        mColorGridPref = findPreference(PREF_SOLID_COLOR_GRID);
        mColorGridPref.setOnColorSelectedListener(
                color -> {
                    mBridge.selectColorBackground(color, /* random= */ false);
                    mRefreshOnEveryNewTabPref.setChecked(false);
                });
        updateGridSelection();
    }

    private void updateGridSelection() {
        boolean random = mBridge.shouldUseRandomColor();
        mColorGridPref.setSelectedColor(random ? "" : mBridge.getSelectedColor());
    }

    private String currentOrDefaultColor() {
        String color = mBridge.getSelectedColor();
        return color.isEmpty() ? BraveSolidColorGridPreference.getDefaultColor() : color;
    }

    @Override
    public MonotonicObservableSupplier<String> getPageTitle() {
        return mPageTitle;
    }
}
