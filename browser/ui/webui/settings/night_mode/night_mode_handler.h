// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_BROWSER_UI_WEBUI_SETTINGS_NIGHT_MODE_NIGHT_MODE_HANDLER_H_
#define BRAVE_BROWSER_UI_WEBUI_SETTINGS_NIGHT_MODE_NIGHT_MODE_HANDLER_H_

#include "base/memory/raw_ptr.h"
#include "base/scoped_observation.h"
#include "base/values.h"
#include "chrome/browser/ui/webui/settings/settings_page_ui_handler.h"
#include "components/content_settings/core/browser/content_settings_observer.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"

namespace settings {

// Backs the Settings page that lists the sites excluded from Night Mode.
class NightModeHandler : public SettingsPageUIHandler,
                         public content_settings::Observer {
 public:
  NightModeHandler();
  NightModeHandler(const NightModeHandler&) = delete;
  NightModeHandler& operator=(const NightModeHandler&) = delete;
  ~NightModeHandler() override;

 private:
  // SettingsPageUIHandler:
  void RegisterMessages() override;
  void OnJavascriptAllowed() override;
  void OnJavascriptDisallowed() override;

  // content_settings::Observer:
  void OnContentSettingChanged(
      const ContentSettingsPattern& primary_pattern,
      const ContentSettingsPattern& secondary_pattern,
      ContentSettingsTypeSet content_type_set) override;

  HostContentSettingsMap& map();

  // Resolves with the sorted list of excluded hosts.
  void HandleGetExcludedSites(const base::ListValue& args);
  // Resolves with the host that `args[1]` would exclude, or null if it can't be
  // excluded.
  void HandleValidateSite(const base::ListValue& args);
  // Excludes the host of `args[0]`.
  void HandleAddExcludedSite(const base::ListValue& args);
  // Removes the exclusion for the host `args[0]`.
  void HandleRemoveExcludedSite(const base::ListValue& args);

  base::ListValue GetExcludedSites();

  base::ScopedObservation<HostContentSettingsMap, content_settings::Observer>
      observation_{this};
};

}  // namespace settings

#endif  // BRAVE_BROWSER_UI_WEBUI_SETTINGS_NIGHT_MODE_NIGHT_MODE_HANDLER_H_
