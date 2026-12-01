/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/little_brave/little_brave_utils.h"

#include "base/feature_list.h"
#include "brave/browser/ui/little_brave/little_brave_features.h"
#include "brave/browser/ui/little_brave/little_brave_prefs.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "components/prefs/pref_service.h"
#include "url/gurl.h"

namespace little_brave {

bool IsLittleBraveEnabled() {
  return base::FeatureList::IsEnabled(features::kLittleBrave);
}

bool IsLittleBrowser(const BrowserWindowInterface* browser) {
  return browser &&
         browser->GetType() == BrowserWindowInterface::Type::TYPE_LITTLE;
}

bool ShouldOpenExternalLinksInLittleBrave(const PrefService* local_state) {
  return IsLittleBraveEnabled() && local_state &&
         local_state->GetBoolean(prefs::kOpenExternalLinks);
}

bool IsHotkeyEnabled(const PrefService* local_state) {
  return IsLittleBraveEnabled() && local_state &&
         local_state->GetBoolean(prefs::kHotkeyEnabled);
}

bool CanOpenLittleBrowserForProfile(Profile* profile) {
  return profile && profile->IsRegularProfile();
}

bool IsUrlSupportedForExternalLink(const GURL& url) {
  return url.is_valid() && url.SchemeIsHTTPOrHTTPS();
}

}  // namespace little_brave
