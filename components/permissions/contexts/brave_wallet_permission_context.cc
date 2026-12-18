/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/permissions/contexts/brave_wallet_permission_context.h"

#include <optional>
#include <ranges>
#include <utility>

#include "base/barrier_callback.h"
#include "base/strings/string_util.h"
#include "brave/components/brave_wallet/browser/brave_wallet_utils.h"
#include "brave/components/brave_wallet/browser/permission_utils.h"
#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"
#include "brave/components/permissions/permission_lifetime_utils.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/content_settings/core/common/content_settings.h"
#include "components/content_settings/core/common/content_settings_types.h"
#include "components/permissions/permission_manager.h"
#include "components/permissions/permission_request.h"
#include "components/permissions/permission_request_data.h"
#include "components/permissions/permission_request_id.h"
#include "components/permissions/permission_request_manager.h"
#include "components/permissions/permissions_client.h"
#include "components/permissions/resolvers/content_setting_permission_resolver.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/permission_controller_delegate.h"
#include "content/public/browser/permission_descriptor_util.h"
#include "content/public/browser/permission_request_description.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "services/network/public/mojom/permissions_policy/permissions_policy_feature.mojom.h"
#include "url/origin.h"

namespace permissions {

namespace {

bool IsAccepted(PermissionRequest* request,
                const std::vector<std::string>& accounts) {
  for (const auto& account : accounts) {
    if (base::EndsWith(request->requesting_origin().host(), account,
                       base::CompareCase::INSENSITIVE_ASCII)) {
      return true;
    }
  }

  return false;
}

// Returns `account` when granted, a null `AccountIdPtr` otherwise.
brave_wallet::mojom::AccountIdPtr HandleWalletPermissionResult(
    brave_wallet::mojom::AccountIdPtr account,
    const std::vector<content::PermissionResult>& results) {
  if (results.size() == 1 &&
      results.front().status == blink::mojom::PermissionStatus::GRANTED) {
    return account;
  }
  return nullptr;
}

void AggregatePermissionResults(
    BraveWalletPermissionContext::RequestWalletPermissionsCallback callback,
    std::vector<brave_wallet::mojom::AccountIdPtr> results) {
  std::vector<brave_wallet::mojom::AccountIdPtr> allowed_accounts;
  for (auto& result : results) {
    if (result) {
      allowed_accounts.push_back(std::move(result));
    }
  }
  std::move(callback).Run(std::move(allowed_accounts));
}

// Permission type of `account_id`'s coin, or nullopt if the coin has no dApp
// permission.
std::optional<blink::PermissionType> GetAccountPermissionType(
    const brave_wallet::mojom::AccountIdPtr& account_id) {
  auto content_settings_type =
      brave_wallet::CoinTypeToContentSettingsType(account_id->coin);
  if (!content_settings_type) {
    return std::nullopt;
  }
  return PermissionUtil::ContentSettingsTypeToPermissionType(
      *content_settings_type);
}

bool IsWalletPermissionForAccount(const ContentSettingsPattern& pattern,
                                  ContentSettingsType type,
                                  const std::string& account) {
  if (!pattern.MatchesSingleOrigin()) {
    return false;
  }

  const GURL representative_url = pattern.ToRepresentativeUrl();
  if (!representative_url.is_valid()) {
    return false;
  }

  std::string stored_account;
  return brave_wallet::ParseRequestingOriginFromSubRequest(
             type, url::Origin::Create(representative_url), nullptr,
             &stored_account) &&
         base::EqualsCaseInsensitiveASCII(stored_account, account);
}

}  // namespace

BraveWalletPermissionContext::BraveWalletPermissionContext(
    content::BrowserContext* browser_context,
    ContentSettingsType content_settings_type)
    : ContentSettingPermissionContextBase(
          browser_context,
          content_settings_type,
          network::mojom::PermissionsPolicyFeature::kNotFound) {}

BraveWalletPermissionContext::~BraveWalletPermissionContext() = default;

bool BraveWalletPermissionContext::IsRestrictedToSecureOrigins() const {
  // For parity with Crypto Wallets and MM we should allow a permission prompt
  // to be shown for HTTP sites. Developers often use localhost for development
  // for example.
  return false;
}

// static
void BraveWalletPermissionContext::AcceptOrCancel(
    const std::vector<brave_wallet::mojom::AccountIdPtr>& accounts,
    brave_wallet::mojom::PermissionLifetimeOption option,
    content::WebContents* web_contents) {
  PermissionRequestManager* manager =
      PermissionRequestManager::FromWebContents(web_contents);
  if (!manager) {
    return;
  }

  const auto accepted_identifiers =
      brave_wallet::GetAccountPermissionIdentifiers(accounts);

  std::vector<PermissionRequest*> allowed_requests;
  std::vector<PermissionRequest*> cancelled_requests;
  for (const auto& request : manager->Requests()) {
    if (IsAccepted(request.get(), accepted_identifiers)) {
      const auto options = CreatePermissionLifetimeOptions();
      SetRequestLifetime(options, static_cast<size_t>(option), request.get());
      allowed_requests.push_back(request.get());
    } else {
      cancelled_requests.push_back(request.get());
    }
  }

  manager->AcceptDenyCancel(allowed_requests, std::vector<PermissionRequest*>(),
                            cancelled_requests);
}

// static
void BraveWalletPermissionContext::AcceptOrCancel(
    const brave_wallet::mojom::AccountIdPtr& account,
    brave_wallet::mojom::PermissionLifetimeOption option,
    content::WebContents* web_contents) {
  std::vector<brave_wallet::mojom::AccountIdPtr> accounts;
  accounts.push_back(account.Clone());
  AcceptOrCancel(accounts, option, web_contents);
}

// static
void BraveWalletPermissionContext::Cancel(content::WebContents* web_contents) {
  PermissionRequestManager* manager =
      PermissionRequestManager::FromWebContents(web_contents);
  if (!manager) {
    return;
  }

  // Dismiss all requests.
  manager->Dismiss(/*prompt_options=*/std::monostate());
}

// static
bool BraveWalletPermissionContext::HasRequestsInProgress(
    content::RenderFrameHost* rfh,
    permissions::RequestType request_type) {
  auto* web_contents = content::WebContents::FromRenderFrameHost(rfh);
  PermissionRequestManager* manager =
      PermissionRequestManager::FromWebContents(web_contents);
  if (!manager) {
    return false;
  }

  // Only check the first entry because it will not be grouped with other types
  return !manager->Requests().empty() &&
         manager->Requests()[0]->request_type() == request_type;
}

// static
void BraveWalletPermissionContext::RequestWalletPermissions(
    const std::vector<brave_wallet::mojom::AccountIdPtr>& accounts,
    const url::Origin& requesting_origin,
    content::RenderFrameHost* rfh,
    RequestWalletPermissionsCallback callback) {
  if (!rfh) {
    std::move(callback).Run({});
    return;
  }

  auto* web_contents = content::WebContents::FromRenderFrameHost(rfh);
  if (!web_contents) {
    std::move(callback).Run({});
    return;
  }

  if (requesting_origin != rfh->GetLastCommittedOrigin()) {
    std::move(callback).Run({});
    return;
  }

  content::PermissionControllerDelegate* delegate =
      web_contents->GetBrowserContext()->GetPermissionControllerDelegate();
  if (!delegate) {
    std::move(callback).Run({});
    return;
  }

  // All accounts share the same coin, so they all request the same permission.
  if (!brave_wallet::GetAccountsCoinType(accounts)) {
    std::move(callback).Run({});
    return;
  }

  auto permission = GetAccountPermissionType(accounts.front());
  if (!permission) {
    std::move(callback).Run({});
    return;
  }

  std::vector<url::Origin> sub_request_origins;
  for (const auto& account : accounts) {
    if (auto sub_request_origin =
            brave_wallet::GetSubRequestOrigin(requesting_origin, account)) {
      sub_request_origins.push_back(std::move(*sub_request_origin));
    }
  }
  if (accounts.size() != sub_request_origins.size()) {
    std::move(callback).Run({});
    return;
  }

  auto barrier_callback =
      base::BarrierCallback<brave_wallet::mojom::AccountIdPtr>(
          sub_request_origins.size(),
          base::BindOnce(&AggregatePermissionResults, std::move(callback)));

  for (auto [account, sub_request_origin] :
       std::views::zip(accounts, sub_request_origins)) {
    content::PermissionRequestDescription desc(
        content::PermissionDescriptorUtil::
            CreatePermissionDescriptorForPermissionTypes({*permission}),
        rfh->HasTransientUserActivation());
    desc.requesting_origin = sub_request_origin.GetURL();

    // This gives high priority to request and avoids reordering.
    desc.embedded_permission_request_descriptor =
        blink::mojom::EmbeddedPermissionRequestDescriptor::New();

    delegate->RequestPermissionsFromCurrentDocument(
        rfh, desc,
        base::BindOnce(&HandleWalletPermissionResult, account.Clone())
            .Then(barrier_callback));
  }
}

// static
std::vector<brave_wallet::mojom::AccountIdPtr>
BraveWalletPermissionContext::GetAllowedAccounts(
    content::RenderFrameHost* rfh,
    const std::vector<brave_wallet::mojom::AccountIdPtr>& accounts) {
  if (!rfh) {
    return {};
  }

  // Fail if there is no last committed URL yet
  auto* web_contents = content::WebContents::FromRenderFrameHost(rfh);
  if (web_contents->GetPrimaryMainFrame()->GetLastCommittedURL().is_empty()) {
    return {};
  }

  content::PermissionControllerDelegate* delegate =
      web_contents->GetBrowserContext()->GetPermissionControllerDelegate();
  if (!delegate) {
    return {};
  }

  std::vector<brave_wallet::mojom::AccountIdPtr> allowed_accounts;
  url::Origin origin = url::Origin::Create(rfh->GetLastCommittedURL());
  for (const auto& account : accounts) {
    auto permission = GetAccountPermissionType(account);
    if (!permission) {
      continue;
    }
    // Per-account grants live on a separate sub-request origin, so a block on
    // the origin or a global block must be checked explicitly.
    if (IsPermissionDenied(*permission, web_contents->GetBrowserContext(),
                           origin)) {
      continue;
    }

    auto sub_request_origin =
        brave_wallet::GetSubRequestOrigin(origin, account);
    if (sub_request_origin) {
      // `GetPermissionResultForEmbeddedRequester` allows us to specify
      // `requesting_origin` instead of obtaining it from `rfh`.
      auto status =
          delegate
              ->GetPermissionResultForEmbeddedRequester(
                  content::PermissionDescriptorUtil::
                      CreatePermissionDescriptorForPermissionType(*permission),
                  rfh, *sub_request_origin)
              .status;

      if (status == blink::mojom::PermissionStatus::GRANTED) {
        allowed_accounts.push_back(account.Clone());
      }
    }
  }

  return allowed_accounts;
}

// static
bool BraveWalletPermissionContext::IsPermissionDenied(
    blink::PermissionType permission,
    content::BrowserContext* context,
    const url::Origin& origin) {
  content::PermissionControllerDelegate* delegate =
      context->GetPermissionControllerDelegate();
  if (!delegate) {
    return false;
  }

  return delegate->GetPermissionStatus(
             content::PermissionDescriptorUtil::
                 CreatePermissionDescriptorForPermissionType(permission),
             origin.GetURL(),
             origin.GetURL()) == blink::mojom::PermissionStatus::DENIED;
}

// static
bool BraveWalletPermissionContext::AddPermission(
    content::BrowserContext* context,
    const url::Origin& origin,
    const brave_wallet::mojom::AccountIdPtr& account_id) {
  if (HasPermission(context, origin, account_id)) {
    return true;
  }

  auto content_settings_type =
      brave_wallet::CoinTypeToContentSettingsType(account_id->coin);
  if (!content_settings_type) {
    return false;
  }

  auto sub_request_origin =
      brave_wallet::GetSubRequestOrigin(origin, account_id);
  if (!sub_request_origin) {
    return false;
  }

  PermissionsClient::Get()
      ->GetSettingsMap(context)
      ->SetContentSettingDefaultScope(
          sub_request_origin->GetURL(), sub_request_origin->GetURL(),
          *content_settings_type, ContentSetting::CONTENT_SETTING_ALLOW);

  return true;
}

// static
bool BraveWalletPermissionContext::HasPermission(
    content::BrowserContext* context,
    const url::Origin& origin,
    const brave_wallet::mojom::AccountIdPtr& account_id) {
  content::PermissionControllerDelegate* delegate =
      context->GetPermissionControllerDelegate();
  if (!delegate) {
    return false;
  }

  auto permission = GetAccountPermissionType(account_id);
  if (!permission) {
    return false;
  }

  if (IsPermissionDenied(*permission, context, origin)) {
    return false;
  }

  auto sub_request_origin =
      brave_wallet::GetSubRequestOrigin(origin, account_id);
  if (!sub_request_origin) {
    return false;
  }

  return delegate->GetPermissionStatus(
             content::PermissionDescriptorUtil::
                 CreatePermissionDescriptorForPermissionType(*permission),
             sub_request_origin->GetURL(), sub_request_origin->GetURL()) ==
         blink::mojom::PermissionStatus::GRANTED;
}

// static
bool BraveWalletPermissionContext::ResetPermission(
    content::BrowserContext* context,
    const url::Origin& origin,
    const brave_wallet::mojom::AccountIdPtr& account_id) {
  content::PermissionControllerDelegate* delegate =
      context->GetPermissionControllerDelegate();
  if (!delegate) {
    return false;
  }

  auto permission = GetAccountPermissionType(account_id);
  if (!permission) {
    return false;
  }

  auto sub_request_origin =
      brave_wallet::GetSubRequestOrigin(origin, account_id);
  if (!sub_request_origin) {
    return false;
  }

  delegate->ResetPermission(*permission, sub_request_origin->GetURL(),
                            sub_request_origin->GetURL());
  return true;
}

// static
std::vector<std::string>
BraveWalletPermissionContext::GetWebSitesWithPermission(
    blink::PermissionType permission,
    content::BrowserContext* context) {
  const ContentSettingsType content_settings_type =
      PermissionUtil::PermissionTypeToContentSettingsTypeSafe(permission);

  HostContentSettingsMap* map =
      PermissionsClient::Get()->GetSettingsMap(context);
  ContentSettingsForOneType settings =
      map->GetSettingsForOneType(content_settings_type);

  std::vector<std::string> result;
  for (const auto& setting : settings) {
    if (setting.GetContentSetting() != CONTENT_SETTING_ALLOW) {
      continue;
    }
    result.push_back(setting.primary_pattern.ToString());
  }

  return result;
}

// static
bool BraveWalletPermissionContext::ResetWebSitePermission(
    blink::PermissionType permission,
    content::BrowserContext* context,
    const std::string& formed_website) {
  content::PermissionControllerDelegate* delegate =
      context->GetPermissionControllerDelegate();
  GURL url(formed_website);
  if (!delegate || !url.is_valid()) {
    return false;
  }

  delegate->ResetPermission(permission, url, url);
  return true;
}

// static
void BraveWalletPermissionContext::ResetPermissionsForAccount(
    content::BrowserContext* context,
    const brave_wallet::mojom::AccountIdPtr& account_id) {
  auto content_settings_type =
      brave_wallet::CoinTypeToContentSettingsType(account_id->coin);
  if (!content_settings_type) {
    return;
  }

  const std::string account =
      brave_wallet::GetAccountPermissionIdentifier(account_id);
  if (account.empty()) {
    return;
  }

  HostContentSettingsMap* map =
      PermissionsClient::Get()->GetSettingsMap(context);
  map->ClearSettingsForOneTypeWithPredicate(
      *content_settings_type, [&content_settings_type, &account](
                                  const ContentSettingPatternSource& setting) {
        return IsWalletPermissionForAccount(setting.primary_pattern,
                                            *content_settings_type, account);
      });
}

void BraveWalletPermissionContext::ResetAllPermissions(
    content::BrowserContext* context) {
  HostContentSettingsMap* map =
      PermissionsClient::Get()->GetSettingsMap(context);
  map->ClearSettingsForOneType(ContentSettingsType::BRAVE_ETHEREUM);
  map->ClearSettingsForOneType(ContentSettingsType::BRAVE_SOLANA);
  map->ClearSettingsForOneType(ContentSettingsType::BRAVE_CARDANO);
  map->ClearSettingsForOneType(ContentSettingsType::BRAVE_POLKADOT);
}

}  // namespace permissions
