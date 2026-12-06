# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

# Add import for UrlConstants.
re.match(re.pattern(r"import org\.chromium\.chrome\.R;"), replace = "import org.chromium.chrome.R;\nimport org.chromium.components.embedder_support.util.UrlConstants;")

java.type(
    "AppInstallMenuHandler",
    java.method(
        "doUniversalInstall",
        java.condition(
            "controller == null",
            # Always make chrome:// schemes install rather than creating a shortcut (shortcuts can't handle chrome: urls).
            re.match(
                re.literal("controller == null"),
                replace = "(currentTab.getUrl() != null && UrlConstants.CHROME_SCHEME.equals(currentTab.getUrl().getScheme())) || controller == null",
            ),
        ),
        # Skip the Install/Create shortcut bottom sheet and add to Home screen directly.
        java.statement(
            "boolean webAppInstalled =",
            insert_before = "if (BraveAppInstallMenuHandlerUtils.shouldAddToHomescreenOnly()) return doAddToHomescreen(activity, windowAndroid, modalDialogManager, currentTab, AppMenuVerbiage.APP_MENU_OPTION_ADD_TO_HOMESCREEN);",
        ),
    ),
)
