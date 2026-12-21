/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.settings;

import android.content.Context;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.LayerDrawable;
import android.os.Bundle;

import androidx.annotation.Px;
import androidx.appcompat.app.AlertDialog;
import androidx.appcompat.content.res.AppCompatResources;
import androidx.preference.Preference;
import androidx.preference.PreferenceCategory;
import androidx.preference.PreferenceGroupAdapter;
import androidx.preference.PreferenceScreen;

import org.chromium.base.supplier.MonotonicObservableSupplier;
import org.chromium.base.supplier.ObservableSuppliers;
import org.chromium.base.supplier.SettableMonotonicObservableSupplier;
import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.R;
import org.chromium.chrome.browser.BraveRelaunchUtils;
import org.chromium.chrome.browser.app_icon.BraveAppIconManager;
import org.chromium.chrome.browser.app_icon.BraveAppIconManager.AppIcon;
import org.chromium.components.browser_ui.settings.ChromeBasePreference;
import org.chromium.components.browser_ui.settings.SettingsUtils;
import org.chromium.components.browser_ui.settings.search.BaseSearchIndexProvider;

/** Lets the user choose the launcher icon. */
@NullMarked
public class BraveAppIconPreferences extends BravePreferenceFragment {
    private static final String PREF_BRAVE_ICONS = "brave_icons";

    private final SettableMonotonicObservableSupplier<String> mPageTitle =
            ObservableSuppliers.createMonotonic();
    private @Nullable AlertDialog mChangeAppIconDialog;

    @Override
    public void onCreatePreferences(@Nullable Bundle savedInstanceState, @Nullable String rootKey) {
        super.onCreatePreferences(savedInstanceState, rootKey);
        mPageTitle.set(getString(R.string.prefs_change_app_icon));
        SettingsUtils.addPreferencesFromResource(this, R.xml.brave_app_icon_preferences);

        PreferenceCategory category = findPreference(PREF_BRAVE_ICONS);
        assert category != null;
        Context context = getPreferenceManager().getContext();
        // Matches the click handler: no icon is marked when there is no launcher entry.
        AppIcon current = BraveAppIconManager.getIcon();
        @Nullable AppIcon selected = BraveAppIconManager.isApplied(current) ? current : null;
        @Px int iconSize = getResources().getDimensionPixelSize(R.dimen.app_icon_preference_size);
        for (AppIcon icon : AppIcon.values()) {
            ChromeBasePreference preference = new ChromeBasePreference(context);
            preference.setKey(icon.name());
            preference.setTitle(icon.getLabel());
            preference.setIcon(getIconDrawable(context, icon, iconSize));
            preference.setPersistent(false);
            if (icon == selected) {
                preference.setWidgetLayoutResource(R.layout.app_icon_selected_widget);
            }
            preference.setOnPreferenceClickListener(
                    p -> {
                        if (!BraveAppIconManager.isApplied(icon)) showChangeAppIconDialog(icon);
                        return true;
                    });
            category.addPreference(preference);
        }
    }

    @Override
    protected PreferenceGroupAdapter onCreateAdapter(PreferenceScreen preferenceScreen) {
        return new BraveSettingsPreferenceGroupAdapter(preferenceScreen) {
            @Override
            protected boolean shouldClearIconTint(Preference preference) {
                // App icons are shown in their own colors.
                return true;
            }
        };
    }

    @Override
    public MonotonicObservableSupplier<String> getPageTitle() {
        return mPageTitle;
    }

    // The screen lists icons built at runtime; its Settings entry is indexed by main settings.
    public static final BaseSearchIndexProvider SEARCH_INDEX_DATA_PROVIDER =
            new BaseSearchIndexProvider(
                    BraveAppIconPreferences.class.getName(), BaseSearchIndexProvider.INDEX_OPT_OUT);

    /** Returns {@code icon}'s launcher drawable scaled to {@code size}. */
    public static Drawable getIconDrawable(Context context, AppIcon icon, @Px int size) {
        Drawable drawable = AppCompatResources.getDrawable(context, icon.getIcon());
        assert drawable != null;
        // Launcher icons are adaptive icons with a 108dp intrinsic size; a layer pins the size.
        LayerDrawable sized = new LayerDrawable(new Drawable[] {drawable});
        sized.setLayerSize(0, size, size);
        return sized;
    }

    @Override
    public void onDestroyView() {
        // Dismiss the dialog so its window does not outlive the fragment's activity.
        if (mChangeAppIconDialog != null) {
            mChangeAppIconDialog.dismiss();
            mChangeAppIconDialog = null;
        }
        super.onDestroyView();
    }

    private void showChangeAppIconDialog(AppIcon icon) {
        if (mChangeAppIconDialog != null && mChangeAppIconDialog.isShowing()) return;
        mChangeAppIconDialog =
                new AlertDialog.Builder(
                                requireContext(), R.style.ThemeOverlay_BrowserUI_AlertDialog)
                        .setTitle(R.string.change_app_icon_dialog_title)
                        .setMessage(
                                getString(R.string.change_app_icon_dialog_restart_message)
                                        + "\n\n"
                                        + getString(
                                                R.string.change_app_icon_dialog_shortcut_message))
                        .setNegativeButton(R.string.cancel, null)
                        .setPositiveButton(
                                R.string.change_app_icon_dialog_confirm,
                                (dialog, which) -> {
                                    BraveAppIconManager.setIcon(icon);
                                    BraveRelaunchUtils.restart();
                                })
                        .show();
    }
}
