package org.chromium.chrome.browser.foo;

public class Registry {
    public static final List<SearchIndexProvider> ALL_PROVIDERS =
            List.of(
                    BraveMainSettings.SEARCH_INDEX_DATA_PROVIDER,
                    BraveAccessibilitySettings.SEARCH_INDEX_DATA_PROVIDER);

    private static final int[] MENU_IDS = {
        R.id.contextmenu_open,
        R.id.contextmenu_copy,
        R.id.contextmenu_copy_clean_link,
    };

    void f() {
        int[] inline = {1, 2, 3};
    }
}
