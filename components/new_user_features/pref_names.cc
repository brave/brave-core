/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/new_user_features/pref_names.h"

#include <string_view>

#include "base/feature_list.h"
#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"

namespace new_user_features::prefs {

void RegisterLocalStatePrefs(PrefRegistrySimple* registry) {
  registry->RegisterDictionaryPref(kEnabledAtFirstRun);
}

void MigrateDayZeroPref(PrefService* local_state,
                        std::string_view day_zero_pref_name,
                        const base::Feature& feature) {
  if (local_state->GetBoolean(day_zero_pref_name)) {
    ScopedDictPrefUpdate update(local_state, kEnabledAtFirstRun);
    update->Set(feature.name, true);
  }
  local_state->ClearPref(day_zero_pref_name);
}

}  // namespace new_user_features::prefs
