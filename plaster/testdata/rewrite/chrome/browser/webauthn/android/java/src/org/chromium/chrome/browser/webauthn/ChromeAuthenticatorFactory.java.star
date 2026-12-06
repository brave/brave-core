# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

java.type(
    "ChromeAuthenticatorFactory",
    java.constructor(
        # Use Brave's autofill availability so the passkey mode matches native
        # platform autofill ("Autofill using another service" with Google as the
        # Android autofill service). Otherwise passkey requests reach the native
        # TouchToFill sheet without a password manager driver and crash.
        #
        # The bytecode redirect of this method doesn't apply to method references.
        re.match(
            re.literal("AutofillClientProviderUtils::getAndroidAutofillFrameworkAvailability"),
            replace = "org.chromium.chrome.browser.autofill.BraveAutofillClientProviderUtils::getAndroidAutofillFrameworkAvailability",
        ),
    ),
)
