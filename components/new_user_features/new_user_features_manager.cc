/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/new_user_features/new_user_features_manager.h"

#include "base/check.h"
#include "brave/components/new_user_features/pref_names.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"

namespace new_user_features {

NewUserFeaturesManager::~NewUserFeaturesManager() = default;

// static
bool NewUserFeaturesManager::IsFeatureEnabled(
    PrefService* local_state,
    const base::Feature& feature,
    const base::FeatureParam<bool>* new_user_only_param) {
  CHECK(local_state);
  // Once a feature is enabled at first run, it stays enabled for that user.
  if (local_state->GetDict(prefs::kEnabledAtFirstRun)
          .FindBool(feature.name)
          .value_or(false)) {
    return true;
  }
  // A disabled feature that wasn't enabled at first run never applies.
  if (!base::FeatureList::IsEnabled(feature)) {
    return false;
  }
  // If the feature is enabled and the "new user only" param is false, the
  // feature applies to new and existing users like a normal feature.
  return new_user_only_param && !new_user_only_param->Get();
}

// static
void NewUserFeaturesManager::SetEnabledAtFirstRunForTesting(
    PrefService* local_state,
    const base::Feature& feature) {
  ScopedDictPrefUpdate update(local_state, prefs::kEnabledAtFirstRun);
  update->Set(feature.name, true);
}

}  // namespace new_user_features
