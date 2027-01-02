/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_BROWSER_UI_WEBUI_BRAVE_WALLET_WALLET_CROSS_SITE_TEST_BASE_H_
#define BRAVE_BROWSER_UI_WEBUI_BRAVE_WALLET_WALLET_CROSS_SITE_TEST_BASE_H_

#include "base/functional/callback_forward.h"
#include "chrome/test/base/platform_browser_test.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "url/gurl.h"

namespace content {
class WebContents;
}  // namespace content

namespace brave_wallet {

// Checks SameSite cookies and Sec-Fetch-Site on wallet explorer navigations.
class WalletCrossSiteTestBase : public PlatformBrowserTest {
 public:
  WalletCrossSiteTestBase();
  ~WalletCrossSiteTestBase() override;

  void SetUpOnMainThread() override;

  content::WebContents* active_contents();

  // Checks that `source` initiates the explorer load in a new foreground tab.
  void OpenAndExpectCrossSite(content::WebContents* source,
                              base::OnceClosure open);

 protected:
  GURL explorer_url_;

 private:
  net::EmbeddedTestServer https_server_{net::EmbeddedTestServer::TYPE_HTTPS};
};

}  // namespace brave_wallet

#endif  // BRAVE_BROWSER_UI_WEBUI_BRAVE_WALLET_WALLET_CROSS_SITE_TEST_BASE_H_
