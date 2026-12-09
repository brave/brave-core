// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/night_mode/night_mode_tab_helper.h"

#include "brave/browser/night_mode/night_mode_utils.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/themes/theme_service_factory.h"
#include "components/content_settings/core/browser/content_settings_type_set.h"
#include "components/content_settings/core/common/content_settings_pattern.h"
#include "components/content_settings/core/common/content_settings_types.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"

namespace night_mode {

NightModeTabHelper::NightModeTabHelper(tabs::TabInterface& tab)
    : tabs::ContentsObservingTabFeature(tab) {
  Profile* profile =
      Profile::FromBrowserContext(tab.GetContents()->GetBrowserContext());
  if (auto* map = HostContentSettingsMapFactory::GetForProfile(profile)) {
    content_settings_observation_.Observe(map);
  }
  if (auto* theme_service = ThemeServiceFactory::GetForProfile(profile)) {
    theme_service_observation_.Observe(theme_service);
  }
  // The Device theme follows the OS theme.
  native_theme_observation_.Observe(ui::NativeTheme::GetInstanceForNativeUi());
  browser_uses_dark_theme_ = BrowserUsesDarkTheme(*profile);
}

NightModeTabHelper::~NightModeTabHelper() = default;

void NightModeTabHelper::OnContentSettingChanged(
    const ContentSettingsPattern& primary_pattern,
    const ContentSettingsPattern& secondary_pattern,
    ContentSettingsTypeSet content_type_set) {
  if (!web_contents() ||
      !content_type_set.Contains(ContentSettingsType::AUTO_DARK_WEB_CONTENT) ||
      !primary_pattern.Matches(web_contents()->GetLastCommittedURL())) {
    return;
  }
  web_contents()->OnWebPreferencesChanged();
}

void NightModeTabHelper::OnThemeChanged() {
  OnBrowserThemeMaybeChanged();
}

void NightModeTabHelper::OnNativeThemeUpdated(ui::NativeTheme* observed_theme) {
  OnBrowserThemeMaybeChanged();
}

void NightModeTabHelper::OnBrowserThemeMaybeChanged() {
  if (!web_contents()) {
    return;
  }
  Profile* profile =
      Profile::FromBrowserContext(web_contents()->GetBrowserContext());
  const bool browser_uses_dark_theme = BrowserUsesDarkTheme(*profile);
  if (browser_uses_dark_theme_ == browser_uses_dark_theme) {
    return;
  }
  browser_uses_dark_theme_ = browser_uses_dark_theme;
  if (IsEnabled(*profile->GetPrefs())) {
    web_contents()->OnWebPreferencesChanged();
  }
}

}  // namespace night_mode
