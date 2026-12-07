# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

java.type(
    "CachedFlag",
    # Make mDefaultValue protected and non-final so BraveCachedFlag can override it from the subclass constructor via maybeOverrideDefaultValue(), replacing the fragile bytecode deleteField/makeProtectedField approach.
    java.field("mDefaultValue", visibility = java.PROTECTED, drop_modifiers = "final"),
)
