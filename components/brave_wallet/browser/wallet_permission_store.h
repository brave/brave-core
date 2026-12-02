/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_WALLET_PERMISSION_STORE_H_
#define BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_WALLET_PERMISSION_STORE_H_

#include <string>
#include <string_view>
#include <vector>

#include "base/containers/span.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "components/content_settings/core/common/content_settings_types.h"

static_assert(BUILDFLAG(ENABLE_BRAVE_WALLET));

class HostContentSettingsMap;

namespace url {
class Origin;
}

namespace brave_wallet {

// Storage layer for dApp permissions. Grants are stored as single-origin
// content setting rules whose host encodes the account address (see
// GetSubRequestOrigin in permission_utils.h). Depends only on
// HostContentSettingsMap, so it is usable on every platform including iOS.
//
// This layer sees only content settings. On platforms with a
// PermissionControllerDelegate, a grant can also be suppressed by prompt
// embargo (PermissionDecisionAutoBlocker), which these functions do not
// consult. That is why desktop and Android keep using the delegate for the
// read paths and only adopt the functions below where content settings are
// already the whole story; iOS has no delegate, so for iOS these functions are
// the complete implementation.
//
// Each declaration records its callers. "iOS only" means desktop and Android
// deliberately stay on the equivalent
// permissions::BraveWalletPermissionContext static, which additionally applies
// or clears embargo and notifies permission observers.

// The content settings types used for dApp permissions, one per supported
// coin.
// Callers: ResetAllWalletPermissions below; iOS, to iterate coins.
base::span<const ContentSettingsType> GetWalletPermissionTypes();

// Grants `account` access to `origin`. Returns false if the account cannot be
// encoded (opaque origin, empty account, non-wallet `type`).
// Callers: BraveWalletPermissionContext::AddPermission (desktop, Android);
// iOS, after the user accepts a connect prompt.
bool AddWalletPermission(HostContentSettingsMap* map,
                         ContentSettingsType type,
                         const url::Origin& origin,
                         std::string_view account);

// Callers: iOS only — see BraveWalletPermissionContext::HasPermission.
bool HasWalletPermission(HostContentSettingsMap* map,
                         ContentSettingsType type,
                         const url::Origin& origin,
                         std::string_view account);

// Returns the subset of `addresses` granted for `origin`. Entries are returned
// as the caller supplied them, so the caller's casing survives even though the
// stored key is lowercased by URL host canonicalization.
// Callers: iOS only — see BraveWalletPermissionContext::GetAllowedAccounts,
// which desktop and Android reach via
// BraveWalletProviderDelegateImpl::GetAllowedAccounts.
std::vector<std::string> GetAllowedWalletAccounts(
    HostContentSettingsMap* map,
    ContentSettingsType type,
    const url::Origin& origin,
    const std::vector<std::string>& addresses);

// Callers: iOS only — see BraveWalletPermissionContext::ResetPermission.
bool ResetWalletPermission(HostContentSettingsMap* map,
                           ContentSettingsType type,
                           const url::Origin& origin,
                           std::string_view account);

// True if `origin` itself is blocked for `type`. Only the global default and
// the per-origin rule are consulted, because a BLOCK rule is never written
// per account.
// Callers: HasWalletPermission and GetAllowedWalletAccounts below; iOS only
// as a public entry point — see
// BraveWalletPermissionContext::IsPermissionDenied.
bool IsWalletPermissionDenied(HostContentSettingsMap* map,
                              ContentSettingsType type,
                              const url::Origin& origin);

// Returns the encoded sub-request origins of all ALLOW grants for `type`.
// Callers: BraveWalletPermissionContext::GetWebSitesWithPermission (desktop,
// Android); iOS, to populate the site-connection management list.
std::vector<std::string> GetWebSitesWithWalletPermission(
    HostContentSettingsMap* map,
    ContentSettingsType type);

// `formed_website` is an encoded sub-request origin as returned by
// GetWebSitesWithWalletPermission, so it revokes one origin+account pair
// rather than every grant for the site.
// Callers: iOS only — see
// BraveWalletPermissionContext::ResetWebSitePermission.
bool ResetWebSiteWalletPermission(HostContentSettingsMap* map,
                                  ContentSettingsType type,
                                  const std::string& formed_website);

// Clears every `type` grant belonging to `account`, across all origins.
// Callers: BraveWalletPermissionContext::ResetPermissionsForAccount (desktop,
// Android); iOS, when an account is removed from the keyring.
void ResetWalletPermissionsForAccount(HostContentSettingsMap* map,
                                      ContentSettingsType type,
                                      std::string_view account);

// Clears every grant for every type in GetWalletPermissionTypes().
// Callers: BraveWalletPermissionContext::ResetAllPermissions (desktop,
// Android); iOS, on wallet reset.
void ResetAllWalletPermissions(HostContentSettingsMap* map);

}  // namespace brave_wallet

#endif  // BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_WALLET_PERMISSION_STORE_H_
