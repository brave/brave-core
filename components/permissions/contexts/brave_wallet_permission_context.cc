/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/permissions/contexts/brave_wallet_permission_context.h"

#include <algorithm>
#include <optional>
#include <ranges>
#include <utility>

#include "base/atomic_sequence_num.h"
#include "base/barrier_callback.h"
#include "base/feature_list.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/ref_counted.h"
#include "base/strings/string_util.h"
#include "brave/components/brave_wallet/browser/brave_wallet_utils.h"
#include "brave/components/brave_wallet/browser/permission_utils.h"
#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"
#include "brave/components/brave_wallet/common/features.h"
#include "brave/components/permissions/contexts/brave_wallet_account_permission_context.h"
#include "brave/components/permissions/contexts/brave_wallet_permission_request.h"
#include "brave/components/permissions/permission_lifetime_utils.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/content_settings/core/common/content_settings.h"
#include "components/content_settings/core/common/content_settings_types.h"
#include "components/permissions/permission_decision.h"
#include "components/permissions/permission_manager.h"
#include "components/permissions/permission_prompt_decision.h"
#include "components/permissions/permission_request.h"
#include "components/permissions/permission_request_data.h"
#include "components/permissions/permission_request_id.h"
#include "components/permissions/permission_request_manager.h"
#include "components/permissions/permissions_client.h"
#include "components/permissions/request_type.h"
#include "components/permissions/resolvers/content_setting_permission_resolver.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/disallow_activation_reason.h"
#include "content/public/browser/permission_controller.h"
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

namespace {

// Account objects replace per-account origins only when the feature is on.
bool IsAccountObjectsEnabled() {
  return base::FeatureList::IsEnabled(
      brave_wallet::features::kBraveWalletAccountObjectPermissions);
}

// The request a wallet prompt was made for, and what to report once it is
// decided.
struct AccountRequestState : public base::RefCounted<AccountRequestState> {
  // Valid from AddRequest() until the request is destroyed.
  raw_ptr<BraveWalletPermissionRequest> request = nullptr;
  // Accounts that were already granted, so they were allowed without a prompt.
  std::vector<brave_wallet::mojom::AccountIdPtr> allowed_accounts;
  // Runs once, with the first decision.
  BraveWalletPermissionContext::RequestWalletPermissionsCallback callback;

 private:
  friend class base::RefCounted<AccountRequestState>;
  ~AccountRequestState() = default;
};

std::optional<brave_wallet::mojom::CoinType> GetWalletCoin(
    blink::PermissionType permission) {
  return brave_wallet::ContentSettingsTypeToCoinType(
      PermissionUtil::PermissionTypeToContentSettingsTypeSafe(permission));
}

BraveWalletAccountPermissionContext* GetAccountPermissionContext(
    content::BrowserContext* context) {
  return static_cast<BraveWalletAccountPermissionContext*>(
      PermissionsClient::Get()->GetChooserContext(
          context, ContentSettingsType::BRAVE_WALLET_ACCOUNTS));
}

// The checks PermissionControllerImpl runs before a request reaches a context.
// The account path requests directly, so it runs them here: a frame in the
// back-forward cache, an embedder or content override, a partition block, and
// a site-level block or embargo all mean no prompt.
bool MayPromptForPermission(content::BrowserContext* context,
                            content::RenderFrameHost* rfh,
                            blink::PermissionType permission) {
  if (rfh->IsInactiveAndDisallowActivation(
          content::DisallowActivationReasonId::kRequestPermission)) {
    return false;
  }
  content::PermissionResult result =
      context->GetPermissionController()->GetPermissionResultForCurrentDocument(
          content::PermissionDescriptorUtil::
              CreatePermissionDescriptorForPermissionType(permission),
          rfh);
  return result.status != blink::mojom::PermissionStatus::DENIED;
}

// The accounts `request` asks about that are in `accounts`, matched by
// unique_key.
std::vector<brave_wallet::mojom::AccountIdPtr> SelectedAccounts(
    const BraveWalletPermissionRequest& request,
    const std::vector<brave_wallet::mojom::AccountIdPtr>& accounts) {
  std::vector<brave_wallet::mojom::AccountIdPtr> selected;
  for (const auto& asked : request.account_ids()) {
    if (std::ranges::any_of(accounts,
                            [&](const brave_wallet::mojom::AccountIdPtr& a) {
                              return a->unique_key == asked->unique_key;
                            })) {
      selected.push_back(asked->Clone());
    }
  }
  return selected;
}

PermissionRequestID::RequestLocalId NextRequestLocalId() {
  // Ids only need to be unique within a frame, so one sequence is enough.
  static base::AtomicSequenceNumber sequence;
  return PermissionRequestID::RequestLocalId(
      static_cast<uint64_t>(sequence.GetNext()));
}

void OnAccountRequestDecided(scoped_refptr<AccountRequestState> state,
                             content::BrowserContext* context,
                             const url::Origin& origin,
                             const PermissionPromptDecision& decision,
                             const PermissionRequestData& /*request_data*/) {
  std::vector<brave_wallet::mojom::AccountIdPtr> granted;
  if (decision.overall_decision == PermissionDecision::kAllow) {
    if (BraveWalletAccountPermissionContext* account_context =
            GetAccountPermissionContext(context)) {
      for (const auto& account : state->request->selected_account_ids()) {
        account_context->GrantAccount(origin, account);
        granted.push_back(account->Clone());
      }
    }
  }

  // The manager can report a decision more than once. The caller hears of the
  // first one, and later acceptance is still recorded above.
  if (!state->callback) {
    return;
  }
  std::vector<brave_wallet::mojom::AccountIdPtr> allowed_accounts =
      std::move(state->allowed_accounts);
  for (auto& account : granted) {
    allowed_accounts.push_back(std::move(account));
  }
  std::move(state->callback).Run(std::move(allowed_accounts));
}

// Accepts the pending wallet requests narrowed to `accounts`, and cancels the
// rest.
void AcceptOrCancelAccountRequests(
    PermissionRequestManager& manager,
    const std::vector<brave_wallet::mojom::AccountIdPtr>& accounts) {
  // TODO(https://github.com/brave/brave-browser/issues/61873): Apply the
  // lifetime option the user chose. Accepted accounts are granted forever
  // until then.
  std::vector<PermissionRequest*> allowed_requests;
  std::vector<PermissionRequest*> cancelled_requests;
  for (const auto& request : manager.Requests()) {
    if (request->request_type() != RequestType::kBraveWalletAccount) {
      cancelled_requests.push_back(request.get());
      continue;
    }
    // Wallet request types are only created as BraveWalletPermissionRequest.
    auto* wallet_request =
        static_cast<BraveWalletPermissionRequest*>(request.get());
    std::vector<brave_wallet::mojom::AccountIdPtr> selected =
        SelectedAccounts(*wallet_request, accounts);
    if (selected.empty()) {
      cancelled_requests.push_back(request.get());
      continue;
    }
    wallet_request->SetSelectedAccountIds(std::move(selected));
    allowed_requests.push_back(request.get());
  }
  manager.AcceptDenyCancel(allowed_requests, std::vector<PermissionRequest*>(),
                           cancelled_requests);
}

// Requests `accounts`, which all share the coin of `permission`. Accounts
// already granted are allowed without a prompt. The rest share one request, so
// the user sees them in one prompt and can accept any subset.
void RequestAccountPermissions(
    const std::vector<brave_wallet::mojom::AccountIdPtr>& accounts,
    blink::PermissionType permission,
    const url::Origin& requesting_origin,
    content::RenderFrameHost* rfh,
    BraveWalletPermissionContext::RequestWalletPermissionsCallback callback) {
  auto* web_contents = content::WebContents::FromRenderFrameHost(rfh);
  content::BrowserContext* context = web_contents->GetBrowserContext();
  PermissionRequestManager* manager =
      PermissionRequestManager::FromWebContents(web_contents);
  BraveWalletAccountPermissionContext* account_context =
      GetAccountPermissionContext(context);
  if (!manager || !account_context || requesting_origin.opaque()) {
    std::move(callback).Run({});
    return;
  }

  std::vector<brave_wallet::mojom::AccountIdPtr> allowed_accounts;
  std::vector<brave_wallet::mojom::AccountIdPtr> asked_accounts;
  for (const auto& account : accounts) {
    if (account_context->HasAccount(requesting_origin, account)) {
      allowed_accounts.push_back(account->Clone());
    } else {
      asked_accounts.push_back(account->Clone());
    }
  }
  if (asked_accounts.empty() ||
      !MayPromptForPermission(context, rfh, permission)) {
    std::move(callback).Run(std::move(allowed_accounts));
    return;
  }

  auto state = base::MakeRefCounted<AccountRequestState>();
  state->allowed_accounts = std::move(allowed_accounts);
  state->callback = std::move(callback);
  auto request_data = std::make_unique<PermissionRequestData>(
      RequestType::kBraveWalletAccount, rfh->HasTransientUserActivation(),
      requesting_origin.GetURL(), requesting_origin.GetURL());
  request_data->id = PermissionRequestID(rfh, NextRequestLocalId());

  auto request = std::make_unique<BraveWalletPermissionRequest>(
      std::move(request_data), std::move(asked_accounts),
      base::BindRepeating(&OnAccountRequestDecided, state, context,
                          requesting_origin));
  state->request = request.get();
  manager->AddRequest(rfh, std::move(request));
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

  if (IsAccountObjectsEnabled()) {
    AcceptOrCancelAccountRequests(*manager, accounts);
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

  if (IsAccountObjectsEnabled()) {
    RequestAccountPermissions(accounts, *permission, requesting_origin, rfh,
                              std::move(callback));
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

  BraveWalletAccountPermissionContext* account_context =
      IsAccountObjectsEnabled()
          ? GetAccountPermissionContext(web_contents->GetBrowserContext())
          : nullptr;
  std::vector<brave_wallet::mojom::AccountIdPtr> allowed_accounts;
  url::Origin origin = url::Origin::Create(rfh->GetLastCommittedURL());
  for (const auto& account : accounts) {
    auto permission = GetAccountPermissionType(account);
    if (!permission) {
      continue;
    }
    // Per-account grants live apart from the permission itself (on a separate
    // sub-request origin, or in the account context), so a block on the origin
    // or a global block must be checked explicitly.
    if (IsPermissionDenied(*permission, web_contents->GetBrowserContext(),
                           origin)) {
      continue;
    }

    if (IsAccountObjectsEnabled()) {
      if (account_context && account_context->HasAccount(origin, account)) {
        allowed_accounts.push_back(account.Clone());
      }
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

  if (IsAccountObjectsEnabled()) {
    BraveWalletAccountPermissionContext* account_context =
        GetAccountPermissionContext(context);
    if (!account_context) {
      return false;
    }
    account_context->GrantAccount(origin, account_id);
    return true;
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

  if (IsAccountObjectsEnabled()) {
    BraveWalletAccountPermissionContext* account_context =
        GetAccountPermissionContext(context);
    return account_context && account_context->HasAccount(origin, account_id);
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

  if (IsAccountObjectsEnabled()) {
    BraveWalletAccountPermissionContext* account_context =
        GetAccountPermissionContext(context);
    if (!account_context) {
      return false;
    }
    account_context->RevokeAccount(origin, account_id);
    return true;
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
  if (IsAccountObjectsEnabled()) {
    BraveWalletAccountPermissionContext* account_context =
        GetAccountPermissionContext(context);
    std::optional<brave_wallet::mojom::CoinType> coin =
        GetWalletCoin(permission);
    if (!account_context || !coin) {
      return {};
    }
    // A formed website names an account by its unique_key in the URL ref.
    std::vector<std::string> formed_websites;
    for (const auto& [origin, account] :
         account_context->GetAllGrantedAccounts(*coin)) {
      GURL::Replacements replacements;
      replacements.SetRefStr(account->unique_key);
      formed_websites.push_back(
          origin.GetURL().ReplaceComponents(replacements).spec());
    }
    return formed_websites;
  }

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
  if (IsAccountObjectsEnabled()) {
    GURL url(formed_website);
    BraveWalletAccountPermissionContext* account_context =
        GetAccountPermissionContext(context);
    std::optional<brave_wallet::mojom::CoinType> coin =
        GetWalletCoin(permission);
    if (!url.is_valid() || !account_context || !coin) {
      return false;
    }

    url::Origin origin = url::Origin::Create(url);
    const std::string unique_key(url.ref());
    std::vector<brave_wallet::mojom::AccountIdPtr> granted =
        account_context->GetGrantedAccounts(origin, *coin);
    if (unique_key.empty()) {
      // No account named: drop every account of this coin on the site.
      for (const auto& account : granted) {
        account_context->RevokeAccount(origin, account);
      }
      return true;
    }
    for (const auto& account : granted) {
      if (account->unique_key == unique_key) {
        account_context->RevokeAccount(origin, account);
        return true;
      }
    }
    return false;
  }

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

  if (IsAccountObjectsEnabled()) {
    BraveWalletAccountPermissionContext* account_context =
        GetAccountPermissionContext(context);
    if (!account_context) {
      return;
    }
    for (const auto& [origin, granted] :
         account_context->GetAllGrantedAccounts(account_id->coin)) {
      if (granted->unique_key == account_id->unique_key) {
        account_context->RevokeAccount(origin, granted);
      }
    }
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

  if (!IsAccountObjectsEnabled()) {
    return;
  }
  BraveWalletAccountPermissionContext* account_context =
      GetAccountPermissionContext(context);
  if (!account_context) {
    return;
  }
  for (const url::Origin& origin : account_context->GetOriginsWithGrants()) {
    account_context->RevokeObjectPermissions(origin);
  }
}

}  // namespace permissions
