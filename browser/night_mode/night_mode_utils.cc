// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/night_mode/night_mode_utils.h"

#include <algorithm>

#include "base/strings/strcat.h"
#include "base/strings/string_util.h"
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
#include "components/url_formatter/url_fixer.h"
#include "url/gurl.h"
#include "url/url_constants.h"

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

void ToggleForURL(PrefService& prefs,
                  HostContentSettingsMap& map,
                  const GURL& url) {
  if (!IsEnabled(prefs)) {
    prefs.SetBoolean(prefs::kWebKitForceDarkModeEnabled, true);
    SetExcludedForURL(map, url, false);
    return;
  }
  SetExcludedForURL(map, url, !IsExcludedForURL(map, url));
}

std::vector<std::string> GetExcludedHosts(const HostContentSettingsMap& map) {
  std::vector<std::string> hosts;
  for (const auto& entry : map.GetSettingsForOneType(kContentSettingsType)) {
    if (entry.GetContentSetting() != CONTENT_SETTING_BLOCK ||
        entry.secondary_pattern != ContentSettingsPattern::Wildcard()) {
      continue;
    }
    // Only list the host rules created by SetExcludedForURL().
    const std::string& host = entry.primary_pattern.GetHost();
    if (host.empty() || entry.primary_pattern.HasDomainWildcard()) {
      continue;
    }
    const GURL url(
        base::StrCat({url::kHttpsScheme, url::kStandardSchemeSeparator, host}));
    if (!CanExcludeURL(url) ||
        entry.primary_pattern != content_settings::CreateHostPattern(url)) {
      continue;
    }
    // The entries include rules inherited from the regular profile, which a
    // private profile may override, so check the effective setting.
    if (!IsExcludedForURL(map, url)) {
      continue;
    }
    hosts.push_back(host);
  }
  std::ranges::sort(hosts);
  // A host excluded in both a private profile and its regular profile is
  // listed twice.
  const auto duplicates = std::ranges::unique(hosts);
  hosts.erase(duplicates.begin(), duplicates.end());
  return hosts;
}

std::optional<GURL> ParseSiteInput(std::string_view input) {
  const std::string_view trimmed =
      base::TrimWhitespaceASCII(input, base::TRIM_ALL);
  if (trimmed.empty()) {
    return std::nullopt;
  }
  GURL url = url_formatter::FixupURL(std::string(trimmed), std::string());
  if (!CanExcludeURL(url)) {
    return std::nullopt;
  }
  return url;
}

}  // namespace night_mode
