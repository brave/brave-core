# Copyright (c) 2026 The Brave Authors. All rights reserved.
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

cxx.pp_if(
    "BUILDFLAG(IS_IOS)",
    # Handle kDeviceManagementError on Android too.
    #
    # SyncService::UserActionableError::kDeviceManagementError is declared for
    # IS_IOS || IS_ANDROID, but these switches only handle it on iOS, because
    # upstream does not build the built-in backend on Android. Brave does, so
    # the unhandled case breaks -Wswitch.
    re.match(re.literal("#if BUILDFLAG(IS_IOS)"), replace = "#if BUILDFLAG(IS_IOS) || BUILDFLAG(IS_ANDROID)"),
    nth = 1,
)

cxx.pp_if(
    "BUILDFLAG(IS_IOS)",
    # Handle kDeviceManagementError on Android too.
    #
    # SyncService::UserActionableError::kDeviceManagementError is declared for
    # IS_IOS || IS_ANDROID, but these switches only handle it on iOS, because
    # upstream does not build the built-in backend on Android. Brave does, so
    # the unhandled case breaks -Wswitch.
    re.match(re.literal("#if BUILDFLAG(IS_IOS)"), replace = "#if BUILDFLAG(IS_IOS) || BUILDFLAG(IS_ANDROID)"),
    nth = 2,
)

cxx.pp_if(
    "BUILDFLAG(IS_IOS)",
    # Handle kDeviceManagementError on Android too.
    #
    # SyncService::UserActionableError::kDeviceManagementError is declared for
    # IS_IOS || IS_ANDROID, but these switches only handle it on iOS, because
    # upstream does not build the built-in backend on Android. Brave does, so
    # the unhandled case breaks -Wswitch.
    re.match(re.literal("#if BUILDFLAG(IS_IOS)"), replace = "#if BUILDFLAG(IS_IOS) || BUILDFLAG(IS_ANDROID)"),
    nth = 3,
)
