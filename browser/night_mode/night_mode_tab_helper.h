// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_BROWSER_NIGHT_MODE_NIGHT_MODE_TAB_HELPER_H_
#define BRAVE_BROWSER_NIGHT_MODE_NIGHT_MODE_TAB_HELPER_H_

#include "base/scoped_observation.h"
#include "chrome/browser/themes/theme_service.h"
#include "chrome/browser/themes/theme_service_observer.h"
#include "chrome/browser/ui/tabs/contents_observing_tab_feature.h"
#include "components/content_settings/core/browser/content_settings_observer.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "ui/native_theme/native_theme.h"
#include "ui/native_theme/native_theme_observer.h"

namespace tabs {
class TabInterface;
}  // namespace tabs

namespace night_mode {

// Recomputes the tab's WebPreferences when a Night Mode exclusion that matches
// its page changes, or when the browser switches between a light and a dark
// theme, so the page is darkened or restored without a reload. Upstream only
// does the latter when the page's own color scheme changes, which doesn't
// happen in private windows since their pages follow the OS theme.
// Owned by BraveTabFeatures.
class NightModeTabHelper : public tabs::ContentsObservingTabFeature,
                           public content_settings::Observer,
                           public ThemeServiceObserver,
                           public ui::NativeThemeObserver {
 public:
  explicit NightModeTabHelper(tabs::TabInterface& tab);
  NightModeTabHelper(const NightModeTabHelper&) = delete;
  NightModeTabHelper& operator=(const NightModeTabHelper&) = delete;
  ~NightModeTabHelper() override;

 private:
  // content_settings::Observer:
  void OnContentSettingChanged(
      const ContentSettingsPattern& primary_pattern,
      const ContentSettingsPattern& secondary_pattern,
      ContentSettingsTypeSet content_type_set) override;

  // ThemeServiceObserver:
  void OnThemeChanged() override;

  // ui::NativeThemeObserver:
  void OnNativeThemeUpdated(ui::NativeTheme* observed_theme) override;

  void OnBrowserThemeMaybeChanged();

  bool browser_uses_dark_theme_ = false;
  base::ScopedObservation<HostContentSettingsMap, content_settings::Observer>
      content_settings_observation_{this};
  base::ScopedObservation<ThemeService, ThemeServiceObserver>
      theme_service_observation_{this};
  base::ScopedObservation<ui::NativeTheme, ui::NativeThemeObserver>
      native_theme_observation_{this};
};

}  // namespace night_mode

#endif  // BRAVE_BROWSER_NIGHT_MODE_NIGHT_MODE_TAB_HELPER_H_
