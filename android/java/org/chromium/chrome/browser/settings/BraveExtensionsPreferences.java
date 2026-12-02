/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.settings;

import android.graphics.Bitmap;
import android.graphics.drawable.BitmapDrawable;
import android.os.Bundle;

import androidx.annotation.VisibleForTesting;
import androidx.preference.Preference;
import androidx.preference.PreferenceCategory;
import androidx.preference.PreferenceGroupAdapter;
import androidx.preference.PreferenceScreen;

import org.chromium.base.supplier.MonotonicObservableSupplier;
import org.chromium.base.supplier.ObservableSuppliers;
import org.chromium.base.supplier.SettableMonotonicObservableSupplier;
import org.chromium.brave.browser.extensions.BraveExtensionsSettingsBridge;
import org.chromium.brave.browser.extensions.BraveExtensionsSettingsBridge.ExtensionInfo;
import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.R;
import org.chromium.chrome.browser.util.TabUtils;
import org.chromium.components.browser_ui.settings.SettingsUtils;
import org.chromium.components.browser_ui.settings.search.BaseSearchIndexProvider;
import org.chromium.components.embedder_support.util.UrlConstants;

import java.text.Collator;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

/** Settings > Extensions, phones only. Lists the installed extensions with on/off switches. */
@NullMarked
public class BraveExtensionsPreferences extends BravePreferenceFragment
        implements BraveExtensionsSettingsBridge.Observer {
    private static final String PREF_DISCOVER_EXTENSIONS = "discover_extensions";
    private static final String PREF_MANAGE_EXTENSIONS = "manage_extensions";
    @VisibleForTesting static final String PREF_INSTALLED_EXTENSIONS = "installed_extensions";
    private static final String EXTENSION_KEY_PREFIX = "extension_";

    private final SettableMonotonicObservableSupplier<String> mPageTitle =
            ObservableSuppliers.createMonotonic();
    // Kept across updates so icons aren't reloaded each time.
    private final Map<String, BraveExtensionPreference> mExtensionPreferences = new HashMap<>();
    private @Nullable BraveExtensionsSettingsBridge mBridge;

    // Installed extensions aren't indexed, they're only known at runtime.
    public static final BaseSearchIndexProvider SEARCH_INDEX_DATA_PROVIDER =
            new BaseSearchIndexProvider(
                    BraveExtensionsPreferences.class.getName(), R.xml.brave_extensions_preferences);

    @Override
    public void onCreatePreferences(@Nullable Bundle savedInstanceState, @Nullable String rootKey) {
        super.onCreatePreferences(savedInstanceState, rootKey);
        mPageTitle.set(getString(R.string.menu_extensions));
        SettingsUtils.addPreferencesFromResource(this, R.xml.brave_extensions_preferences);

        setOpenUrlOnClick(PREF_DISCOVER_EXTENSIONS, UrlConstants.CHROME_WEBSTORE_URL);
        setOpenUrlOnClick(PREF_MANAGE_EXTENSIONS, UrlConstants.CHROME_EXTENSIONS_URL);

        mBridge = new BraveExtensionsSettingsBridge(getProfile(), this);
        updateExtensions();
    }

    @Override
    public void onDestroy() {
        if (mBridge != null) {
            mBridge.destroy();
            mBridge = null;
        }
        super.onDestroy();
    }

    @Override
    public MonotonicObservableSupplier<String> getPageTitle() {
        return mPageTitle;
    }

    @Override
    public String getMainMenuKey() {
        return "brave_extensions";
    }

    @Override
    protected PreferenceGroupAdapter onCreateAdapter(PreferenceScreen preferenceScreen) {
        return new BraveSettingsPreferenceGroupAdapter(preferenceScreen) {
            @Override
            protected boolean shouldClearIconTint(Preference preference) {
                return preference instanceof BraveExtensionPreference extensionPreference
                        && extensionPreference.hasExtensionIcon();
            }
        };
    }

    @Override
    public void onExtensionsChanged() {
        updateExtensions();
    }

    private void setOpenUrlOnClick(String key, String url) {
        Preference preference = findPreference(key);
        if (preference == null) return;
        preference.setOnPreferenceClickListener(
                p -> {
                    TabUtils.openURLWithBraveActivity(url);
                    return true;
                });
    }

    private void updateExtensions() {
        PreferenceCategory category = findPreference(PREF_INSTALLED_EXTENSIONS);
        BraveExtensionsSettingsBridge bridge = mBridge;
        if (bridge == null || category == null) return;

        List<ExtensionInfo> extensions = new ArrayList<>(bridge.getExtensions());
        Collator collator = Collator.getInstance();
        extensions.sort((a, b) -> collator.compare(a.name, b.name));

        Map<String, BraveExtensionPreference> removed = new HashMap<>(mExtensionPreferences);
        for (int i = 0; i < extensions.size(); i++) {
            ExtensionInfo info = extensions.get(i);
            BraveExtensionPreference preference = removed.remove(info.id);
            if (preference == null) {
                preference = createExtensionPreference(bridge, info.id);
                mExtensionPreferences.put(info.id, preference);
                category.addPreference(preference);
            }
            preference.setOrder(i);
            preference.setTitle(info.name);
            preference.setChecked(info.enabled);
            preference.setPinned(info.pinned);
            // Locked ones are managed from chrome://extensions.
            preference.setEnabled(info.canToggle);
        }
        for (BraveExtensionPreference preference : removed.values()) {
            mExtensionPreferences.remove(preference.getExtensionId());
            category.removePreference(preference);
        }
        category.setVisible(!extensions.isEmpty());
    }

    private BraveExtensionPreference createExtensionPreference(
            BraveExtensionsSettingsBridge bridge, String extensionId) {
        BraveExtensionPreference preference =
                new BraveExtensionPreference(getPreferenceManager().getContext(), extensionId);
        preference.setKey(EXTENSION_KEY_PREFIX + extensionId);
        preference.setIcon(R.drawable.ic_browser_extensions);
        preference.setOnPreferenceChangeListener(
                (p, newValue) -> bridge.setEnabled(extensionId, (boolean) newValue));

        int iconSize = getResources().getDimensionPixelSize(R.dimen.brave_extension_icon_size);
        bridge.loadIcon(
                extensionId,
                iconSize,
                (@Nullable Bitmap bitmap) -> {
                    if (bitmap == null) return;
                    preference.setHasExtensionIcon(true);
                    preference.setIcon(
                            new BitmapDrawable(preference.getContext().getResources(), bitmap));
                });
        return preference;
    }
}
