/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/ui/webui/brave_wallet/wallet_tab_navigator.h"

#include <memory>
#include <string>
#include <utility>

#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "brave/browser/ui/webui/brave_wallet/wallet_page/wallet_page_handler.h"
#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"
#include "brave/components/brave_wallet/common/web_ui_constants.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/webui/webui_embedding_context.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "ui/base/mojom/window_open_disposition.mojom.h"
#include "url/gurl.h"

namespace brave_wallet {

namespace {

constexpr char kExplorerHost[] = "a.test";
constexpr char kEchoPath[] = "/echoheader?Cookie&Sec-Fetch-Site";

}  // namespace

class WalletTabNavigatorBrowserTest : public InProcessBrowserTest {
 public:
  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    host_resolver()->AddRule("*", "127.0.0.1");
    https_server_.SetCertHostnames({kExplorerHost});
    ASSERT_TRUE(https_server_.Start());

    explorer_url_ = https_server_.GetURL(kExplorerHost, kEchoPath);
    ASSERT_TRUE(content::SetCookie(browser()->GetProfile(), explorer_url_,
                                   "strict=1; SameSite=Strict; Secure"));
    ASSERT_TRUE(content::SetCookie(browser()->GetProfile(), explorer_url_,
                                   "lax=1; SameSite=Lax; Secure"));
  }

  content::WebContents* active_contents() {
    return browser()->tab_strip_model()->GetActiveWebContents();
  }

  // Runs `open`, which must open `url` in a new tab, and returns the echoed
  // request headers of that tab.
  std::string OpenAndReadEcho(base::OnceClosure open, const GURL& url) {
    ui_test_utils::TabAddedWaiter tab_added(browser());
    std::move(open).Run();
    content::WebContents* new_tab = tab_added.Wait();
    EXPECT_TRUE(content::WaitForLoadStop(new_tab));
    EXPECT_EQ(new_tab, active_contents());
    EXPECT_EQ(url, new_tab->GetLastCommittedURL());
    return content::EvalJs(new_tab, "document.body.innerText")
        .ExtractString();
  }

  // Opens `url` via the wallet navigator.
  std::string OpenAndReadEcho(content::WebContents* source, const GURL& url) {
    return OpenAndReadEcho(
        base::BindOnce(&OpenTabWithWalletInitiator, source, url), url);
  }

 protected:
  net::EmbeddedTestServer https_server_{net::EmbeddedTestServer::TYPE_HTTPS};
  GURL explorer_url_;
};

// Baseline: a browser-initiated open (what chrome.tabs.create does) sends
// SameSite=Strict cookies. This proves the cookies are set up correctly.
IN_PROC_BROWSER_TEST_F(WalletTabNavigatorBrowserTest,
                       BrowserInitiatedOpenSendsStrictCookies) {
  ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
      browser(), explorer_url_,
      ui::mojom::WindowOpenDisposition::kNewForegroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  const std::string echo =
      content::EvalJs(active_contents(), "document.body.innerText")
          .ExtractString();
  EXPECT_NE(echo.find("strict=1"), std::string::npos) << echo;
  EXPECT_NE(echo.find("lax=1"), std::string::npos) << echo;
  EXPECT_NE(echo.find("none"), std::string::npos) << echo;
}

// The full-page wallet is a tab: the explorer load is cross-site, so Strict
// cookies are withheld while Lax cookies are still sent.
IN_PROC_BROWSER_TEST_F(WalletTabNavigatorBrowserTest,
                       FromWalletPageWithholdsStrictCookies) {
  ASSERT_TRUE(
      ui_test_utils::NavigateToURL(browser(), GURL(kBraveUIWalletPageURL)));
  content::WebContents* wallet = active_contents();
  const int tab_count = browser()->tab_strip_model()->count();

  const std::string echo = OpenAndReadEcho(wallet, explorer_url_);
  EXPECT_EQ(echo.find("strict=1"), std::string::npos) << echo;
  EXPECT_NE(echo.find("lax=1"), std::string::npos) << echo;
  EXPECT_NE(echo.find("cross-site"), std::string::npos) << echo;
  EXPECT_EQ(tab_count + 1, browser()->tab_strip_model()->count());

  content::NavigationEntry* entry =
      active_contents()->GetController().GetLastCommittedEntry();
  ASSERT_TRUE(entry);
  EXPECT_TRUE(entry->GetReferrer().url.is_empty());
}

// The mojom entry point used by the full-page wallet.
IN_PROC_BROWSER_TEST_F(WalletTabNavigatorBrowserTest,
                       PageHandlerOpenBlockExplorerUrlWithholdsStrictCookies) {
  ASSERT_TRUE(
      ui_test_utils::NavigateToURL(browser(), GURL(kBraveUIWalletPageURL)));
  content::WebContents* wallet = active_contents();
  ASSERT_TRUE(wallet->GetWebUI());

  mojo::Remote<mojom::PageHandler> remote;
  WalletPageHandler handler(remote.BindNewPipeAndPassReceiver(),
                            browser()->GetProfile(),
                            *wallet->GetWebUI()->GetController());

  const std::string echo = OpenAndReadEcho(
      base::BindOnce(&WalletPageHandler::OpenBlockExplorerUrl,
                     base::Unretained(&handler), explorer_url_),
      explorer_url_);
  EXPECT_EQ(echo.find("strict=1"), std::string::npos) << echo;
  EXPECT_NE(echo.find("lax=1"), std::string::npos) << echo;
  EXPECT_NE(echo.find("cross-site"), std::string::npos) << echo;
}

// The panel is not a tab; its browser comes from the WebUI embedding context.
IN_PROC_BROWSER_TEST_F(WalletTabNavigatorBrowserTest,
                       FromNonTabWalletWithholdsStrictCookies) {
  std::unique_ptr<content::WebContents> panel = content::WebContents::Create(
      content::WebContents::CreateParams(browser()->GetProfile()));
  webui::SetBrowserWindowInterface(panel.get(), browser());
  ASSERT_TRUE(content::NavigateToURL(panel.get(), GURL(kBraveUIWalletPageURL)));

  const std::string echo = OpenAndReadEcho(panel.get(), explorer_url_);
  EXPECT_EQ(echo.find("strict=1"), std::string::npos) << echo;
  EXPECT_NE(echo.find("lax=1"), std::string::npos) << echo;
  EXPECT_NE(echo.find("cross-site"), std::string::npos) << echo;

  webui::SetBrowserWindowInterface(panel.get(), nullptr);
}

// Without a browser to host the tab there is nothing to open.
IN_PROC_BROWSER_TEST_F(WalletTabNavigatorBrowserTest,
                       NoBrowserOpensNothing) {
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
