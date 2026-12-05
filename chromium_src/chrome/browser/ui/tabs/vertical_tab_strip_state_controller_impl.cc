/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "chrome/browser/ui/tabs/vertical_tab_strip_state_controller_impl.h"

#include "base/feature_list.h"
#include "brave/browser/ui/tabs/brave_tab_prefs.h"
#include "chrome/browser/ui/tabs/features.h"
#include "chrome/common/pref_names.h"
#include "components/prefs/pref_service.h"

class BrowserWindowInterface;

// Defined in //brave/browser/ui/views/tabs/vertical_tab_utils.cc.
namespace tabs::utils {
bool BraveIsVerticalTabFloatingModeForced(BrowserWindowInterface* browser);
}  // namespace tabs::utils

#include <chrome/browser/ui/tabs/vertical_tab_strip_state_controller_impl.cc>

namespace tabs {

bool VerticalTabStripStateControllerImpl::ShouldHideCompletelyWhenCollapsed()
    const {
  // In focus mode and browser fullscreen, the strip floats: it's hidden and
  // revealed on hover.
  if (tabs::utils::BraveIsVerticalTabFloatingModeForced(
          &browser_window_.get())) {
    return true;
  }
  return base::FeatureList::IsEnabled(tabs::kBraveVerticalTabHideCompletely) &&
         pref_service_->FindPreference(
             brave_tabs::kVerticalTabsHideCompletelyWhenCollapsed) &&
         pref_service_->GetBoolean(
             brave_tabs::kVerticalTabsHideCompletelyWhenCollapsed);
}

bool VerticalTabStripStateControllerImpl::IsVerticalTabOnRight() const {
  return pref_service_->FindPreference(brave_tabs::kVerticalTabsOnRight) &&
         pref_service_->GetBoolean(brave_tabs::kVerticalTabsOnRight);
}

void VerticalTabStripStateControllerImpl::OnCollapsedStatePrefChanged() {
  // By default, the collapsed state is shared across windows. Each window
  // follows the most recent change unless the state is kept per window.
  if (!delegate_ ||
      tabs::utils::BraveIsVerticalTabFloatingModeForced(
          &browser_window_.get()) ||
      (pref_service_->FindPreference(
           brave_tabs::kVerticalTabsExpandedStatePerWindow) &&
       pref_service_->GetBoolean(
           brave_tabs::kVerticalTabsExpandedStatePerWindow))) {
    return;
  }

  const bool collapsed =
      pref_service_->GetBoolean(prefs::kVerticalTabsCollapsedState);
  if (collapsed == state_.collapsed || delegate_->IsCollapsing()) {
    return;
  }
  RequestCollapse(collapsed);
}

bool VerticalTabStripStateControllerImpl::IsToggleButtonHidden() const {
  return pref_service_->FindPreference(
             brave_tabs::kVerticalTabsShowToggleButton) &&
         !pref_service_->GetBoolean(brave_tabs::kVerticalTabsShowToggleButton);
}

}  // namespace tabs
