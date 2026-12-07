# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

java.type(
    "ChromeTabbedActivity",
    java.method(
        "initializeCompositor",
        java.anonymous(
            "TabModelSelectorTabModelObserver",
            # Only remove a window with zero tabs when Brave allows it
            java.method(
                "closeIfNoTabsAndHomepageEnabled",
                rename_to_impl = "closeIfNoTabsAndHomepageEnabled_ChromiumImpl",
                wrapper = """if (getTabModelSelector().getTotalTabCount() == 0) {
    shouldRemoveWindowWithZeroTabs = shouldRemoveWindowWithZeroTabs && org.chromium.chrome.browser.partnercustomizations.CloseBraveManager.shouldCloseAppWithZeroTabs();
}
closeIfNoTabsAndHomepageEnabled_ChromiumImpl(isPendingClosure, shouldRemoveWindowWithZeroTabs);""",
            ),
        ),
    ),
    java.method(
        "createTabModels",
        java.anonymous(
            "TabModelSelectorObserver",
            # Notify Brave once tab state has been initialized
            java.method(
                "onTabStateInitialized",
                rename_to_impl = "onTabStateInitialized_ChromiumImpl",
                impl_visibility = java.PRIVATE,
                wrapper = "onTabStateInitialized_ChromiumImpl();\nonTabStateInitializedHandler();",
            ),
        ),
    ),
    java.method(
        "onSaveInstanceState",
        # Keep the Private tab cipher key when the activity is recreated.
        #
        # The key that encrypts Private tab state is only created the first time a
        # Private tab's state is saved. A Private New Tab page is never saved, so
        # when it is the only Private tab, no key exists. Without a key, Chromium
        # cannot restore Private tabs after the activity is recreated, and the
        # Private New Tab page is lost. Create the key before the instance state is
        # saved so the Private tabs can be restored.
        java.statement("super.onSaveInstanceState(outState);", insert_after = """if (mIsRecreating) {
    CipherLazyHolder.sCipherInstance.getCipher(javax.crypto.Cipher.ENCRYPT_MODE);
}"""),
        params = ["Bundle"],
    ),
)
