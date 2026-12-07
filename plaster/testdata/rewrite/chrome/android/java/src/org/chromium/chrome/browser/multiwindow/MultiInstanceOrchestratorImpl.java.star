# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

# Remove final to allow BraveMultiInstanceOrchestratorImpl to extend it.
java.type(
    "MultiInstanceOrchestratorImpl",
    # Make constructor package-private to allow BraveMultiInstanceOrchestratorImpl to call super().
    java.constructor(visibility = java.PACKAGE),
    drop_modifiers = "final",
)
