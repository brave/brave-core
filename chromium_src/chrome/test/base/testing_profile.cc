/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "brave/components/constants/pref_names.h"
#include "components/gcm_driver/gcm_buildflags.h"
#include "components/prefs/pref_service.h"

namespace {

void EnableBraveGCMForTesting(PrefService& prefs) {
#if !BUILDFLAG(USE_GCM_FROM_PLATFORM)
  prefs.SetBoolean(kBraveGCMChannelStatus, true);
#endif
}

}  // namespace

#include <chrome/test/base/testing_profile.cc>
