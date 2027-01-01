/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/android_autofill/features.h"

#include "brave/components/android_autofill/pref_names.h"
#include "components/prefs/pref_service.h"

namespace brave_autofill::features {

// TODO(crbug.com/TODO): PoC-only default. Flip back to
// FEATURE_DISABLED_BY_DEFAULT once this has a real Settings UI toggle.
BASE_FEATURE(kBraveAndroidAutofillOsFallback,
             base::FEATURE_ENABLED_BY_DEFAULT);

bool IsAndroidAutofillOsFallbackEnabledForProfile(
    const PrefService& pref_service) {
  return base::FeatureList::IsEnabled(kBraveAndroidAutofillOsFallback) &&
         pref_service.GetBoolean(prefs::kUseOsAutofillAsFallback);
}

}  // namespace brave_autofill::features
