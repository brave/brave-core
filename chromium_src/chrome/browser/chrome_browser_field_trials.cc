/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "chrome/browser/chrome_browser_field_trials.h"

#include "build/build_config.h"
#include "extensions/buildflags/buildflags.h"

#if BUILDFLAG(IS_ANDROID) && BUILDFLAG(ENABLE_EXTENSIONS_CORE)
// Implemented in
// brave/browser/extensions/android/brave_extension_field_trials.cc, which
// owns the kBraveAndroidExtensions check and the Brave feature deps.
void BraveRegisterFeatureOverrides(base::FeatureList* feature_list);
#endif  // BUILDFLAG(IS_ANDROID) && BUILDFLAG(ENABLE_EXTENSIONS_CORE)

#include <chrome/browser/chrome_browser_field_trials.cc>
