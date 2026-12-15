/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.settings;

import android.content.Intent;
import android.graphics.Bitmap;
import android.graphics.drawable.BitmapDrawable;
import android.net.Uri;
import android.os.Bundle;
import android.view.View;

import androidx.annotation.VisibleForTesting;
import androidx.preference.Preference;
import androidx.preference.PreferenceCategory;
import androidx.preference.PreferenceGroupAdapter;
import androidx.preference.PreferenceScreen;

import org.chromium.base.supplier.MonotonicObservableSupplier;
import org.chromium.base.supplier.ObservableSuppliers;
import org.chromium.base.supplier.OneshotSupplier;
import org.chromium.base.supplier.SettableMonotonicObservableSupplier;
import org.chromium.brave.browser.extensions.ExtensionsSettingsBridge;
import org.chromium.brave.browser.extensions.ExtensionsSettingsBridge.ExtensionInfo;
import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.R;
import org.chromium.chrome.browser.IntentHandler;
import org.chromium.chrome.browser.document.ChromeLauncherActivity;
import org.chromium.components.browser_ui.settings.SettingsUtils;
import org.chromium.components.browser_ui.settings.search.BaseSearchIndexProvider;
import org.chromium.components.embedder_support.util.UrlConstants;
import org.chromium.ui.base.WindowAndroid;

import java.text.Collator;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

/** Settings > Extensions, phones only. Lists the installed extensions with on/off switches. */
@NullMarked
public class BraveExtensionsPreferences extends BravePreferenceFragment
        implements ExtensionsSettingsBridge.Observer {
    private static final String PREF_DISCOVER_EXTENSIONS = "discover_extensions";
    private static final String PREF_MANAGE_EXTENSIONS = "manage_extensions";
    @VisibleForTesting static final String PREF_INSTALLED_EXTENSIONS = "installed_extensions";
    private static final String EXTENSION_KEY_PREFIX = "extension_";

    private final SettableMonotonicObservableSupplier<String> mPageTitle =
            ObservableSuppliers.createMonotonic();
    // Kept across updates so icons aren't reloaded each time.
    private final Map<String, BraveExtensionPreference> mExtensionPreferences = new HashMap<>();
    private final Map<String, ExtensionInfo> mExtensionInfos = new HashMap<>();
    private @Nullable ExtensionsSettingsBridge mBridge;
    private @Nullable OneshotSupplier<WindowAndroid> mWindowAndroidSupplier;
    // The extension the open menu is for.
    private @Nullable String mMenuExtensionId;
    private @Nullable BraveExtensionMenu mMenu;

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

        mBridge = new ExtensionsSettingsBridge(getProfile(), this);
        updateExtensions();
    }

    /** The window the remove dialog shows over. */
    public void setWindowAndroidSupplier(OneshotSupplier<WindowAndroid> windowAndroidSupplier) {
        mWindowAndroidSupplier = windowAndroidSupplier;
    }

    @Override
    public void onDestroy() {
        dismissMenu();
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
                    Intent intent = new Intent(Intent.ACTION_VIEW, Uri.parse(url));
                    intent.putExtra(
                            IntentHandler.EXTRA_TAB_OPEN_TYPE,
                            IntentHandler.TabOpenType.REUSE_URL_MATCHING_TAB_ELSE_NEW_TAB);
                    intent.setClass(requireActivity(), ChromeLauncherActivity.class);
                    intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TOP);
                    IntentHandler.startActivityForTrustedIntent(requireActivity(), intent);
                    return true;
                });
    }

    private void updateExtensions() {
        PreferenceCategory category = findPreference(PREF_INSTALLED_EXTENSIONS);
        ExtensionsSettingsBridge bridge = mBridge;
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
            mExtensionInfos.put(info.id, info);
            preference.setOrder(i);
            preference.setTitle(info.name);
            preference.setChecked(info.enabled);
            preference.setPinned(info.pinned);
            // Locked ones are managed from chrome://extensions.
            preference.setEnabled(info.canToggle);
        }
        for (BraveExtensionPreference preference : removed.values()) {
            String extensionId = preference.getExtensionId();
            mExtensionPreferences.remove(extensionId);
            mExtensionInfos.remove(extensionId);
            category.removePreference(preference);
            if (extensionId.equals(mMenuExtensionId)) dismissMenu();
        }
        category.setVisible(!extensions.isEmpty());
    }

    private BraveExtensionPreference createExtensionPreference(
            ExtensionsSettingsBridge bridge, String extensionId) {
        BraveExtensionPreference preference =
                new BraveExtensionPreference(getPreferenceManager().getContext(), extensionId);
        preference.setKey(EXTENSION_KEY_PREFIX + extensionId);
        preference.setIcon(R.drawable.ic_browser_extensions);
        preference.setOnPreferenceChangeListener(
                (p, newValue) -> bridge.setEnabled(extensionId, (boolean) newValue));
        preference.setOnMoreClickListener(
                (row, moreButton) -> showMenu(extensionId, row, moreButton));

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

    @VisibleForTesting
    void showMenu(String extensionId, View row, View moreButton) {
        ExtensionsSettingsBridge bridge = mBridge;
        ExtensionInfo info = mExtensionInfos.get(extensionId);
        BraveExtensionPreference preference = mExtensionPreferences.get(extensionId);
        if (bridge == null || info == null || preference == null) return;

        dismissMenu();
        mMenuExtensionId = extensionId;
        mMenu =
                new BraveExtensionMenu(
                        row,
                        moreButton,
                        info,
                        preference.hasExtensionIcon() ? preference.getIcon() : null,
                        new BraveExtensionMenu.Delegate() {
                            @Override
                            public boolean setPinned(boolean pinned) {
                                return bridge.setPinned(extensionId, pinned);
                            }

                            @Override
                            public boolean setIncognitoEnabled(boolean enabled) {
                                return bridge.setIncognitoEnabled(extensionId, enabled);
                            }

                            @Override
                            public void showSitePermissions() {
                                Intent intent =
                                        new Intent(
                                                Intent.ACTION_VIEW,
                                                Uri.parse(
                                                        UrlConstants.CHROME_EXTENSIONS_URL
                                                                + "sitePermissions"));
                                intent.putExtra(
                                        IntentHandler.EXTRA_TAB_OPEN_TYPE,
                                        IntentHandler.TabOpenType
                                                .REUSE_URL_MATCHING_TAB_ELSE_NEW_TAB);
                                intent.setClass(requireActivity(), ChromeLauncherActivity.class);
                                intent.addFlags(
                                        Intent.FLAG_ACTIVITY_NEW_TASK
                                                | Intent.FLAG_ACTIVITY_CLEAR_TOP);
                                IntentHandler.startActivityForTrustedIntent(
                                        requireActivity(), intent);
                            }

                            @Override
                            public void showWebPermissions() {
                                bridge.showSiteSettings(extensionId);
                            }

                            @Override
                            public void showOptions() {
                                if (info.optionsUrl != null) {
                                    Intent intent =
                                            new Intent(
                                                    Intent.ACTION_VIEW, Uri.parse(info.optionsUrl));
                                    intent.putExtra(
                                            IntentHandler.EXTRA_TAB_OPEN_TYPE,
                                            IntentHandler.TabOpenType
                                                    .REUSE_URL_MATCHING_TAB_ELSE_NEW_TAB);
                                    intent.setClass(
                                            requireActivity(), ChromeLauncherActivity.class);
                                    intent.addFlags(
                                            Intent.FLAG_ACTIVITY_NEW_TASK
                                                    | Intent.FLAG_ACTIVITY_CLEAR_TOP);
                                    IntentHandler.startActivityForTrustedIntent(
                                            requireActivity(), intent);
                                }
                            }

                            @Override
                            public void remove() {
                                WindowAndroid window =
                                        mWindowAndroidSupplier != null
                                                ? mWindowAndroidSupplier.get()
                                                : null;
                                if (window != null) bridge.uninstall(extensionId, window);
                            }
                        });
        mMenu.show();
    }

    @VisibleForTesting
    @Nullable BraveExtensionMenu getMenu() {
        return mMenu;
    }

    private void dismissMenu() {
        if (mMenu != null) {
            mMenu.dismiss();
            mMenu = null;
        }
        mMenuExtensionId = null;
    }
}
