# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

# Build the Android extensions code with the core.
cxx.pp_if("BUILDFLAG(ENABLE_DESKTOP_ANDROID_EXTENSIONS)", set_condition = "BUILDFLAG(ENABLE_EXTENSIONS_CORE)", expect = 10)

# Build the Android extensions code with the core.
cxx.pp_if("!BUILDFLAG(ENABLE_DESKTOP_ANDROID_EXTENSIONS)", set_condition = "!BUILDFLAG(ENABLE_EXTENSIONS_CORE)")
