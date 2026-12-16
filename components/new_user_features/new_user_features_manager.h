/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_NEW_USER_FEATURES_NEW_USER_FEATURES_MANAGER_H_
#define BRAVE_COMPONENTS_NEW_USER_FEATURES_NEW_USER_FEATURES_MANAGER_H_

#include <string_view>

#include "base/feature_list.h"
#include "base/metrics/field_trial_params.h"

class PrefService;

namespace new_user_features {

// Tracks features that, when enabled, should only apply to users who were on
// their first run at the time. Once a feature is enabled at first run, it
// stays enabled for that user. If a feature's "new user only" param is false,
// the feature applies to both new and existing users.
class NewUserFeaturesManager {
 public:
  virtual ~NewUserFeaturesManager();

  // Returns true if `feature` was enabled at first run, or if `feature` is
  // enabled and `new_user_only_param` is present and false. A null
  // `new_user_only_param` is treated as true.
  static bool IsFeatureEnabled(
      PrefService* local_state,
      const base::Feature& feature,
      const base::FeatureParam<bool>* new_user_only_param);

  virtual bool IsFeatureEnabled(const base::Feature& feature) const = 0;
  // Returns false if `feature_name` is not a known new user feature.
  virtual bool IsFeatureEnabled(std::string_view feature_name) const = 0;

  static void SetEnabledAtFirstRunForTesting(PrefService* local_state,
                                             const base::Feature& feature);
};

}  // namespace new_user_features

#endif  // BRAVE_COMPONENTS_NEW_USER_FEATURES_NEW_USER_FEATURES_MANAGER_H_
