# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

# Remove unused MainSettings import (replaced inline with FQN BraveMainPreferencesBase)
#
# Remove AppearanceSettingsFragment import (Brave uses AppearancePreferences instead)
#
# Remove LanguageSettings import (Brave uses BraveLanguageSettings instead)
#
# Remove PrivacySettings import (Brave uses BravePrivacySettings instead)
java.imports(
    remove = [
        "org.chromium.chrome.browser.settings.MainSettings",
        "org.chromium.chrome.browser.appearance.settings.AppearanceSettingsFragment",
        "org.chromium.chrome.browser.language.settings.LanguageSettings",
        "org.chromium.chrome.browser.privacy.settings.PrivacySettings",
    ],
)

java.type(
    "SearchIndexProviderRegistry",
    # Use BraveMainPreferencesBase search index provider instead of MainSettings
    #
    # Remove AppearanceSettingsFragment provider (Brave uses AppearancePreferences instead)
    #
    # Remove LanguageSettings provider (Brave uses BraveLanguageSettings instead)
    #
    # Remove PrivacySettings provider (Brave uses BravePrivacySettings instead)
    #
    # Append Brave settings search index providers at the end of ALL_PROVIDERS (using FQN to avoid adding imports)
    java.initialiser(
        "ALL_PROVIDERS",
        replace_element = {
            "MainSettings.SEARCH_INDEX_DATA_PROVIDER": "org.chromium.chrome.browser.settings.BraveMainPreferencesBase.SEARCH_INDEX_DATA_PROVIDER",
        },
        remove_element = [
            "AppearanceSettingsFragment.SEARCH_INDEX_DATA_PROVIDER",
            "LanguageSettings.SEARCH_INDEX_DATA_PROVIDER",
            "PrivacySettings.SEARCH_INDEX_DATA_PROVIDER",
        ],
        append_element = [
            "org.chromium.chrome.browser.accessibility.BraveAccessibilitySettings.SEARCH_INDEX_DATA_PROVIDER",
            "org.chromium.components.browser_ui.site_settings.BraveSiteSettingsPreferencesBase.SEARCH_INDEX_DATA_PROVIDER",
            "org.chromium.chrome.browser.password_manager.settings.PasswordSettings.SEARCH_INDEX_DATA_PROVIDER",
            "org.chromium.chrome.browser.playlist.settings.BravePlaylistPreferences.SEARCH_INDEX_DATA_PROVIDER",
            "org.chromium.chrome.browser.privacy.settings.BravePrivacySettings.SEARCH_INDEX_DATA_PROVIDER",
            "org.chromium.chrome.browser.settings.BraveLeoDefaultModelPreferences.SEARCH_INDEX_DATA_PROVIDER",
            "org.chromium.chrome.browser.settings.BraveLeoPreferences.SEARCH_INDEX_DATA_PROVIDER",
            "org.chromium.chrome.browser.settings.BraveLicensePreferences.SEARCH_INDEX_DATA_PROVIDER",
            "org.chromium.chrome.browser.settings.MediaPreferences.SEARCH_INDEX_DATA_PROVIDER",
            "org.chromium.chrome.browser.settings.BackgroundImagesPreferences.SEARCH_INDEX_DATA_PROVIDER",
            "org.chromium.chrome.browser.settings.BraveStatsPreferences.SEARCH_INDEX_DATA_PROVIDER",
            "org.chromium.chrome.browser.settings.BraveOriginPreferences.SEARCH_INDEX_DATA_PROVIDER",
            "org.chromium.chrome.browser.settings.BraveSearchEnginesPreferences.SEARCH_INDEX_DATA_PROVIDER",
            "org.chromium.chrome.browser.settings.BraveSyncScreensPreference.SEARCH_INDEX_DATA_PROVIDER",
            "org.chromium.chrome.browser.settings.BraveWalletNetworksPreferenceFragment.SEARCH_INDEX_DATA_PROVIDER",
            "org.chromium.chrome.browser.settings.BraveWalletPreferences.SEARCH_INDEX_DATA_PROVIDER",
            "org.chromium.chrome.browser.settings.BraveWebrtcPolicyPreferencesFragment.SEARCH_INDEX_DATA_PROVIDER",
            "org.chromium.chrome.browser.decentralized_dns.settings.UnstoppableDomainsSettingsFragment.SEARCH_INDEX_DATA_PROVIDER",
            "org.chromium.chrome.browser.decentralized_dns.settings.ENSSettingsFragment.SEARCH_INDEX_DATA_PROVIDER",
            "org.chromium.chrome.browser.decentralized_dns.settings.SnsSettingsFragment.SEARCH_INDEX_DATA_PROVIDER",
            "org.chromium.chrome.browser.settings.developer.BraveQAPreferences.SEARCH_INDEX_DATA_PROVIDER",
            "org.chromium.chrome.browser.site_settings.BraveWalletEthereumConnectedSites.SEARCH_INDEX_DATA_PROVIDER",
            "org.chromium.chrome.browser.site_settings.BraveWalletSolanaConnectedSites.SEARCH_INDEX_DATA_PROVIDER",
            "org.chromium.chrome.browser.vpn.settings.BraveVpnPreferences.SEARCH_INDEX_DATA_PROVIDER",
            "org.chromium.brave.browser.customize_menu.settings.BraveCustomizeMenuPreferenceFragment.SEARCH_INDEX_DATA_PROVIDER",
            "org.chromium.chrome.browser.password_entry_edit.BlockedCredentialFragmentView.SEARCH_INDEX_DATA_PROVIDER",
            "org.chromium.chrome.browser.password_entry_edit.CredentialEditFragmentView.SEARCH_INDEX_DATA_PROVIDER",
            "org.chromium.chrome.browser.password_entry_edit.FederatedCredentialFragmentView.SEARCH_INDEX_DATA_PROVIDER",
            "org.chromium.brave.browser.quick_search_engines.settings.QuickSearchEnginesFragment.SEARCH_INDEX_DATA_PROVIDER",
            "org.chromium.brave.browser.custom_search_engines.settings.AddCustomSearchEnginePreferenceFragment.SEARCH_INDEX_DATA_PROVIDER",
            "org.chromium.chrome.browser.settings.AppearancePreferences.SEARCH_INDEX_DATA_PROVIDER",
            "org.chromium.chrome.browser.language.settings.BraveLanguageSettings.SEARCH_INDEX_DATA_PROVIDER",
            "org.chromium.chrome.browser.settings.BraveExtensionsPreferences.SEARCH_INDEX_DATA_PROVIDER",
            "org.chromium.chrome.browser.sync.settings.BraveManageSyncSettings.SEARCH_INDEX_DATA_PROVIDER",
        ],
    ),
)
