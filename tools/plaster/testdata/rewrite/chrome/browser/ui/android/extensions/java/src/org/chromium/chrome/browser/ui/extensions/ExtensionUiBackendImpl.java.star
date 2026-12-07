# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

java.type(
    "ExtensionUiBackendImpl",
    java.method(
        "isEnabled",
        # Show the extensions UI only on tablets with BraveAndroidExtensions on.
        #
        # The phone UI isn't supported yet.
        java.statement("return true;", replace = "return BraveExtensionUiBackendUtil.isEnabled();"),
    ),
)
