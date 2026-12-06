# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

# Instantiate Brave's snackbar manager.
#
# Fully-qualified instead of imported, to avoid colliding with the
# upstream SnackbarManager import — still needed elsewhere in this file.
java.construction("SnackbarManager", replace = "org.chromium.chrome.browser.ui.messages.snackbar.BraveSnackbarManager")

java.type(
    "ChromeActivity",
    # Add a hook called once tab state has been restored.
    #
    # Lets Brave-side code act on it without having to patch every
    # ChromeActivity subclass.
    java.method("clearToolbarResourceCache", insert_before = "public void onTabStateInitializedHandler() {}"),
)
