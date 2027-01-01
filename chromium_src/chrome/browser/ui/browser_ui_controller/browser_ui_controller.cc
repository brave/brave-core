/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/sidebar/buildflags/buildflags.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "content/public/browser/invalidate_type.h"

#if BUILDFLAG(ENABLE_SIDEBAR) && defined(TOOLKIT_VIEWS)

namespace sidebar {
void UpdateSidebarItemsState(BrowserWindowInterface* browser);
}  // namespace sidebar

#endif  // BUILDFLAG(ENABLE_SIDEBAR) && defined(TOOLKIT_VIEWS)

namespace {

// We need to update sidebar UI only when the active tab's URL changes.
void MaybeUpdateSidebarForUrlChange(BrowserWindowInterface& browser,
                                    TabStripModel& tab_strip_model,
                                    content::WebContents* source,
                                    unsigned changed_flags) {
#if BUILDFLAG(ENABLE_SIDEBAR) && defined(TOOLKIT_VIEWS)
  if (!(changed_flags & content::INVALIDATE_TYPE_URL) ||
      source != tab_strip_model.GetActiveWebContents()) {
    return;
  }

  sidebar::UpdateSidebarItemsState(&browser);
#endif  // BUILDFLAG(ENABLE_SIDEBAR) && defined(TOOLKIT_VIEWS)
}

}  // namespace

#include <chrome/browser/ui/browser_ui_controller/browser_ui_controller.cc>
