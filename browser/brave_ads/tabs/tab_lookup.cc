/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/brave_ads/tabs/tab_lookup.h"

#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "components/sessions/content/session_tab_helper.h"
#include "components/tabs/public/tab_interface.h"

namespace brave_ads {

tabs::TabInterface* FindTabById(Profile& profile, int32_t tab_id) {
  tabs::TabInterface* found_tab = nullptr;

  GlobalBrowserCollection::GetInstance()->ForEach(
      [&profile, tab_id, &found_tab](BrowserWindowInterface* browser) {
        if (browser->GetProfile() != &profile) {
          return true;
        }

        for (tabs::TabInterface* const tab : browser->GetAllTabInterfaces()) {
          if (sessions::SessionTabHelper::IdForTab(tab->GetContents()).id() ==
              tab_id) {
            found_tab = tab;
            return false;
          }
        }

        return true;
      });

  return found_tab;
}

}  // namespace brave_ads
