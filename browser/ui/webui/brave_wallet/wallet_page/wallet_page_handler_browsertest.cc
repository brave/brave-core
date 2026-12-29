/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/webui/brave_wallet/wallet_page/wallet_page_handler.h"

#include "base/functional/bind.h"
#include "base/test/test_future.h"
#include "brave/browser/brave_wallet/brave_wallet_service_factory.h"
#include "brave/browser/ui/webui/brave_wallet/wallet_cross_site_test_base.h"
#include "brave/components/brave_wallet/browser/brave_wallet_service.h"
#include "brave/components/brave_wallet/browser/keyring_service.h"
#include "brave/components/brave_wallet/browser/test_utils.h"
#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"
#include "brave/components/brave_wallet/common/web_ui_constants.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/tab_list/tab_list_interface.h"
#include "chrome/test/base/chrome_test_utils.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "content/public/test/browser_test.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace brave_wallet {

class WalletPageHandlerBrowserTest : public WalletCrossSiteTestBase {
 public:
  void SetUpOnMainThread() override {
    ASSERT_NO_FATAL_FAILURE(WalletCrossSiteTestBase::SetUpOnMainThread());
    auto* service =
        BraveWalletServiceFactory::GetServiceForContext(GetProfile());
    ASSERT_TRUE(service);
    base::test::TestFuture<bool> restore_future;
    service->keyring_service()->RestoreWallet(kMnemonicDripCaution,
                                              kTestWalletPassword, false,
                                              restore_future.GetCallback());
    ASSERT_TRUE(restore_future.Get());
    ASSERT_TRUE(chrome_test_utils::NavigateToURL(active_contents(),
                                                 GURL(kBraveUIWalletPageURL)));
    ASSERT_TRUE(active_contents()->GetWebUI());
  }
};

// The mojom entry point used by the full-page wallet.
IN_PROC_BROWSER_TEST_F(WalletPageHandlerBrowserTest,
                       OpenCrossSiteUrl_WithholdsStrictCookies) {
  content::WebContents* wallet = active_contents();
  mojo::Remote<mojom::PageHandler> remote;
  WalletPageHandler handler(remote.BindNewPipeAndPassReceiver(), GetProfile(),
                            *wallet->GetWebUI()->GetController());

  OpenAndExpectCrossSite(
      wallet, base::BindOnce(&WalletPageHandler::OpenCrossSiteUrl,
                             base::Unretained(&handler), explorer_url_));
}

// Only http(s) is accepted; the WebUI must not open privileged or script URLs.
IN_PROC_BROWSER_TEST_F(WalletPageHandlerBrowserTest,
                       OpenCrossSiteUrl_RejectsNonHttpUrls) {
  const int tab_count = GetTabListInterface()->GetTabCount();

  mojo::Remote<mojom::PageHandler> remote;
  WalletPageHandler handler(remote.BindNewPipeAndPassReceiver(), GetProfile(),
                            *active_contents()->GetWebUI()->GetController());

  for (const char* spec :
       {"javascript:alert(1)", "chrome://settings/", "file:///etc/passwd",
        "data:text/html,hi", "about:blank", "not a url"}) {
    handler.OpenCrossSiteUrl(GURL(spec));
  }
  EXPECT_EQ(tab_count, GetTabListInterface()->GetTabCount());
}

}  // namespace brave_wallet
