/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/webui/brave_wallet/wallet_tab_navigator.h"

#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/webui/webui_embedding_context.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/common/referrer.h"
#include "ui/base/mojom/window_open_disposition.mojom.h"
#include "ui/base/page_transition_types.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace brave_wallet {

namespace {

BrowserWindowInterface* BrowserForWalletContents(
    content::WebContents* web_contents) {
  if (BrowserWindowInterface* browser =
          webui::GetBrowserWindowInterface(web_contents)) {
    return browser;
  }
  // The full-page wallet is a tab. The panel is not, but its embedding tab
  // still names the window.
  if (tabs::TabInterface* tab = webui::GetTabInterface(web_contents)) {
    return tab->GetBrowserWindowInterface();
  }
  return nullptr;
}

}  // namespace

void OpenTabWithWalletInitiator(content::WebContents* source,
                                const GURL& url) {
  if (!source || !url.is_valid() || !url.SchemeIsHTTPOrHTTPS()) {
    return;
  }

  BrowserWindowInterface* browser = BrowserForWalletContents(source);
  if (!browser) {
    return;
  }

  // Do not OpenURL the panel WebContents: its host drops the navigation.
  NavigateParams params(browser, url, ui::PAGE_TRANSITION_LINK);
  params.disposition = ui::mojom::WindowOpenDisposition::kNewForegroundTab;
  params.referrer = content::Referrer();
  params.initiator_origin =
      source->GetPrimaryMainFrame()->GetLastCommittedOrigin();
  params.is_renderer_initiated = true;
  Navigate(&params);
}

}  // namespace brave_wallet
