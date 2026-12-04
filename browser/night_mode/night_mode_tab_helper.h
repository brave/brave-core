// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_BROWSER_NIGHT_MODE_NIGHT_MODE_TAB_HELPER_H_
#define BRAVE_BROWSER_NIGHT_MODE_NIGHT_MODE_TAB_HELPER_H_

#include "base/scoped_observation.h"
#include "chrome/browser/ui/tabs/contents_observing_tab_feature.h"
#include "components/content_settings/core/browser/content_settings_observer.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"

namespace tabs {
class TabInterface;
}  // namespace tabs

namespace night_mode {

// Recomputes the tab's WebPreferences when a Night Mode exclusion that matches
// its page changes, so the page is darkened or restored without a reload.
// Owned by BraveTabFeatures.
class NightModeTabHelper : public tabs::ContentsObservingTabFeature,
                           public content_settings::Observer {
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

  base::ScopedObservation<HostContentSettingsMap, content_settings::Observer>
      observation_{this};
};

}  // namespace night_mode

#endif  // BRAVE_BROWSER_NIGHT_MODE_NIGHT_MODE_TAB_HELPER_H_
