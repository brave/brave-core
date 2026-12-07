# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

java.type(
    "TabbedAppMenuPropertiesDelegate",
    # Make shouldShowDefaultBrowserPromo() overridable.
    #
    # BraveTabbedAppMenuPropertiesDelegate shows the default browser menu item
    # whenever Brave is not the default browser, instead of relying on the
    # upstream promo state and feature flag.
    java.method("shouldShowDefaultBrowserPromo", visibility = java.PROTECTED),
)
