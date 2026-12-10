/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_NEW_USER_FEATURES_FEATURES_H_
#define BRAVE_BROWSER_NEW_USER_FEATURES_FEATURES_H_

#include "base/feature_list.h"
#include "base/metrics/field_trial_params.h"

namespace new_user_features::features {

// Only used for testing.
BASE_DECLARE_FEATURE(kNewUserFeaturesTest);
extern const base::FeatureParam<bool> kNewUserFeaturesTestNewUserOnly;

}  // namespace new_user_features::features

#endif  // BRAVE_BROWSER_NEW_USER_FEATURES_FEATURES_H_
