// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#ifndef BRAVE_BROWSER_UI_WEBUI_SETTINGS_NIGHT_MODE_NIGHT_MODE_SETTINGS_HANDLER_H_
#define BRAVE_BROWSER_UI_WEBUI_SETTINGS_NIGHT_MODE_NIGHT_MODE_SETTINGS_HANDLER_H_

#include <string>

#include "base/memory/raw_ref.h"
#include "base/scoped_observation.h"
#include "brave/browser/ui/webui/settings/night_mode/night_mode_settings.mojom.h"
#include "components/content_settings/core/browser/content_settings_observer.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/remote.h"

namespace night_mode {

// Backs the Settings page that lists the sites excluded from Night Mode.
class NightModeSettingsHandler : public mojom::NightModeSettingsHandler,
                                 public content_settings::Observer {
 public:
  explicit NightModeSettingsHandler(HostContentSettingsMap& map);
  NightModeSettingsHandler(const NightModeSettingsHandler&) = delete;
  NightModeSettingsHandler& operator=(const NightModeSettingsHandler&) = delete;
  ~NightModeSettingsHandler() override;

  // mojom::NightModeSettingsHandler:
  void BindUI(mojo::PendingRemote<mojom::NightModeSettingsUI> ui) override;
  void GetExcludedSites(GetExcludedSitesCallback callback) override;
  void ValidateSite(const std::string& input,
                    ValidateSiteCallback callback) override;
  void AddExcludedSite(const std::string& input) override;
  void RemoveExcludedSite(const std::string& host) override;

 private:
  // content_settings::Observer:
  void OnContentSettingChanged(
      const ContentSettingsPattern& primary_pattern,
      const ContentSettingsPattern& secondary_pattern,
      ContentSettingsTypeSet content_type_set) override;

  const raw_ref<HostContentSettingsMap> map_;
  mojo::Remote<mojom::NightModeSettingsUI> ui_;
  base::ScopedObservation<HostContentSettingsMap, content_settings::Observer>
      observation_{this};
};

}  // namespace night_mode

#endif  // BRAVE_BROWSER_UI_WEBUI_SETTINGS_NIGHT_MODE_NIGHT_MODE_SETTINGS_HANDLER_H_
