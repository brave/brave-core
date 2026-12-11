// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/components/brave_recap/browser/prefs.h"

#include "brave/components/brave_recap/common/pref_names.h"
#include "components/prefs/pref_registry_simple.h"

namespace brave_recap::prefs {

void RegisterProfilePrefs(PrefRegistrySimple* registry) {
  registry->RegisterBooleanPref(kNTPBannerDismissed, false);
}

}  // namespace brave_recap::prefs
