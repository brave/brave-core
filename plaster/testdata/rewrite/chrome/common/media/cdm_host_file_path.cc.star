# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

cxx.pp_if(
    "BUILDFLAG(GOOGLE_CHROME_BRANDING)",
    # Always provide real CDM host file paths
    #
    # Upstream only fills in CDM host file paths (needed for Widevine host
    # verification) for official Google Chrome builds, and stubs them out
    # otherwise. Brave ships signed binaries like Chrome and needs the real
    # paths regardless of GOOGLE_CHROME_BRANDING.
    re.match(re.literal("#if BUILDFLAG(GOOGLE_CHROME_BRANDING)"), replace = "#if 1  // Always take the real path below; see description."),
)
