# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

py.function(
    "gen_changelog",
    # Omit the channel suffix from the changelog doc directory on stable.
    py.statement("gzlog_dir.mkdir(parents=True, exist_ok=True)", insert_before = """if config.channel == "stable":
    gzlog_dir = (config.staging_dir / f"usr/share/doc/{config.info_vars['PACKAGE']}")"""),
)

py.type(
    "InstallerConfig",
    # Add `package_and_channel` field to `InstallerConfig`.
    py.assignment("include_setuid_sandbox", insert_after = 'package_and_channel: str = ""'),
    py.method(
        "get_icon_artifacts",
        # Use Brave's channel icon suffixes for Brave brandings.
        py.condition('self.branding == "google_chrome"', insert_after = 'icon_suffix = {"beta": "_beta", "dev": "_dev", "nightly": "_nightly", "unstable": "_dev"}.get(self.channel, "") if self.branding in ("brave", "brave_origin") else ""'),
    ),
)

# Load the Brave chromium_src override.
py.inline_chromium_src_override()
