/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_BRAVE_ADS_TABS_TAB_LOOKUP_H_
#define BRAVE_BROWSER_BRAVE_ADS_TABS_TAB_LOOKUP_H_

#include <cstdint>

class Profile;

namespace tabs {
class TabInterface;
}  // namespace tabs

namespace brave_ads {

// Returns the tab identified by `tab_id` among `profile`'s open tabs, or
// `nullptr` if no such tab is currently open. Scoped to `profile` so a
// WebUI serving one profile can never reach into another profile's tabs.
tabs::TabInterface* FindTabById(Profile& profile, int32_t tab_id);

}  // namespace brave_ads

#endif  // BRAVE_BROWSER_BRAVE_ADS_TABS_TAB_LOOKUP_H_
