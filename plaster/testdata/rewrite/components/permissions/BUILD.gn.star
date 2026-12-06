# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

# Add the Brave permissions sources.
# Add the Brave permissions deps.
# Add the Brave permissions public deps.
gn.target(
    "permissions",
    add = {"sources": "brave_components_permissions_sources", "deps": "brave_components_permissions_deps", "public_deps": "brave_components_permissions_public_deps"},
)

# Build the common permissions code as a component.
gn.target(
    "permissions_common",
    type = "source_set",
    retype = "component",
)

# Add the Brave permissions sources.
# Add the Brave permissions deps.
# Add the Brave permissions public deps.
gn.imports(add = ["//brave/components/permissions/sources.gni"])
