# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

# Add Brave imports beneath the Settings search package declaration.
re.match(re.pattern(r"^(package [^;]+;\n)", multiline = True), replace = "${1}\nimport org.chromium.chrome.browser.theme.BraveDynamicColors;\nimport org.chromium.components.browser_ui.settings.BraveSettingsIconTintUtils;")

java.type(
    "SettingsSearchCoordinator",
    # Apply the Dynamic Colors tint to the Settings search icon by wrapping
    # initializeSearchUi. The upstream body is renamed to
    # initializeSearchUi_ChromiumImpl; a thin initializeSearchUi wrapper calls it
    # and then applies the tint. Anchored on the method signature (a stable
    # landmark), not on an interior statement.
    java.method(
        "initializeSearchUi",
        rename_to_impl = "initializeSearchUi_ChromiumImpl",
        impl_visibility = java.PRIVATE,
        wrapper = """initializeSearchUi_ChromiumImpl(savedState);
View searchBox = requireViewById(R.id.search_box);
BraveSettingsIconTintUtils.applyIconTint(searchBox.requireViewById(R.id.search_icon), BraveDynamicColors.isDynamicColorsEnabled());""",
    ),
)
