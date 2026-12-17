/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/webui/brave_wallet/wallet_tab_navigator.h"

#include <memory>
#include <string>

#include "base/functional/bind.h"
#include "brave/browser/ui/webui/brave_wallet/wallet_cross_site_test_base.h"
#include "brave/components/brave_wallet/common/web_ui_constants.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/webui/webui_embedding_context.h"
#include "chrome/test/base/ui_test_utils.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/mojom/window_open_disposition.mojom.h"
#include "url/gurl.h"

namespace brave_wallet {

class WalletTabNavigatorBrowserTest : public WalletCrossSiteTestBase {};

// Baseline: a browser-initiated open (what chrome.tabs.create does) sends
// SameSite=Strict cookies. This proves the cookies are set up correctly.
IN_PROC_BROWSER_TEST_F(WalletTabNavigatorBrowserTest,
                       BrowserInitiatedOpenSendsStrictCookies) {
  ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
      browser(), explorer_url_,
      ui::mojom::WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  const std::string echo =
      content::EvalJs(active_contents(), "document.body.textContent")
          .ExtractString();
  EXPECT_NE(echo.find("strict=1"), std::string::npos) << echo;
  EXPECT_NE(echo.find("lax=1"), std::string::npos) << echo;
  EXPECT_TRUE(echo.ends_with("\nnone")) << echo;
}

// The full-page wallet is a tab: the explorer load is cross-site, so Strict
// cookies are withheld while Lax cookies are still sent.
IN_PROC_BROWSER_TEST_F(WalletTabNavigatorBrowserTest,
                       FromWalletPageWithholdsStrictCookies) {
  ASSERT_TRUE(
      ui_test_utils::NavigateToURL(browser(), GURL(kBraveUIWalletPageURL)));
  content::WebContents* wallet = active_contents();

  OpenAndExpectCrossSite(wallet, base::BindOnce(&OpenTabWithWalletInitiator,
                                                wallet, explorer_url_));
}

// The panel is not a tab; its browser comes from the WebUI embedding context.
IN_PROC_BROWSER_TEST_F(WalletTabNavigatorBrowserTest,
                       FromNonTabWalletWithholdsStrictCookies) {
  std::unique_ptr<content::WebContents> panel = content::WebContents::Create(
      content::WebContents::CreateParams(browser()->GetProfile()));
  webui::SetBrowserWindowInterface(panel.get(), browser());
  ASSERT_TRUE(content::NavigateToURL(panel.get(), GURL(kBraveUIWalletPageURL)));

  auto* tabs = browser()->tab_strip_model();
  tabs->AddToNewGroup({tabs->active_index()});
  OpenAndExpectCrossSite(
      panel.get(),
      base::BindOnce(&OpenTabWithWalletInitiator, panel.get(), explorer_url_));
  EXPECT_FALSE(tabs->GetTabGroupForTab(tabs->active_index()).has_value());

  webui::SetBrowserWindowInterface(panel.get(), nullptr);
}

// Without a browser to host the tab there is nothing to open.
IN_PROC_BROWSER_TEST_F(WalletTabNavigatorBrowserTest, NoBrowserOpensNothing) {
  std::unique_ptr<content::WebContents> orphan = content::WebContents::Create(
      content::WebContents::CreateParams(browser()->GetProfile()));
  const int tab_count = browser()->tab_strip_model()->count();
  OpenTabWithWalletInitiator(orphan.get(), explorer_url_);
  OpenTabWithWalletInitiator(nullptr, explorer_url_);
  EXPECT_EQ(tab_count, browser()->tab_strip_model()->count());
}

// Only http(s) is accepted; the WebUI must not open privileged or script URLs.
IN_PROC_BROWSER_TEST_F(WalletTabNavigatorBrowserTest, RejectsNonHttpUrls) {
  ASSERT_TRUE(
      ui_test_utils::NavigateToURL(browser(), GURL(kBraveUIWalletPageURL)));
  content::WebContents* wallet = active_contents();
  const int tab_count = browser()->tab_strip_model()->count();

  for (const char* spec :
       {"javascript:alert(1)", "chrome://settings/", "file:///etc/passwd",
        "data:text/html,hi", "about:blank", "not a url"}) {
    OpenTabWithWalletInitiator(wallet, GURL(spec));
  }
  EXPECT_EQ(tab_count, browser()->tab_strip_model()->count());
}

}  // namespace brave_wallet
