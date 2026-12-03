// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/night_mode/night_mode_tab_helper.h"

#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "components/content_settings/core/browser/content_settings_type_set.h"
#include "components/content_settings/core/common/content_settings_pattern.h"
#include "components/content_settings/core/common/content_settings_types.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"

namespace night_mode {

NightModeTabHelper::NightModeTabHelper(tabs::TabInterface& tab)
    : tabs::ContentsObservingTabFeature(tab) {
  if (auto* map = HostContentSettingsMapFactory::GetForProfile(
          tab.GetContents()->GetBrowserContext())) {
    observation_.Observe(map);
  }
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

}  // namespace night_mode
