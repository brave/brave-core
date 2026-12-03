/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_wallet/browser/wallet_permission_store.h"

#include <array>

#include "base/check.h"
#include "base/strings/string_util.h"
#include "brave/components/brave_wallet/browser/permission_utils.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/content_settings/core/common/content_settings.h"
#include "components/content_settings/core/common/content_settings_pattern.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace brave_wallet {

namespace {

constexpr auto kWalletPermissionTypes = std::to_array({
    ContentSettingsType::BRAVE_ETHEREUM,
    ContentSettingsType::BRAVE_SOLANA,
    ContentSettingsType::BRAVE_CARDANO,
    ContentSettingsType::BRAVE_POLKADOT,
});

bool IsWalletPermissionForAccount(const ContentSettingsPattern& pattern,
                                  ContentSettingsType type,
                                  std::string_view account) {
  if (!pattern.MatchesSingleOrigin()) {
    return false;
  }

  const GURL representative_url = pattern.ToRepresentativeUrl();
  if (!representative_url.is_valid()) {
    return false;
  }

  std::string stored_account;
  return ParseRequestingOriginFromSubRequest(
             type, url::Origin::Create(representative_url), nullptr,
             &stored_account) &&
         base::EqualsCaseInsensitiveASCII(stored_account, account);
}

}  // namespace

base::span<const ContentSettingsType> GetWalletPermissionTypes() {
  return kWalletPermissionTypes;
}

bool AddWalletPermission(HostContentSettingsMap* map,
                         ContentSettingsType type,
                         const url::Origin& origin,
                         std::string_view account) {
  CHECK(map);
  auto sub_origin = GetSubRequestOrigin(type, origin, account);
  if (!sub_origin) {
    return false;
  }

  map->SetContentSettingDefaultScope(sub_origin->GetURL(), sub_origin->GetURL(),
                                     type, CONTENT_SETTING_ALLOW);
  return true;
}

bool HasWalletPermission(HostContentSettingsMap* map,
                         ContentSettingsType type,
                         const url::Origin& origin,
                         std::string_view account) {
  CHECK(map);
  auto sub_origin = GetSubRequestOrigin(type, origin, account);
  if (!sub_origin) {
    return false;
  }

  if (IsWalletPermissionDenied(map, type, origin)) {
    return false;
  }

  return map->GetContentSetting(sub_origin->GetURL(), sub_origin->GetURL(),
                                type) == CONTENT_SETTING_ALLOW;
}

std::vector<std::string> GetAllowedWalletAccounts(
    HostContentSettingsMap* map,
    ContentSettingsType type,
    const url::Origin& origin,
    const std::vector<std::string>& addresses) {
  CHECK(map);
  std::vector<std::string> allowed_accounts;
  if (IsWalletPermissionDenied(map, type, origin)) {
    return allowed_accounts;
  }

  for (const auto& address : addresses) {
    if (HasWalletPermission(map, type, origin, address)) {
      allowed_accounts.push_back(address);
    }
  }
  return allowed_accounts;
}

bool ResetWalletPermission(HostContentSettingsMap* map,
                           ContentSettingsType type,
                           const url::Origin& origin,
                           std::string_view account) {
  CHECK(map);
  auto sub_origin = GetSubRequestOrigin(type, origin, account);
  if (!sub_origin) {
    return false;
  }

  map->SetContentSettingDefaultScope(sub_origin->GetURL(), sub_origin->GetURL(),
                                     type, CONTENT_SETTING_DEFAULT);
  return true;
}

bool IsWalletPermissionDenied(HostContentSettingsMap* map,
                              ContentSettingsType type,
                              const url::Origin& origin) {
  CHECK(map);
  return map->GetContentSetting(origin.GetURL(), origin.GetURL(), type) ==
         CONTENT_SETTING_BLOCK;
}

std::vector<std::string> GetWebSitesWithWalletPermission(
    HostContentSettingsMap* map,
    ContentSettingsType type) {
  CHECK(map);
  std::vector<std::string> result;
  for (const auto& setting : map->GetSettingsForOneType(type)) {
    if (setting.GetContentSetting() != CONTENT_SETTING_ALLOW) {
      continue;
    }
    result.push_back(setting.primary_pattern.ToString());
  }
  return result;
}

bool ResetWebSiteWalletPermission(HostContentSettingsMap* map,
                                  ContentSettingsType type,
                                  const std::string& formed_website) {
  CHECK(map);
  GURL url(formed_website);
  if (!url.is_valid()) {
    return false;
  }

  map->SetContentSettingDefaultScope(url, url, type, CONTENT_SETTING_DEFAULT);
  return true;
}

void ResetWalletPermissionsForAccount(HostContentSettingsMap* map,
                                      ContentSettingsType type,
                                      std::string_view account) {
  CHECK(map);
  if (account.empty()) {
    return;
  }

  map->ClearSettingsForOneTypeWithPredicate(
      type, [type, account](const ContentSettingPatternSource& setting) {
        return IsWalletPermissionForAccount(setting.primary_pattern, type,
                                            account);
      });
}

void ResetAllWalletPermissions(HostContentSettingsMap* map) {
  CHECK(map);
  for (auto type : kWalletPermissionTypes) {
    map->ClearSettingsForOneType(type);
  }
}

}  // namespace brave_wallet
