// Copyright (c) 2021 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/ui/webui/brave_wallet/wallet_panel/wallet_panel_handler.h"

#include <algorithm>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/check.h"
#include "base/feature_list.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/strings/string_util.h"
#include "brave/browser/brave_wallet/brave_wallet_service_factory.h"
#include "brave/browser/brave_wallet/brave_wallet_tab_helper.h"
#include "brave/browser/ui/webui/brave_wallet/wallet_panel/wallet_panel_ui.h"
#include "brave/browser/ui/webui/brave_wallet/wallet_tab_navigator.h"
#include "brave/components/brave_wallet/browser/brave_wallet_service.h"
#include "brave/components/brave_wallet/browser/brave_wallet_utils.h"
#include "brave/components/brave_wallet/browser/keyring_service.h"
#include "brave/components/brave_wallet/browser/permission_utils.h"
#include "brave/components/brave_wallet/browser/polkadot/polkadot_dapp_utils.h"
#include "brave/components/brave_wallet/browser/polkadot/polkadot_substrate_rpc.h"
#include "brave/components/brave_wallet/browser/polkadot/polkadot_wallet_service.h"
#include "brave/components/brave_wallet/common/features.h"
#include "brave/components/brave_wallet/common/polkadot_bridge.mojom.h"
#include "brave/components/permissions/contexts/brave_wallet_permission_context.h"
#include "brave/components/permissions/contexts/brave_wallet_permission_request.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/side_panel/side_panel_entry_id.h"
#include "chrome/browser/ui/side_panel/side_panel_ui.h"
#include "chrome/browser/ui/webui/webui_embedding_context.h"
#include "components/permissions/permission_request.h"
#include "components/permissions/permission_request_manager.h"
#include "components/permissions/request_type.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/page.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "mojo/public/cpp/bindings/callback_helpers.h"
#include "url/origin.h"

namespace {

void OnRequestPermission(
    WalletPanelHandler::RequestPermissionCallback callback,
    brave_wallet::mojom::AccountIdPtr account_id,
    std::vector<brave_wallet::mojom::AccountIdPtr> allowed_accounts) {
  std::move(callback).Run(allowed_accounts.size() == 1 &&
                          allowed_accounts.front() == account_id);
}

// Returns the wallet account that has the permission identifier `identifier`,
// or null if there is none.
brave_wallet::mojom::AccountIdPtr FindAccountId(
    brave_wallet::KeyringService* keyring_service,
    std::string_view identifier) {
  const auto& account_infos = keyring_service->GetAllAccountInfos();
  auto it = std::ranges::find_if(account_infos, [&](const auto& account_info) {
    return base::EqualsCaseInsensitiveASCII(
        brave_wallet::GetAccountPermissionIdentifier(account_info->account_id),
        identifier);
  });
  if (it == account_infos.end()) {
    return nullptr;
  }
  return (*it)->account_id.Clone();
}

// Describes the dApp connection request pending on `web_contents`, or null if
// there is none.
brave_wallet::mojom::PendingPermissionRequestPtr MakePendingPermissionRequest(
    content::WebContents* web_contents) {
  auto* manager =
      permissions::PermissionRequestManager::FromWebContents(web_contents);
  auto* wallet_service =
      brave_wallet::BraveWalletServiceFactory::GetServiceForContext(
          web_contents->GetBrowserContext());
  if (!manager || !wallet_service) {
    return nullptr;
  }

  // The request of each account is a sub-request of the same origin. Requests
  // of other types and of accounts the wallet doesn't have are skipped.
  url::Origin requesting_origin;
  std::vector<brave_wallet::mojom::AccountIdPtr> accounts;
  for (const auto& request : manager->Requests()) {
    if (base::FeatureList::IsEnabled(
            brave_wallet::features::kBraveWalletAccountObjectPermissions)) {
      // Wallet requests carry their accounts.
      if (request->request_type() !=
          permissions::RequestType::kBraveWalletAccount) {
        continue;
      }
      requesting_origin = url::Origin::Create(request->requesting_origin());
      const auto* wallet_request =
          static_cast<const permissions::BraveWalletPermissionRequest*>(
              request.get());
      for (const auto& account_id : wallet_request->account_ids()) {
        if (!std::ranges::contains(accounts, account_id)) {
          accounts.push_back(account_id.Clone());
        }
      }
      continue;
    }
    const auto content_settings_type =
        permissions::RequestTypeToContentSettingsType(request->request_type());
    std::string identifier;
    if (!content_settings_type ||
        !brave_wallet::ParseRequestingOriginFromSubRequest(
            *content_settings_type,
            url::Origin::Create(request->requesting_origin()),
            &requesting_origin, &identifier)) {
      continue;
    }
    auto account_id =
        FindAccountId(wallet_service->keyring_service(), identifier);
    if (account_id && brave_wallet::CoinTypeToContentSettingsType(
                          account_id->coin) == content_settings_type) {
      accounts.push_back(std::move(account_id));
    }
  }
  if (accounts.empty()) {
    return nullptr;
  }

  return brave_wallet::mojom::PendingPermissionRequest::New(
      brave_wallet::MakeOriginInfo(requesting_origin), std::move(accounts));
}

}  // namespace

// It's safe to bind the active webcontents when panel is created because
// the panel will not be shared across tabs.
WalletPanelHandler::WalletPanelHandler(
    mojo::PendingReceiver<brave_wallet::mojom::PanelHandler> receiver,
    TopChromeWebUIController* webui_controller,
    content::WebContents* active_web_contents)
    : content::WebContentsObserver(active_web_contents),
      receiver_(this, std::move(receiver)),
      webui_controller_(webui_controller) {}

WalletPanelHandler::~WalletPanelHandler() = default;

void WalletPanelHandler::AddObserver(
    mojo::PendingRemote<brave_wallet::mojom::PanelHandlerObserver> observer) {
  const auto id = observers_.Add(std::move(observer));
  // Tell the new observer where things stand now. Later changes follow on the
  // same pipe, so it sees the two in order.
  auto* panel =
      webui_controller_ ? webui_controller_->GetAs<WalletPanelUI>() : nullptr;
  observers_.Get(id)->OnOccludedChanged(panel && panel->is_occluded());
}

void WalletPanelHandler::GetActivePanelOrigin(
    GetActivePanelOriginCallback callback) {
  if (!web_contents()) {
    std::move(callback).Run(brave_wallet::MakeOriginInfo(url::Origin()));
    return;
  }
  auto origin_info = brave_wallet::MakeOriginInfo(
      web_contents()->GetPrimaryMainFrame()->GetLastCommittedOrigin());
  std::move(callback).Run(std::move(origin_info));
}

void WalletPanelHandler::PrimaryPageChanged(content::Page& page) {
  auto origin_info = brave_wallet::MakeOriginInfo(
      page.GetMainDocument().GetLastCommittedOrigin());
  for (auto& observer : observers_) {
    observer->OnActivePanelOriginChanged(origin_info.Clone());
  }
}

void WalletPanelHandler::ShowUI() {
  auto embedder = webui_controller_->embedder();
  if (embedder) {
    embedder->ShowUI();
  }
}

void WalletPanelHandler::CloseUI() {
  auto embedder = webui_controller_->embedder();
  if (embedder) {
    embedder->CloseUI();
  }
}

void WalletPanelHandler::CloseSidePanel() {
  content::WebContents* web_contents =
      webui_controller_->web_ui()->GetWebContents();
  if (!web_contents) {
    return;
  }

  BrowserWindowInterface* browser =
      webui::GetBrowserWindowInterface(web_contents);
  if (!browser) {
    return;
  }

  SidePanelUI* side_panel_ui = SidePanelUI::From(browser);
  if (side_panel_ui &&
      side_panel_ui->GetCurrentEntryId() == SidePanelEntryId::kWallet) {
    side_panel_ui->Close();
  }
}

void WalletPanelHandler::OpenCrossSiteUrl(const GURL& url) {
  if (!webui_controller_) {
    return;
  }
  brave_wallet::OpenTabWithWalletInitiator(
      webui_controller_->web_ui()->GetWebContents(), url);
}

void WalletPanelHandler::ConnectToSite(
    brave_wallet::mojom::AccountIdPtr account_id,
    brave_wallet::mojom::PermissionLifetimeOption option) {
  if (!web_contents()) {
    return;
  }

  permissions::BraveWalletPermissionContext::AcceptOrCancel(account_id, option,
                                                            web_contents());
}

void WalletPanelHandler::CancelConnectToSite() {
  if (!web_contents()) {
    return;
  }

  permissions::BraveWalletPermissionContext::Cancel(web_contents());
}

void WalletPanelHandler::GetPendingPermissionRequest(
    GetPendingPermissionRequestCallback callback) {
  if (!web_contents()) {
    std::move(callback).Run(nullptr);
    return;
  }

  std::move(callback).Run(MakePendingPermissionRequest(web_contents()));
}

void WalletPanelHandler::Focus() {
  webui_controller_->web_ui()->GetWebContents()->Focus();
}

void WalletPanelHandler::OnOccludedChanged(bool occluded) {
  for (auto& observer : observers_) {
    observer->OnOccludedChanged(occluded);
  }
}

void WalletPanelHandler::RequestPermission(
    brave_wallet::mojom::AccountIdPtr account_id,
    RequestPermissionCallback callback) {
  if (!web_contents()) {
    std::move(callback).Run(false);
    return;
  }

  content::RenderFrameHost* rfh = web_contents()->GetPrimaryMainFrame();

  auto content_settings_type =
      brave_wallet::CoinTypeToContentSettingsType(account_id->coin);
  if (!content_settings_type) {
    std::move(callback).Run(false);
    return;
  }

  if (permissions::BraveWalletPermissionContext::HasRequestsInProgress(
          rfh, permissions::ContentSettingsTypeToRequestType(
                   *content_settings_type))) {
    std::move(callback).Run(false);
    return;
  }

  std::vector<brave_wallet::mojom::AccountIdPtr> accounts;
  accounts.push_back(account_id.Clone());

  permissions::BraveWalletPermissionContext::RequestWalletPermissions(
      accounts, rfh->GetLastCommittedOrigin(), rfh,
      base::BindOnce(&OnRequestPermission, std::move(callback),
                     std::move(account_id)));
}

void WalletPanelHandler::GetPolkadotSignRequestDetails(
    int32_t request_id,
    GetPolkadotSignRequestDetailsCallback callback) {
  auto* panel =
      webui_controller_ ? webui_controller_->GetAs<WalletPanelUI>() : nullptr;
  if (!panel) {
    std::move(callback).Run(nullptr);
    return;
  }

  panel->WaitForPolkadotBridge(base::BindOnce(
      &WalletPanelHandler::DescribePolkadotSignRequest,
      weak_ptr_factory_.GetWeakPtr(), request_id, std::move(callback)));
}

brave_wallet::PolkadotWalletService*
WalletPanelHandler::GetPolkadotWalletService() {
  if (!webui_controller_) {
    return nullptr;
  }

  auto* profile = Profile::FromWebUI(webui_controller_->web_ui());
  if (!profile) {
    return nullptr;
  }

  auto* wallet_service =
      brave_wallet::BraveWalletServiceFactory::GetServiceForContext(profile);
  return wallet_service ? wallet_service->GetPolkadotWalletService() : nullptr;
}

void WalletPanelHandler::DescribePolkadotSignRequest(
    int32_t request_id,
    GetPolkadotSignRequestDetailsCallback callback,
    bool bridge_ready) {
  auto* panel =
      webui_controller_ ? webui_controller_->GetAs<WalletPanelUI>() : nullptr;
  auto* bridge = panel ? panel->GetPolkadotBridge() : nullptr;
  auto* polkadot_service = GetPolkadotWalletService();
  if (!bridge_ready || !bridge || !polkadot_service) {
    std::move(callback).Run(nullptr);
    return;
  }

  auto request =
      polkadot_service->GetPendingSignPolkadotTransactionRequest(request_id);
  if (!request) {
    std::move(callback).Run(nullptr);
    return;
  }

  bridge->Decode(
      request->metadata_bytes, request->chain_properties.Clone(),
      request->raw_payload_json,
      mojo::WrapCallbackWithDefaultInvokeIfNotRun(
          base::BindOnce(&WalletPanelHandler::OnPolkadotPayloadDecoded,
                         weak_ptr_factory_.GetWeakPtr(), request_id,
                         std::move(callback)),
          nullptr, brave_wallet::WalletInternalErrorMessage()));
}

void WalletPanelHandler::OnPolkadotPayloadDecoded(
    int32_t request_id,
    GetPolkadotSignRequestDetailsCallback callback,
    brave_wallet::mojom::PolkadotDecodedPayloadPtr decoded,
    const std::optional<std::string>& error) {
  if (error.has_value() || !decoded) {
    std::move(callback).Run(nullptr);
    return;
  }

  auto* polkadot_service = GetPolkadotWalletService();
  auto request =
      polkadot_service
          ? polkadot_service->GetPendingSignPolkadotTransactionRequest(
                request_id)
          : nullptr;

  // If the request is now missing, we end early.
  if (!request) {
    std::move(callback).Run(nullptr);
    return;
  }

  // Simple sanity check that's meant to catch bugs more on our end. Proves that
  // the generated signature payload is roughly what we expect it to be:
  // method-prefixed before the transaction extensions are written.
  if (!brave_wallet::PolkadotSignaturePayloadMatchesCall(
          decoded->signature_payload, request->raw_payload_json)) {
    std::move(callback).Run(nullptr);
    return;
  }

  // Probe the JSON decoded form of the transaction for all string values and
  // check if they exist in the restricted list.
  if (brave_wallet::PolkadotHumanCallIsRestricted(decoded->as_human)) {
    std::move(callback).Run(nullptr);
    return;
  }

  polkadot_service->SetSignPolkadotTransactionRequestSignaturePayload(
      request_id, std::move(decoded->signature_payload));

  auto as_human = std::move(decoded->as_human);
  auto tip = std::move(decoded->tip);
  polkadot_service->GetPolkadotRpc()->GetPaymentInfo(
      request->chain_id->chain_id, decoded->mock_signed_extrinsic,
      base::BindOnce(&WalletPanelHandler::OnPolkadotFeeEstimated,
                     weak_ptr_factory_.GetWeakPtr(), std::move(as_human),
                     std::move(tip), std::move(callback)));
}

void WalletPanelHandler::OnPolkadotFeeEstimated(
    std::string as_human,
    brave_wallet::mojom::uint128Ptr tip,
    GetPolkadotSignRequestDetailsCallback callback,
    base::expected<brave_wallet::uint128_t, std::string> partial_fee) {
  auto details = brave_wallet::mojom::PolkadotSignRequestDetails::New();
  details->as_human = std::move(as_human);
  details->tip = std::move(tip);
  if (partial_fee.has_value()) {
    details->fee = brave_wallet::mojom::PolkadotFeeEstimate::New(
        brave_wallet::Uint128ToMojom(partial_fee.value()));
  }
  std::move(callback).Run(std::move(details));
}
