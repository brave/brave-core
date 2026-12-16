/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_UI_WEBUI_BRAVE_WALLET_WALLET_TAB_NAVIGATOR_H_
#define BRAVE_BROWSER_UI_WEBUI_BRAVE_WALLET_WALLET_TAB_NAVIGATOR_H_

class GURL;

namespace content {
class WebContents;
}  // namespace content

namespace brave_wallet {

// Opens `url` in a new foreground tab initiated by `source` (the wallet
// WebUI). An https explorer is then cross-site, so SameSite=Strict cookies
// are withheld and Sec-Fetch-Site is cross-site.
void OpenTabWithWalletInitiator(content::WebContents* source, const GURL& url);

}  // namespace brave_wallet

#endif  // BRAVE_BROWSER_UI_WEBUI_BRAVE_WALLET_WALLET_TAB_NAVIGATOR_H_
