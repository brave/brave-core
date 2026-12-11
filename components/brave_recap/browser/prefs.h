// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_COMPONENTS_BRAVE_RECAP_BROWSER_PREFS_H_
#define BRAVE_COMPONENTS_BRAVE_RECAP_BROWSER_PREFS_H_

class PrefRegistrySimple;

namespace brave_recap::prefs {

void RegisterProfilePrefs(PrefRegistrySimple* registry);

}  // namespace brave_recap::prefs

#endif  // BRAVE_COMPONENTS_BRAVE_RECAP_BROWSER_PREFS_H_
