# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

# Mobile Android has the same profile-before-browser startup order.
cxx.pp_if("BUILDFLAG(IS_DESKTOP_ANDROID)", set_condition = "BUILDFLAG(IS_ANDROID)")
