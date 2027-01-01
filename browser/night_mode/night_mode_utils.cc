// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/night_mode/night_mode_utils.h"

#include "brave/components/content_settings/core/common/content_settings_util.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/themes/theme_service.h"
#include "chrome/browser/themes/theme_service_factory.h"
#include "chrome/common/pref_names.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/content_settings/core/common/content_settings.h"
#include "components/content_settings/core/common/content_settings_pattern.h"
#include "components/content_settings/core/common/content_settings_types.h"
#include "components/prefs/pref_service.h"
#include "url/gurl.h"

namespace night_mode {

namespace {

constexpr ContentSettingsType kContentSettingsType =
    ContentSettingsType::AUTO_DARK_WEB_CONTENT;

}  // namespace

bool IsEnabled(const PrefService& prefs) {
  return prefs.GetBoolean(prefs::kWebKitForceDarkModeEnabled);
}

bool IsSupportedForProfile(const Profile& profile) {
  return !profile.IsTor();
}

bool BrowserUsesDarkTheme(Profile& profile) {
  // Private and Tor windows always use a dark theme, whatever the theme of
  // regular windows.
  if (profile.IsIncognitoProfile()) {
    return true;
  }
  const ThemeService* theme_service =
      ThemeServiceFactory::GetForProfile(&profile);
  return theme_service && theme_service->BrowserUsesDarkColors();
}

bool CanExcludeURL(const GURL& url) {
  return url.is_valid() && url.SchemeIsHTTPOrHTTPS() && !url.host().empty() &&
         content_settings::CreateHostPattern(url).IsValid();
}

bool IsExcludedForURL(const HostContentSettingsMap& map, const GURL& url) {
  return CanExcludeURL(url) &&
         map.GetContentSetting(url, GURL(), kContentSettingsType) ==
             CONTENT_SETTING_BLOCK;
}

void SetExcludedForURL(HostContentSettingsMap& map,
                       const GURL& url,
                       bool excluded) {
  if (!CanExcludeURL(url)) {
    return;
  }
  // Removing the rule, rather than setting ALLOW, keeps the exclusion list
  // free of entries that match the default.
  const ContentSettingsPattern pattern =
      content_settings::CreateHostPattern(url);
  map.SetContentSettingCustomScope(
      pattern, ContentSettingsPattern::Wildcard(), kContentSettingsType,
      excluded ? CONTENT_SETTING_BLOCK : CONTENT_SETTING_DEFAULT);
  if (!excluded && IsExcludedForURL(map, url)) {
    // The exclusion is inherited, e.g. by a private window from its regular
    // profile, so it's overridden instead.
    map.SetContentSettingCustomScope(
        pattern, ContentSettingsPattern::Wildcard(), kContentSettingsType,
        CONTENT_SETTING_ALLOW);
  }
}

bool IsActiveForURL(const PrefService& prefs,
                    const HostContentSettingsMap& map,
                    const GURL& url) {
  return IsEnabled(prefs) && !IsExcludedForURL(map, url);
}

bool ShouldDarkenPage(Profile& profile, const GURL& url, bool is_webui) {
  if (!IsSupportedForProfile(profile) || is_webui ||
      !BrowserUsesDarkTheme(profile)) {
    return false;
  }
  const HostContentSettingsMap* map =
      HostContentSettingsMapFactory::GetForProfile(&profile);
  return map && IsActiveForURL(*profile.GetPrefs(), *map, url);
}

}  // namespace night_mode
