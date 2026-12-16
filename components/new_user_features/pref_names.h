/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_NEW_USER_FEATURES_PREF_NAMES_H_
#define BRAVE_COMPONENTS_NEW_USER_FEATURES_PREF_NAMES_H_

#include <string_view>

class PrefRegistrySimple;
class PrefService;

namespace base {
struct Feature;
}  // namespace base

namespace new_user_features::prefs {

// Dictionary of feature names to `true` for features that were enabled for
// the user at first run.
inline constexpr char kEnabledAtFirstRun[] =
    "brave.new_user_features.enabled_at_first_run";

void RegisterLocalStatePrefs(PrefRegistrySimple* registry);

// Migrates a boolean "day zero" pref into `kEnabledAtFirstRun` for `feature`,
// then clears the day zero pref. The day zero pref must be registered.
void MigrateDayZeroPref(PrefService* local_state,
                        std::string_view day_zero_pref_name,
                        const base::Feature& feature);

}  // namespace new_user_features::prefs

#endif  // BRAVE_COMPONENTS_NEW_USER_FEATURES_PREF_NAMES_H_
