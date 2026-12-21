// Copyright (c) 2023 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/ui/webui/brave_wallet/wallet_page/wallet_page_handler.h"

#include <utility>

#include "base/notreached.h"
#include "brave/browser/brave_wallet/brave_wallet_provider_delegate_impl_helper.h"
#include "content/public/browser/page_navigator.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_controller.h"
#include "ui/base/mojom/window_open_disposition.mojom.h"
#include "ui/base/page_transition_types.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace brave_wallet {

WalletPageHandler::WalletPageHandler(
    mojo::PendingReceiver<brave_wallet::mojom::PageHandler> receiver,
    Profile* profile,
    content::WebUIController& webui_controller)
    : profile_(profile),
      receiver_(this, std::move(receiver)),
      webui_controller_(webui_controller) {}
WalletPageHandler::~WalletPageHandler() = default;

void WalletPageHandler::ShowApprovePanelUI() {
  auto* wc = webui_controller_->web_ui()->GetWebContents();
  if (!wc) {
    return;
  }

  ::brave_wallet::ShowPanel(wc);
}

void WalletPageHandler::ShowWalletBackupUI() {
  ::brave_wallet::ShowWalletBackup();
}

void WalletPageHandler::UnlockWalletUI() {
  ::brave_wallet::UnlockWallet();
}

void WalletPageHandler::ShowOnboarding(bool is_new_wallet) {
  // Android does not render wallet landing page.
  // Therefore, users won't be able to start onboarding from WebUI.
  NOTREACHED();
}

void WalletPageHandler::OpenWalletHome() {
  // This is only used by iOS behind the `isIOS` check.
  NOTREACHED();
}

void WalletPageHandler::ScanQRCode(ScanQRCodeCallback callback) {
  // iOS/Mobile only
  NOTREACHED();
}

void WalletPageHandler::OpenTab(const GURL& url) {
  if (!url.is_valid() || !url.SchemeIsHTTPOrHTTPS()) {
    return;
  }

  auto* wc = webui_controller_->web_ui()->GetWebContents();
  if (!wc) {
    return;
  }

  content::OpenURLParams params(
      url, content::Referrer(),
      ui::mojom::WindowOpenDisposition::kNewForegroundTab,
      ui::PageTransition::PAGE_TRANSITION_LINK,
      /*is_renderer_initiated=*/false);
  // These URLs can come from websites, e.g. the block explorer of a network a
  // dApp added, so open them as a cross-site link would be: without
  // SameSite=Strict cookies.
  params.initiator_origin = url::Origin();
  wc->OpenURL(params, /*navigation_handle_callback=*/{});
}

}  // namespace brave_wallet
