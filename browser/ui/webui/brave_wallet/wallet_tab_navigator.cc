/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/webui/brave_wallet/wallet_tab_navigator.h"

#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/webui/webui_embedding_context.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/common/referrer.h"
#include "ui/base/mojom/window_open_disposition.mojom.h"
#include "ui/base/page_transition_types.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace brave_wallet {

void OpenTabWithWalletInitiator(content::WebContents* source, const GURL& url) {
  if (!source || !url.is_valid() || !url.SchemeIsHTTPOrHTTPS()) {
    return;
  }

  auto* browser = webui::GetBrowserWindowInterface(source);
  if (!browser) {
    return;
  }

  // Do not OpenURL the panel WebContents: its host drops the navigation.
  NavigateParams params(browser, url, ui::PAGE_TRANSITION_LINK);
  params.disposition = ui::mojom::WindowOpenDisposition::kNewForegroundTab;
  // The link belongs to the wallet panel, not the active tab's group.
  params.tabstrip_add_types |= AddTabTypes::ADD_FORCE_INDEX;
  params.referrer = content::Referrer();
  params.initiator_origin =
      source->GetPrimaryMainFrame()->GetLastCommittedOrigin();
  params.is_renderer_initiated = true;
  Navigate(&params);
}

}  // namespace brave_wallet
