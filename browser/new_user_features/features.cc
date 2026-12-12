/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/new_user_features/features.h"

namespace new_user_features::features {

BASE_FEATURE(kNewUserFeaturesTest, base::FEATURE_DISABLED_BY_DEFAULT);
const base::FeatureParam<bool> kNewUserFeaturesTestNewUserOnly{
    &kNewUserFeaturesTest, "new_user_only", true};

}  // namespace new_user_features::features
