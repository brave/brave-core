/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/browser/brave_wallet/brave_wallet_tab_helper.h"

#include <memory>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/memory/weak_ptr.h"
#include "base/test/run_until.h"
#include "base/test/test_future.h"
#include "brave/browser/brave_wallet/brave_wallet_service_factory.h"
#include "brave/components/brave_wallet/browser/brave_wallet_service.h"
#include "brave/components/brave_wallet/browser/brave_wallet_utils.h"
#include "brave/components/brave_wallet/browser/keyring_service.h"
#include "brave/components/brave_wallet/browser/test_utils.h"
#include "brave/components/brave_wallet/common/web_ui_constants.h"
#include "chrome/browser/hid/hid_chooser_context.h"
#include "chrome/browser/hid/hid_chooser_context_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/resource_coordinator/lifecycle_unit_state.mojom.h"
#include "chrome/browser/resource_coordinator/tab_lifecycle_unit_external.h"
#include "chrome/browser/resource_coordinator/tab_lifecycle_unit_source.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/dialogs/browser_dialogs.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/network_session_configurator/common/network_switches.h"
#include "components/permissions/fake_usb_chooser_controller.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/visibility.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/content_mock_cert_verifier.h"
#include "content/public/test/test_navigation_observer.h"
#include "content/public/test/web_contents_tester.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "net/dns/mock_host_resolver.h"
#include "services/device/public/cpp/test/fake_hid_manager.h"
#include "services/device/public/mojom/hid.mojom.h"
#include "ui/base/mojom/window_open_disposition.mojom.h"

namespace {

base::OnceClosure ShowChooserBubble(
    content::WebContents* contents,
    std::unique_ptr<permissions::ChooserController> controller) {
  return chrome::ShowDeviceChooserDialog(contents->GetPrimaryMainFrame(),
                                         std::move(controller));
}

base::WeakPtr<content::WebContents> ExecuteWindowOpenScript(
    content::WebContents* web_contents,
    const GURL& url) {
  base::test::TestFuture<content::WebContents*> web_contents_future;
  auto creation_subscription = content::RegisterWebContentsCreationCallback(
      web_contents_future.GetRepeatingCallback());

  EXPECT_TRUE(content::EvalJs(web_contents,
                              content::JsReplace("!!window.open($1);", url))
                  .ExtractBool());

  auto opened_web_contents = web_contents_future.Get();
  content::WaitForLoadStop(opened_web_contents);
  return opened_web_contents->GetWeakPtr();
}

base::WeakPtr<content::WebContents> OpenFromRegularPage(
    const GURL& url,
    BrowserWindowInterface* browser,
    content::WebContents* web_contents) {
  EXPECT_EQ(1, browser->tab_strip_model()->count());

  auto opened_web_contents = ExecuteWindowOpenScript(web_contents, url);

  EXPECT_EQ(2, browser->tab_strip_model()->count());

  EXPECT_EQ(opened_web_contents.get(),
            browser->tab_strip_model()->GetActiveWebContents());
  EXPECT_EQ(opened_web_contents->GetLastCommittedURL(), url);

  return opened_web_contents->GetWeakPtr();
}

base::WeakPtr<content::WebContents> OpenFromPanel(
    const GURL& url,
    content::WebContents* panel_contents,
    brave_wallet::BraveWalletTabHelper* tab_helper) {
  ui_test_utils::BrowserCreatedObserver browser_created_observer;

  auto opened_web_contents = ExecuteWindowOpenScript(panel_contents, url);

  // New browser window for popup.
  EXPECT_TRUE(browser_created_observer.Wait());

  EXPECT_EQ(opened_web_contents->GetLastCommittedURL(), url);

  return opened_web_contents;
}

}  // namespace

class BraveWalletTabHelperBrowserTest : public InProcessBrowserTest {
 public:
  BraveWalletTabHelperBrowserTest() = default;

  void SetUpInProcessBrowserTestFixture() override {
    InProcessBrowserTest::SetUpInProcessBrowserTestFixture();
    mock_cert_verifier_.SetUpInProcessBrowserTestFixture();
  }

  void TearDownInProcessBrowserTestFixture() override {
    InProcessBrowserTest::TearDownInProcessBrowserTestFixture();
    mock_cert_verifier_.TearDownInProcessBrowserTestFixture();
  }

  void SetUpOnMainThread() override {
    brave_wallet::SetDefaultEthereumWallet(
        browser()->GetProfile()->GetPrefs(),
        brave_wallet::mojom::DefaultWallet::BraveWallet);
    InProcessBrowserTest::SetUpOnMainThread();
    // The panel is opened by a dApp calling window.ethereum, which is only
    // injected once a wallet exists.
    base::test::TestFuture<bool> restore_future;
    brave_wallet::BraveWalletServiceFactory::GetServiceForContext(
        browser()->GetProfile())
        ->keyring_service()
        ->RestoreWallet(brave_wallet::kMnemonicScarePiece,
                        brave_wallet::kTestWalletPassword, false,
                        restore_future.GetCallback());
    ASSERT_TRUE(restore_future.Get());
    mock_cert_verifier_.mock_cert_verifier()->set_default_result(net::OK);
    host_resolver()->AddRule("*", "127.0.0.1");

    https_server_ = std::make_unique<net::EmbeddedTestServer>(
        net::test_server::EmbeddedTestServer::TYPE_HTTPS);
    https_server_->SetSSLConfig(net::EmbeddedTestServer::CERT_OK);

    https_server_->ServeFilesFromDirectory(
        brave_wallet::BraveWalletTestDataFolder());
    https_server_->RegisterRequestHandler(base::BindRepeating(
        &BraveWalletTabHelperBrowserTest::HandleChainRequest,
        base::Unretained(this)));

    ASSERT_TRUE(https_server_->Start());
  }

  void SetUpCommandLine(base::CommandLine* command_line) override {
    InProcessBrowserTest::SetUpCommandLine(command_line);
    mock_cert_verifier_.SetUpCommandLine(command_line);
  }

  std::unique_ptr<net::test_server::HttpResponse> HandleChainRequest(
      const net::test_server::HttpRequest& request) {
    GURL absolute_url = https_server_->GetURL(request.relative_url);
    if (absolute_url.path() != "/rpc") {
      return nullptr;
    }
    auto http_response =
        std::make_unique<net::test_server::BasicHttpResponse>();
    http_response->set_code(net::HTTP_OK);
    http_response->set_content(
        "{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":\"0xabcde\"}");
    return http_response;
  }
  GURL GetWalletEthereumChainPageURL() {
    GURL rpc = https_server()->GetURL("c.com", "/rpc");
    std::string rpc_query("rpc=" + rpc.spec());
    GURL::Replacements replacements;
    replacements.SetQueryStr(rpc_query);
    auto url =
        https_server()->GetURL("a.com", "/brave_wallet_ethereum_chain.html");
    return url.ReplaceComponents(replacements);
  }

  net::EmbeddedTestServer* https_server() { return https_server_.get(); }

 private:
  content::ContentMockCertVerifier mock_cert_verifier_;
  std::unique_ptr<net::EmbeddedTestServer> https_server_;
};

IN_PROC_BROWSER_TEST_F(BraveWalletTabHelperBrowserTest,
                       DoNotHidePanelIfRequestedHIDPermissions) {
  GURL url = GetWalletEthereumChainPageURL();
  base::RunLoop loop;
  content::WebContents* contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  auto* tab_helper = brave_wallet::BraveWalletTabHelper::From(
      tabs::TabInterface::MaybeGetFromContents(contents));
  tab_helper->SetShowBubbleCallbackForTesting(loop.QuitClosure());
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  WaitForLoadStop(contents);
  loop.Run();

  ASSERT_TRUE(tab_helper->IsShowingBubble());
  auto* panel_contents = tab_helper->GetBubbleWebContentsForTesting();
  ASSERT_TRUE(panel_contents);
  ASSERT_TRUE(content::WaitForLoadStop(panel_contents));

  device::FakeHidManager hid_manager;
  mojo::PendingRemote<device::mojom::HidManager> hid_remote;
  hid_manager.Bind(hid_remote.InitWithNewPipeAndPassReceiver());
  base::test::TestFuture<std::vector<device::mojom::HidDeviceInfoPtr>> devices;
  HidChooserContextFactory::GetForProfile(browser()->GetProfile())
      ->SetHidManagerForTesting(std::move(hid_remote), devices.GetCallback());
  ASSERT_TRUE(devices.Wait());
  hid_manager.CreateAndAddDevice("ledger_id", 0x2c97, 0x4015, "Ledger", "001",
                                 device::mojom::HidBusType::kHIDBusTypeUSB);

  ASSERT_TRUE(content::ExecJs(panel_contents,
                              content::JsReplace(R"js(
    new Promise(resolve => {
      const iframe = document.createElement('iframe');
      iframe.name = 'ledger-test';
      iframe.onload = resolve;
      iframe.allow = 'hid';
      iframe.src = $1;
      document.body.appendChild(iframe);
    })
  )js",
                                                 GURL(kUntrustedLedgerURL))));
  auto* ledger_frame = content::FrameMatchingPredicate(
      panel_contents->GetPrimaryPage(),
      base::BindRepeating(&content::FrameMatchesName, "ledger-test"));
  ASSERT_TRUE(ledger_frame);

  // Wallet uses a headless Ledger chooser. Wait for the actual request to
  // complete before checking that it left the panel open.
  EXPECT_EQ(content::EvalJs(ledger_frame, R"js(
    navigator.hid.requestDevice({filters: [{vendorId: 0x2c97}]})
        .then(devices => devices.length)
  )js"),
            1);
  ASSERT_TRUE(tab_helper->IsShowingBubble());
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  ASSERT_TRUE(
      base::test::RunUntil([&] { return !tab_helper->IsShowingBubble(); }));
}

IN_PROC_BROWSER_TEST_F(BraveWalletTabHelperBrowserTest,
                       HidePanelWhenOthersRequestedHIDPermissions) {
  GURL url = GetWalletEthereumChainPageURL();
  base::RunLoop loop;
  content::WebContents* contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  auto* tab_helper = brave_wallet::BraveWalletTabHelper::From(
      tabs::TabInterface::MaybeGetFromContents(contents));
  tab_helper->SetShowBubbleCallbackForTesting(loop.QuitClosure());
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  WaitForLoadStop(contents);
  loop.Run();

  ASSERT_TRUE(tab_helper->IsShowingBubble());
  auto close_dialog_callback = ShowChooserBubble(
      contents, std::make_unique<FakeUsbChooserController>(1));
  std::move(close_dialog_callback).Run();
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  ASSERT_TRUE(
      base::test::RunUntil([&] { return !tab_helper->IsShowingBubble(); }));
}

IN_PROC_BROWSER_TEST_F(BraveWalletTabHelperBrowserTest,
                       ClosePopupsWhenSwitchTabs) {
  auto blank_url = https_server()->GetURL("c.com", "/popup.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), blank_url));
  content::WebContents* active_contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  WaitForLoadStop(active_contents);
  auto non_panel_web_contents =
      OpenFromRegularPage(blank_url, browser(), active_contents);
  browser()->tab_strip_model()->ActivateTabAt(0);
  auto* tab_helper = brave_wallet::BraveWalletTabHelper::From(
      tabs::TabInterface::MaybeGetFromContents(active_contents));
  ASSERT_TRUE(non_panel_web_contents);
  tab_helper->ShowApproveWalletBubble();
  ASSERT_TRUE(tab_helper->IsShowingBubble());
  auto* panel_contents = tab_helper->GetBubbleWebContentsForTesting();
  ASSERT_TRUE(panel_contents);
  WaitForLoadStop(panel_contents);
  auto popup1 = OpenFromPanel(https_server()->GetURL("a.com", "/popup.html"),
                              panel_contents, tab_helper);
  auto popup2 = OpenFromPanel(https_server()->GetURL("b.com", "/popup.html"),
                              panel_contents, tab_helper);
  EXPECT_TRUE(popup1);
  EXPECT_TRUE(popup2);
  EXPECT_TRUE(tab_helper->IsShowingBubble());
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !tab_helper->IsShowingBubble() && !popup1 && !popup2; }));

  EXPECT_FALSE(popup1);
  EXPECT_FALSE(popup2);
  ASSERT_TRUE(non_panel_web_contents);
}

IN_PROC_BROWSER_TEST_F(BraveWalletTabHelperBrowserTest, ClosePopupsWithBubble) {
  auto blank_url = https_server()->GetURL("c.com", "/popup.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), blank_url));
  content::WebContents* active_contents =
      browser()->tab_strip_model()->GetActiveWebContents();
  WaitForLoadStop(active_contents);
  auto non_panel_web_contents =
      OpenFromRegularPage(blank_url, browser(), active_contents);
  browser()->tab_strip_model()->ActivateTabAt(0);
  auto* tab_helper = brave_wallet::BraveWalletTabHelper::From(
      tabs::TabInterface::MaybeGetFromContents(active_contents));
  ASSERT_TRUE(non_panel_web_contents);
  tab_helper->ShowApproveWalletBubble();
  ASSERT_TRUE(tab_helper->IsShowingBubble());
  auto* panel_contents = tab_helper->GetBubbleWebContentsForTesting();
  ASSERT_TRUE(panel_contents);
  WaitForLoadStop(panel_contents);
  auto popup1 = OpenFromPanel(https_server()->GetURL("a.com", "/popup.html"),
                              panel_contents, tab_helper);
  auto popup2 = OpenFromPanel(https_server()->GetURL("b.com", "/popup.html"),
                              panel_contents, tab_helper);
  EXPECT_TRUE(tab_helper->IsShowingBubble());
  tab_helper->CloseBubble();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !tab_helper->IsShowingBubble() && !popup1 && !popup2; }));

  ASSERT_FALSE(tab_helper->IsShowingBubble());
  ASSERT_FALSE(popup1);
  ASSERT_FALSE(popup2);
  ASSERT_TRUE(non_panel_web_contents);
}

// Discarding a tab replaces its contents, whose frames must still reach the
// tab helper's providers.
IN_PROC_BROWSER_TEST_F(BraveWalletTabHelperBrowserTest, ShowPanelAfterDiscard) {
  ASSERT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
      browser(), https_server()->GetURL("c.com", "/popup.html"),
      ui::mojom::WindowOpenDisposition::kNewBackgroundTab,
      ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
  TabStripModel* const tab_strip_model = browser()->tab_strip_model();
  const int index = tab_strip_model->count() - 1;
  tabs::TabInterface* const tab = tab_strip_model->GetTabAtIndex(index);
  auto* const tab_helper = brave_wallet::BraveWalletTabHelper::From(tab);
  ASSERT_TRUE(tab_helper);

  auto* const lifecycle_unit =
      resource_coordinator::TabLifecycleUnitSource::GetTabLifecycleUnitExternal(
          tab->GetContents());
  ASSERT_TRUE(lifecycle_unit);
  ASSERT_TRUE(
      lifecycle_unit->DiscardTab(::mojom::LifecycleUnitDiscardReason::URGENT));
  EXPECT_EQ(tab_helper, brave_wallet::BraveWalletTabHelper::From(tab));

  content::TestNavigationObserver navigation_observer(tab->GetContents());
  tab_strip_model->ActivateTabAt(index);
  tab->GetContents()->GetController().LoadIfNecessary();
  navigation_observer.Wait();
  // Wallet requests from a hidden tab are rejected, and the restored contents
  // may only report itself visible after it loads.
  ASSERT_TRUE(base::test::RunUntil([&] {
    return tab->GetContents()->GetVisibility() == content::Visibility::VISIBLE;
  }));

  base::RunLoop loop;
  tab_helper->SetShowBubbleCallbackForTesting(loop.QuitClosure());
  ASSERT_TRUE(
      ui_test_utils::NavigateToURL(browser(), GetWalletEthereumChainPageURL()));
  loop.Run();
  EXPECT_TRUE(tab_helper->IsShowingBubble());
}
