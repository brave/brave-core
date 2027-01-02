/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "components/prefs/pref_registry_simple.h"
#include "components/prefs/pref_service.h"

namespace brave {
void RegisterLocalStatePrefs(PrefRegistrySimple* registry);
void MigrateObsoleteLocalStatePrefs(PrefService* prefs);
}  // namespace brave

#include <ios/chrome/browser/shared/model/prefs/local_state_prefs.mm>
