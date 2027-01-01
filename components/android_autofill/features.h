/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_ANDROID_AUTOFILL_FEATURES_H_
#define BRAVE_COMPONENTS_ANDROID_AUTOFILL_FEATURES_H_

#include "base/feature_list.h"

class PrefService;

namespace brave_autofill::features {

// Kill switch for offering the OS/platform autofill service as an additional
// fill-suggestion source while Brave's local (built-in) password manager is
// the active manager.
BASE_DECLARE_FEATURE(kBraveAndroidAutofillOsFallback);

bool IsAndroidAutofillOsFallbackEnabledForProfile(
    const PrefService& pref_service);

}  // namespace brave_autofill::features

#endif  // BRAVE_COMPONENTS_ANDROID_AUTOFILL_FEATURES_H_
