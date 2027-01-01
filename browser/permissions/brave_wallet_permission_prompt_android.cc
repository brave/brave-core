/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/permissions/brave_wallet_permission_prompt_android.h"

#include <memory>
#include <utility>

#include "brave/browser/permissions/brave_dapp_permission_prompt_dialog_controller_android.h"
#include "brave/components/brave_wallet/browser/permission_utils.h"
#include "brave/components/permissions/contexts/brave_wallet_permission_context.h"
#include "brave/components/permissions/contexts/brave_wallet_permission_request.h"
#include "components/permissions/android/permission_prompt/permission_prompt_android.h"
#include "components/permissions/permission_request.h"
#include "components/permissions/request_type.h"
#include "content/public/browser/web_contents.h"
#include "url/origin.h"

namespace {

// The request origin has the account address appended to its host. Parse it
// out to get the origin that receives the grant, which the prompt shows. For a
// request from an iframe it differs from the tab's origin.
url::Origin GetRequestingOrigin(const permissions::PermissionRequest& request) {
  const url::Origin origin = url::Origin::Create(request.requesting_origin());
  url::Origin requesting_origin;
  const auto content_settings_type =
      permissions::RequestTypeToContentSettingsType(request.request_type());
  if (content_settings_type &&
      brave_wallet::ParseRequestingOriginFromSubRequest(
          *content_settings_type, origin, &requesting_origin,
          /*account=*/nullptr)) {
    return requesting_origin;
  }
  return origin;
}

}  // namespace

// static
std::unique_ptr<permissions::PermissionsClient::PermissionMessageDelegate>
BraveWalletPermissionPrompt::MaybeCreate(
    content::WebContents* web_contents,
    const base::WeakPtr<permissions::PermissionPromptAndroid>& prompt) {
  const auto& requests = prompt->delegate_public()->Requests();
  if (requests.empty()) {
    return nullptr;
  }

  permissions::RequestType request_type = requests[0]->request_type();
  if (request_type == permissions::RequestType::kBraveEthereum ||
      request_type == permissions::RequestType::kBraveSolana ||
      request_type == permissions::RequestType::kBraveCardano ||
      request_type == permissions::RequestType::kBravePolkadot ||
      request_type == permissions::RequestType::kBraveWalletAccount) {
    auto coin_type = brave_wallet::mojom::CoinType::ETH;
    if (request_type == permissions::RequestType::kBraveSolana) {
      coin_type = brave_wallet::mojom::CoinType::SOL;
    }
    if (request_type == permissions::RequestType::kBraveCardano) {
      coin_type = brave_wallet::mojom::CoinType::ADA;
    }
    if (request_type == permissions::RequestType::kBravePolkadot) {
      coin_type = brave_wallet::mojom::CoinType::DOT;
    }
    if (request_type == permissions::RequestType::kBraveWalletAccount) {
      coin_type = static_cast<const permissions::BraveWalletPermissionRequest*>(
                      requests[0])
                      ->coin();
    }
    auto delegate =
        std::make_unique<BraveWalletPermissionPrompt::Delegate>(prompt);
    return std::make_unique<BraveWalletPermissionPrompt>(
        web_contents, std::move(delegate), coin_type, *requests[0]);
  }

  return nullptr;
}

BraveWalletPermissionPrompt::BraveWalletPermissionPrompt(
    content::WebContents* web_contents,
    std::unique_ptr<Delegate> delegate,
    brave_wallet::mojom::CoinType coin_type,
    const permissions::PermissionRequest& request)
    : web_contents_(web_contents), delegate_(std::move(delegate)) {
  dialog_controller_ =
      std::make_unique<BraveDappPermissionPromptDialogController>(
          this, web_contents_, coin_type, GetRequestingOrigin(request));
  dialog_controller_->ShowDialog();
}

BraveWalletPermissionPrompt::~BraveWalletPermissionPrompt() {}

void BraveWalletPermissionPrompt::ConnectToSite(
    brave_wallet::mojom::AccountIdPtr account,
    int permission_lifetime_option) {
  has_interacted_with_dialog_ = true;
  dialog_controller_.reset();
  // TODO(SergeyZhukovsky): Use the real option that the user chooses, using
  // `kForever` here is for landing new API changes separately.
  permissions::BraveWalletPermissionContext::AcceptOrCancel(
      account, brave_wallet::mojom::PermissionLifetimeOption::kForever,
      web_contents_);
}

void BraveWalletPermissionPrompt::CancelConnectToSite() {
  has_interacted_with_dialog_ = true;
  dialog_controller_.reset();
  permissions::BraveWalletPermissionContext::Cancel(web_contents_);
}

void BraveWalletPermissionPrompt::OnDialogDismissed() {
  if (!dialog_controller_) {
    // Dismissed by clicking on dialog buttons.
    return;
  }
  dialog_controller_.reset();
  // If |has_interacted_with_dialog_| is true, |ConnectToSite| or
  // |CancelConnectToSite| should be recorded instead.
  if (!has_interacted_with_dialog_) {
    permissions::BraveWalletPermissionContext::Cancel(web_contents_);
  }
}

void BraveWalletPermissionPrompt::Delegate::Closing() {
  if (!permission_prompt_) {
    return;
  }
  permission_prompt_->Dismiss(/*prompt_options=*/std::monostate());
}

BraveWalletPermissionPrompt::Delegate::~Delegate() {
  Closing();
}

BraveWalletPermissionPrompt::Delegate::Delegate() {}

BraveWalletPermissionPrompt::Delegate::Delegate(
    const base::WeakPtr<permissions::PermissionPromptAndroid>&
        permission_prompt)
    : permission_prompt_(permission_prompt) {}
