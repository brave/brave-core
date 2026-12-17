/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/webui/brave_wallet/wallet_page/wallet_page_handler.h"

#include <utility>

#include "content/public/browser/page_navigator.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_controller.h"
#include "ui/base/mojom/window_open_disposition.mojom.h"
#include "ui/base/page_transition_types.h"
#include "url/gurl.h"

namespace brave_wallet {

WalletPageHandler::WalletPageHandler(
    mojo::PendingReceiver<brave_wallet::mojom::PageHandler> receiver,
    Profile* profile,
    content::WebUIController& webui_controller)
    : profile_(profile),
      receiver_(this, std::move(receiver)),
      webui_controller_(webui_controller) {}

WalletPageHandler::~WalletPageHandler() = default;

void WalletPageHandler::OpenCrossSiteUrl(const GURL& url) {
  if (!url.is_valid() || !url.SchemeIsHTTPOrHTTPS()) {
    return;
  }

  auto* wc = webui_controller_->web_ui()->GetWebContents();
  if (!wc) {
    return;
  }

  // The wallet frame is the initiator, so an https target is cross-site
  // (SameSite=Strict withheld, Sec-Fetch-Site: cross-site). The
  // renderer-initiated constructor clears the user gesture; this is a tap.
  content::OpenURLParams params(
      url, content::Referrer(),
      ui::mojom::WindowOpenDisposition::kNewForegroundTab,
      ui::PageTransition::PAGE_TRANSITION_LINK,
      /*is_renderer_initiated=*/true);
  params.initiator_origin = wc->GetPrimaryMainFrame()->GetLastCommittedOrigin();
  params.user_gesture = true;
  wc->OpenURL(params, /*navigation_handle_callback=*/{});
}

}  // namespace brave_wallet
