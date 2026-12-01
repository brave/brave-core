/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/little_brave/little_brave_utils.h"

#include <optional>
#include <string>

#include "base/feature_list.h"
#include "brave/browser/ui/little_brave/little_brave_features.h"
#include "brave/browser/ui/little_brave/little_brave_prefs.h"
#include "brave/grit/brave_generated_resources.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/l10n/l10n_util.h"
#include "url/gurl.h"

namespace little_brave {

bool IsLittleBraveEnabled() {
  return base::FeatureList::IsEnabled(features::kLittleBrave);
}

bool IsLittleBrowser(const BrowserWindowInterface* browser) {
  return browser &&
         browser->GetType() == BrowserWindowInterface::Type::TYPE_LITTLE;
}

bool IsLittleBraveTurnedOn(const PrefService* local_state) {
  return IsLittleBraveEnabled() && local_state &&
         local_state->GetBoolean(prefs::kEnabled);
}

bool ShouldOpenExternalLinksInLittleBrave(const PrefService* local_state) {
  return IsLittleBraveTurnedOn(local_state) &&
         local_state->GetBoolean(prefs::kOpenExternalLinks);
}

bool IsHotkeyEnabled(const PrefService* local_state) {
  return IsLittleBraveTurnedOn(local_state) &&
         local_state->GetBoolean(prefs::kHotkeyEnabled);
}

bool CanOpenLittleBrowserForProfile(Profile* profile) {
  return profile && profile->IsRegularProfile();
}

bool IsUrlSupportedForExternalLink(const GURL& url) {
  return url.is_valid() && url.SchemeIsHTTPOrHTTPS();
}

}  // namespace little_brave

// Declared in chrome/browser/ui/window_metadata/window_metadata_controller.cc
// (see window_metadata_controller.cc.yaml). Returns "Little Brave" as the
// title of a Little Brave window that has no page yet, such as one opened by
// the global hotkey, instead of the blank page's URL.
std::optional<std::u16string> BraveGetLittleBraveWindowTitle(
    const BrowserWindowInterface* browser,
    const std::string& user_title,
    content::WebContents* contents) {
  if (!little_brave::IsLittleBrowser(browser) || !user_title.empty()) {
    return std::nullopt;
  }
  if (contents) {
    const GURL& url = contents->GetVisibleURL();
    if (!url.is_empty() && !url.IsAboutBlank()) {
      return std::nullopt;
    }
  }
  return l10n_util::GetStringUTF16(IDS_LITTLE_BRAVE_WINDOW_TITLE);
}
