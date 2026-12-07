java.type(
    "Registry",
    # Brave's providers, in place of the settings Brave replaces.
    java.initialiser(
        "ALL_PROVIDERS",
        remove_element = ["AppearanceSettingsFragment.SEARCH_INDEX_DATA_PROVIDER", "PrivacySettings.SEARCH_INDEX_DATA_PROVIDER"],
        append_element = ["BraveAccessibilitySettings.SEARCH_INDEX_DATA_PROVIDER"],
        replace_element = {"MainSettings.SEARCH_INDEX_DATA_PROVIDER": "BraveMainSettings.SEARCH_INDEX_DATA_PROVIDER"},
    ),
    # The clean-link item's id.
    java.initialiser("MENU_IDS", append_element = "R.id.contextmenu_copy_clean_link"),
    java.method(
        "f",
        # A local array, on one line.
        java.initialiser("inline", append_element = "3"),
    ),
)
