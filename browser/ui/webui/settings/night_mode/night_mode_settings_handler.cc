// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/ui/webui/settings/night_mode/night_mode_settings_handler.h"

#include <optional>
#include <utility>

#include "brave/browser/night_mode/night_mode_utils.h"
#include "components/content_settings/core/browser/content_settings_type_set.h"
#include "components/content_settings/core/common/content_settings_types.h"
#include "url/gurl.h"

namespace night_mode {

NightModeSettingsHandler::NightModeSettingsHandler(HostContentSettingsMap& map)
    : map_(map) {
  observation_.Observe(&map);
}

NightModeSettingsHandler::~NightModeSettingsHandler() = default;

void NightModeSettingsHandler::BindUI(
    mojo::PendingRemote<mojom::NightModeSettingsUI> ui) {
  ui_.reset();
  ui_.Bind(std::move(ui));
}

void NightModeSettingsHandler::GetExcludedSites(
    GetExcludedSitesCallback callback) {
  std::move(callback).Run(GetExcludedHosts(*map_));
}

void NightModeSettingsHandler::ValidateSite(const std::string& input,
                                            ValidateSiteCallback callback) {
  std::optional<GURL> url = ParseSiteInput(input);
  std::move(callback).Run(url ? std::make_optional(std::string(url->host()))
                              : std::nullopt);
}

void NightModeSettingsHandler::AddExcludedSite(const std::string& input) {
  if (std::optional<GURL> url = ParseSiteInput(input)) {
    SetExcludedForURL(*map_, *url, true);
  }
}

void NightModeSettingsHandler::RemoveExcludedSite(const std::string& host) {
  if (std::optional<GURL> url = ParseSiteInput(host)) {
    SetExcludedForURL(*map_, *url, false);
  }
}

void NightModeSettingsHandler::OnContentSettingChanged(
    const ContentSettingsPattern& primary_pattern,
    const ContentSettingsPattern& secondary_pattern,
    ContentSettingsTypeSet content_type_set) {
  if (ui_ &&
      content_type_set.Contains(ContentSettingsType::AUTO_DARK_WEB_CONTENT)) {
    ui_->OnExcludedSitesChanged(GetExcludedHosts(*map_));
  }
}

}  // namespace night_mode
