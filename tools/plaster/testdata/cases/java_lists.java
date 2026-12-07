package org.chromium.chrome.browser.foo;

public class Registry {
    public static final List<SearchIndexProvider> ALL_PROVIDERS =
            List.of(
                    MainSettings.SEARCH_INDEX_DATA_PROVIDER,
                    // Appearance.
                    AppearanceSettingsFragment.SEARCH_INDEX_DATA_PROVIDER,
                    PrivacySettings.SEARCH_INDEX_DATA_PROVIDER);

    private static final int[] MENU_IDS = {
        R.id.contextmenu_open,
        R.id.contextmenu_copy,
    };

    void f() {
        int[] inline = {1, 2};
    }
}
