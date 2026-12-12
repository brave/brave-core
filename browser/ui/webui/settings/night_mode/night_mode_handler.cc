// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/ui/webui/settings/night_mode/night_mode_handler.h"

#include <optional>
#include <string_view>

#include "base/check_deref.h"
#include "base/check_op.h"
#include "base/functional/bind.h"
#include "brave/browser/night_mode/night_mode_utils.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "components/content_settings/core/browser/content_settings_type_set.h"
#include "components/content_settings/core/common/content_settings_types.h"
#include "content/public/browser/web_ui.h"
#include "url/gurl.h"

namespace settings {

NightModeHandler::NightModeHandler() = default;

NightModeHandler::~NightModeHandler() = default;

void NightModeHandler::RegisterMessages() {
  web_ui()->RegisterMessageCallback(
      "getNightModeExcludedSites",
      base::BindRepeating(&NightModeHandler::HandleGetExcludedSites,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "validateNightModeExcludedSite",
      base::BindRepeating(&NightModeHandler::HandleValidateSite,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "addNightModeExcludedSite",
      base::BindRepeating(&NightModeHandler::HandleAddExcludedSite,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "removeNightModeExcludedSite",
      base::BindRepeating(&NightModeHandler::HandleRemoveExcludedSite,
                          base::Unretained(this)));
}

void NightModeHandler::OnJavascriptAllowed() {
  observation_.Observe(&map());
}

void NightModeHandler::OnJavascriptDisallowed() {
  observation_.Reset();
}

void NightModeHandler::OnContentSettingChanged(
    const ContentSettingsPattern& primary_pattern,
    const ContentSettingsPattern& secondary_pattern,
    ContentSettingsTypeSet content_type_set) {
  if (content_type_set.Contains(ContentSettingsType::AUTO_DARK_WEB_CONTENT)) {
    FireWebUIListener("night-mode-excluded-sites-changed", GetExcludedSites());
  }
}

HostContentSettingsMap& NightModeHandler::map() {
  return CHECK_DEREF(HostContentSettingsMapFactory::GetForProfile(
      Profile::FromWebUI(web_ui())));
}

void NightModeHandler::HandleGetExcludedSites(const base::ListValue& args) {
  CHECK_EQ(args.size(), 1U);
  AllowJavascript();
  ResolveJavascriptCallback(args[0], GetExcludedSites());
}

void NightModeHandler::HandleValidateSite(const base::ListValue& args) {
  CHECK_EQ(args.size(), 2U);
  AllowJavascript();
  std::optional<std::string_view> input = args[1].GetIfStr();
  std::optional<GURL> url =
      input ? night_mode::ParseSiteInput(*input) : std::nullopt;
  ResolveJavascriptCallback(args[0],
                            url ? base::Value(url->host()) : base::Value());
}

void NightModeHandler::HandleAddExcludedSite(const base::ListValue& args) {
  CHECK_EQ(args.size(), 1U);
  std::optional<std::string_view> input = args[0].GetIfStr();
  if (!input) {
    return;
  }
  if (std::optional<GURL> url = night_mode::ParseSiteInput(*input)) {
    night_mode::SetExcludedForURL(map(), *url, true);
  }
}

void NightModeHandler::HandleRemoveExcludedSite(const base::ListValue& args) {
  CHECK_EQ(args.size(), 1U);
  std::optional<std::string_view> host = args[0].GetIfStr();
  if (!host) {
    return;
  }
  if (std::optional<GURL> url = night_mode::ParseSiteInput(*host)) {
    night_mode::SetExcludedForURL(map(), *url, false);
  }
}

base::ListValue NightModeHandler::GetExcludedSites() {
  base::ListValue sites;
  for (auto& host : night_mode::GetExcludedHosts(map())) {
    sites.Append(std::move(host));
  }
  return sites;
}

}  // namespace settings
