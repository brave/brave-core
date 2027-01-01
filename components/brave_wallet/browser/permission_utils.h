/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_PERMISSION_UTILS_H_
#define BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_PERMISSION_UTILS_H_

#include <optional>
#include <queue>
#include <string>
#include <string_view>

#include "brave/components/brave_wallet/common/brave_wallet.mojom-forward.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/brave_wallet/common/mojom/brave_wallet_common.mojom-forward.h"
#include "components/content_settings/core/common/content_settings_types.h"

static_assert(BUILDFLAG(ENABLE_BRAVE_WALLET));

namespace url {
class Origin;
}

namespace brave_wallet {

/**
 * Parse the overwritten requesting origins from wallet permission
 * sub-requests, validate its format and extract original requesting_origin
 * and account address of one sub-request.
 * Ex: Given input origin as https://origin0x123..., it will return
 * https://origin as the original requesting_origin and 0x123... as the account
 * address.
 */
bool ParseRequestingOriginFromSubRequest(ContentSettingsType type,
                                         const url::Origin& origin,
                                         url::Origin* requesting_origin,
                                         std::string* account);

/**
 * Given old_origin, adding the permission identifier of `account_id` to its
 * host part and return as new_origin. For coins other than ETH there would be
 * a separator like https://origin__BrG4...
 */
std::optional<url::Origin> GetSubRequestOrigin(
    const url::Origin& old_origin,
    const mojom::AccountIdPtr& account_id);

std::optional<ContentSettingsType> CoinTypeToContentSettingsType(
    mojom::CoinType coin_type);

// Inverse of `CoinTypeToContentSettingsType`. Returns nullopt for types that
// are not Brave Wallet permissions.
std::optional<mojom::CoinType> ContentSettingsTypeToCoinType(
    ContentSettingsType type);

}  // namespace brave_wallet

#endif  // BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_PERMISSION_UTILS_H_
