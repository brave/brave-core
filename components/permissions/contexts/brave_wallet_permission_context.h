/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_PERMISSIONS_CONTEXTS_BRAVE_WALLET_PERMISSION_CONTEXT_H_
#define BRAVE_COMPONENTS_PERMISSIONS_CONTEXTS_BRAVE_WALLET_PERMISSION_CONTEXT_H_

#include <optional>
#include <string>
#include <vector>

#include "brave/components/brave_wallet/common/brave_wallet.mojom-forward.h"
#include "components/permissions/content_setting_permission_context_base.h"
#include "components/permissions/permission_request_id.h"
#include "components/permissions/request_type.h"
#include "third_party/blink/public/common/permissions/permission_utils.h"
#include "url/origin.h"

namespace content {
class BrowserContext;
class WebContents;
}  // namespace content

namespace brave_wallet::mojom {
enum class PermissionLifetimeOption;
}

namespace permissions {

class BraveWalletPermissionContext
    : public ContentSettingPermissionContextBase {
 public:
  using RequestWalletPermissionsCallback = base::OnceCallback<void(
      std::vector<brave_wallet::mojom::AccountIdPtr> allowed_accounts)>;

  explicit BraveWalletPermissionContext(
      content::BrowserContext* browser_context,
      ContentSettingsType content_settings_type);
  ~BraveWalletPermissionContext() override;

  BraveWalletPermissionContext(const BraveWalletPermissionContext&) = delete;
  BraveWalletPermissionContext& operator=(const BraveWalletPermissionContext&) =
      delete;

  // Creates a sub-request permission prompt for each of `accounts`. All
  // `accounts` must share the same coin type, which defines the requested
  // permission.
  static void RequestWalletPermissions(
      const std::vector<brave_wallet::mojom::AccountIdPtr>& accounts,
      const url::Origin& origin,
      content::RenderFrameHost* rfh,
      RequestWalletPermissionsCallback callback);
  static bool HasRequestsInProgress(content::RenderFrameHost* rfh,
                                    permissions::RequestType request_type);
  // Accepts the pending requests of `accounts` with the lifetime `option` and
  // cancels the other pending requests of `web_contents`.
  static void AcceptOrCancel(
      const std::vector<brave_wallet::mojom::AccountIdPtr>& accounts,
      brave_wallet::mojom::PermissionLifetimeOption option,
      content::WebContents* web_contents);
  // `AcceptOrCancel` overload for a single `account`.
  static void AcceptOrCancel(
      const brave_wallet::mojom::AccountIdPtr& account,
      brave_wallet::mojom::PermissionLifetimeOption option,
      content::WebContents* web_contents);
  static void Cancel(content::WebContents* web_contents);

  // Returns the subset of `accounts` that currently have the permission of
  // their coin type granted and not denied for the origin.
  static std::vector<brave_wallet::mojom::AccountIdPtr> GetAllowedAccounts(
      content::RenderFrameHost* rfh,
      const std::vector<brave_wallet::mojom::AccountIdPtr>& accounts);

  // We will only check global setting and setting per origin since we won't
  // write block rule per address on an origin.
  static bool IsPermissionDenied(blink::PermissionType permission,
                                 content::BrowserContext* context,
                                 const url::Origin& origin);

  // Grants the permission without a prompt, for flows where the user gesture
  // is itself the consent. Otherwise permissions are granted through
  // `RequestWalletPermissions`.
  static bool AddPermission(
      content::BrowserContext* context,
      const url::Origin& origin,
      const brave_wallet::mojom::AccountIdPtr& account_id);
  // True when `account_id` has the permission granted for `origin`.
  static bool HasPermission(
      content::BrowserContext* context,
      const url::Origin& origin,
      const brave_wallet::mojom::AccountIdPtr& account_id);
  static bool ResetPermission(
      content::BrowserContext* context,
      const url::Origin& origin,
      const brave_wallet::mojom::AccountIdPtr& account_id);
  // Removes the permission of `account_id` from every origin.
  static void ResetPermissionsForAccount(
      content::BrowserContext* context,
      const brave_wallet::mojom::AccountIdPtr& account_id);
  static void ResetAllPermissions(content::BrowserContext* context);

  static std::vector<std::string> GetWebSitesWithPermission(
      blink::PermissionType permission,
      content::BrowserContext* context);
  static bool ResetWebSitePermission(blink::PermissionType permission,
                                     content::BrowserContext* context,
                                     const std::string& formed_website);

 protected:
  bool IsRestrictedToSecureOrigins() const override;
};

}  // namespace permissions

#endif  // BRAVE_COMPONENTS_PERMISSIONS_CONTEXTS_BRAVE_WALLET_PERMISSION_CONTEXT_H_
