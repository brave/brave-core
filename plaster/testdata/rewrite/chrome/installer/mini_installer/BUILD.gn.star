# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

# Make the Brave archive action available.
gn.imports(add = ["//brave/chromium_src/chrome/installer/mini_installer/build.gni"])

# Build the installer archive with the Brave dependencies.
gn.target(
    "mini_installer_archive",
    type = "action",
    retype = "brave_mini_installer_archive_action",
)

gn.template(
    "generate_mini_installer",
    gn.target(
        "target_name",
        # Let `generate_mini_installer()` callers add deps.
        gn.condition("defined(invoker.extra_deps)", add = {"deps": "invoker.extra_deps"}),
        type = "executable",
    ),
)

# Build the delta installer.
re.match(re.pattern("^([ \\t]*generate_mini_installer\\(\"mini_installer\"\\) \\{[ \\t]*)$", multiline = True), replace = "generate_mini_installer(\"delta_installer_unsigned\") {\n  rc_file = \"$$target_gen_dir/packed_delta_files.rc\"\n  extra_deps = [ \"//brave:delta_installer_archive\" ]\n}\n\n${1}")
