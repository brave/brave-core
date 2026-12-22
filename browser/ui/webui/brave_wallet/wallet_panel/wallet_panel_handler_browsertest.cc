// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "brave/browser/ui/webui/brave_wallet/wallet_panel/wallet_panel_handler.h"

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/test/run_until.h"
#include "base/test/test_future.h"
#include "brave/browser/brave_wallet/brave_wallet_service_factory.h"
#include "brave/browser/brave_wallet/brave_wallet_tab_helper.h"
#include "brave/browser/ui/webui/brave_wallet/wallet_cross_site_test_base.h"
#include "brave/browser/ui/webui/brave_wallet/wallet_panel/wallet_panel_ui.h"
#include "brave/components/brave_wallet/browser/brave_wallet_service.h"
#include "brave/components/brave_wallet/browser/keyring_service.h"
#include "brave/components/brave_wallet/browser/test_utils.h"
#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"
#include "brave/components/brave_wallet/common/common_utils.h"
#include "brave/components/brave_wallet/common/web_ui_constants.h"
#include "brave/components/permissions/contexts/brave_wallet_permission_context.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/webui/webui_embedding_context.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/permissions/test/permission_request_observer.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace {

constexpr char kTestEthAccount[] = "0xaf5Ad1E10926C0Ee4af4eDAC61DD60E853753f8A";

// Remembers what the panel told the WebUI about other windows covering it.
class FakePanelHandlerObserver
    : public brave_wallet::mojom::PanelHandlerObserver {
 public:
  mojo::PendingRemote<brave_wallet::mojom::PanelHandlerObserver>
  BindNewPipeAndPassRemote() {
    return receiver_.BindNewPipeAndPassRemote();
  }

  const std::vector<bool>& occluded_changes() const {
    return occluded_changes_;
  }

  // brave_wallet::mojom::PanelHandlerObserver:
  void OnActivePanelOriginChanged(
      brave_wallet::mojom::OriginInfoPtr origin_info) override {}
  void OnOccludedChanged(bool occluded) override {
    occluded_changes_.push_back(occluded);
  }

 private:
  std::vector<bool> occluded_changes_;
  mojo::Receiver<brave_wallet::mojom::PanelHandlerObserver> receiver_{this};
};

}  // namespace

// The panel names one origin and every control on it must act on that same
// origin. These tests pin that down while a cross-origin subframe holds the
// browser's frame focus.
class WalletPanelHandlerBrowserTest : public InProcessBrowserTest {
 public:
  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    host_resolver()->AddRule("*", "127.0.0.1");
    embedded_test_server()->ServeFilesFromSourceDirectory(
        GetChromeTestDataDir());
    ASSERT_TRUE(embedded_test_server()->Start());

    main_frame_url_ = embedded_test_server()->GetURL("a.test", "/iframe.html");
    subframe_url_ = embedded_test_server()->GetURL("b.test", "/title1.html");
  }

  void TearDownOnMainThread() override {
    subframe_ = nullptr;
    InProcessBrowserTest::TearDownOnMainThread();
  }

  content::WebContents* web_contents() {
    return browser()->tab_strip_model()->GetActiveWebContents();
  }

  content::RenderFrameHost* main_frame() {
    return web_contents()->GetPrimaryMainFrame();
  }

  content::RenderFrameHost* subframe() { return subframe_; }

  // Loads a.test embedding a cross-origin b.test iframe and moves the browser's
  // frame focus into that iframe, which is the precondition the attack relies
  // on. Call via ASSERT_NO_FATAL_FAILURE.
  void LoadPageAndFocusSubframe() {
    subframe_ = nullptr;
    ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), main_frame_url_));
    ASSERT_TRUE(
        content::NavigateIframeToURL(web_contents(), "test", subframe_url_));

    subframe_ = content::ChildFrameAt(main_frame(), 0);
    ASSERT_TRUE(subframe_);
    ASSERT_EQ(url::Origin::Create(subframe_url_),
              subframe_->GetLastCommittedOrigin());
    ASSERT_NE(main_frame()->GetLastCommittedOrigin(),
              subframe_->GetLastCommittedOrigin());

    // Focusing an element inside the subframe makes it the browser's focused
    // frame, via RenderFrameHostImpl::DidFocusFrame. That is a renderer to
    // browser message, so wait for the browser side state to catch up.
    ASSERT_TRUE(content::ExecJs(subframe_, R"(
        const input = document.createElement('input');
        document.body.appendChild(input);
        input.focus();
    )"));
    ASSERT_TRUE(base::test::RunUntil(
        [&] { return web_contents()->GetFocusedFrame() == subframe_.get(); }));
  }

  // The origin the panel puts on screen for this tab.
  std::string GetDisplayedOriginSpec() {
    return main_frame()->GetLastCommittedOrigin().Serialize();
  }

  // RequestPermission, ConnectToSite and GetPendingPermissionRequest never
  // touch the WebUI controller, so the panel does not need to be instantiated
  // to drive them.
  std::unique_ptr<WalletPanelHandler> CreateHandler() {
    return std::make_unique<WalletPanelHandler>(
        handler_remote_.BindNewPipeAndPassReceiver(),
        /*webui_controller=*/nullptr, web_contents());
  }

  brave_wallet::KeyringService* keyring_service() {
    return brave_wallet::BraveWalletServiceFactory::GetServiceForContext(
               browser()->GetProfile())
        ->keyring_service();
  }

 protected:
  GURL main_frame_url_;
  GURL subframe_url_;

 private:
  raw_ptr<content::RenderFrameHost> subframe_ = nullptr;
  mojo::Remote<brave_wallet::mojom::PanelHandler> handler_remote_;
};

// Connecting from the panel must grant to the origin the panel displays, even
// though a cross-origin subframe holds the frame focus.
IN_PROC_BROWSER_TEST_F(
    WalletPanelHandlerBrowserTest,
    RequestPermission_GrantsToDisplayedOriginWhileSubframeIsFocused) {
  ASSERT_NO_FATAL_FAILURE(LoadPageAndFocusSubframe());

  const url::Origin displayed_origin = url::Origin::Create(main_frame_url_);
  const url::Origin focused_origin = url::Origin::Create(subframe_url_);
  ASSERT_EQ(displayed_origin.Serialize(), GetDisplayedOriginSpec());

  auto handler = CreateHandler();

  auto account_id = brave_wallet::MakeAccountId(
      brave_wallet::mojom::CoinType::ETH,
      brave_wallet::mojom::KeyringId::kDefault,
      brave_wallet::mojom::AccountKind::kDerived, kTestEthAccount);

  permissions::PermissionRequestObserver prompt_observer(web_contents());
  base::test::TestFuture<bool> granted;
  handler->RequestPermission(account_id.Clone(), granted.GetCallback());
  prompt_observer.Wait();
  ASSERT_TRUE(prompt_observer.request_shown());

  std::vector<brave_wallet::mojom::AccountIdPtr> accounts;
  accounts.push_back(account_id.Clone());
  handler->ConnectToSite(
      std::move(accounts),
      brave_wallet::mojom::PermissionLifetimeOption::kForever);
  EXPECT_TRUE(granted.Get());

  auto* context = browser()->GetProfile();
  EXPECT_TRUE(permissions::BraveWalletPermissionContext::HasPermission(
      context, displayed_origin, account_id))
      << "the panel named " << displayed_origin << " but did not grant to it";
  EXPECT_FALSE(permissions::BraveWalletPermissionContext::HasPermission(
      context, focused_origin, account_id))
      << "granted to focused subframe " << focused_origin
      << ", an origin the panel never named";
}

// The panel opens with its default URL and learns about a pending request from
// the handler, so there is nothing to report without one.
IN_PROC_BROWSER_TEST_F(WalletPanelHandlerBrowserTest,
                       GetPendingPermissionRequest_NullWithoutRequest) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), main_frame_url_));

  auto handler = CreateHandler();

  base::test::TestFuture<brave_wallet::mojom::PendingPermissionRequestPtr>
      pending_request;
  handler->GetPendingPermissionRequest(pending_request.GetCallback());
  EXPECT_TRUE(pending_request.Take().is_null());
}

// The pending request names the origin and the wallet accounts that the panel
// asks the user to connect.
IN_PROC_BROWSER_TEST_F(WalletPanelHandlerBrowserTest,
                       GetPendingPermissionRequest_DescribesPendingRequest) {
  ASSERT_NO_FATAL_FAILURE(LoadPageAndFocusSubframe());

  base::test::TestFuture<bool> restore_future;
  keyring_service()->RestoreWallet(brave_wallet::kMnemonicDripCaution,
                                   brave_wallet::kTestWalletPassword, false,
                                   restore_future.GetCallback());
  ASSERT_TRUE(restore_future.Get());
  auto account =
      brave_wallet::AccountUtils(keyring_service()).EnsureEthAccount(0);

  auto handler = CreateHandler();

  permissions::PermissionRequestObserver prompt_observer(web_contents());
  base::test::TestFuture<bool> granted;
  handler->RequestPermission(account->account_id.Clone(),
                             granted.GetCallback());
  prompt_observer.Wait();
  ASSERT_TRUE(prompt_observer.request_shown());

  base::test::TestFuture<brave_wallet::mojom::PendingPermissionRequestPtr>
      pending_request;
  handler->GetPendingPermissionRequest(pending_request.GetCallback());
  auto request = pending_request.Take();
  ASSERT_TRUE(request);
  EXPECT_EQ(request->origin_info->origin_spec, GetDisplayedOriginSpec());
  ASSERT_EQ(request->accounts.size(), 1u);
  EXPECT_EQ(request->accounts[0], account->account_id);

  handler->CancelConnectToSite();
  EXPECT_FALSE(granted.Get());
}

// A request for an account the wallet doesn't have is not offered to the user.
IN_PROC_BROWSER_TEST_F(WalletPanelHandlerBrowserTest,
                       GetPendingPermissionRequest_NullForUnknownAccount) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), main_frame_url_));

  auto handler = CreateHandler();

  permissions::PermissionRequestObserver prompt_observer(web_contents());
  base::test::TestFuture<bool> granted;
  handler->RequestPermission(
      brave_wallet::MakeAccountId(brave_wallet::mojom::CoinType::ETH,
                                  brave_wallet::mojom::KeyringId::kDefault,
                                  brave_wallet::mojom::AccountKind::kDerived,
                                  kTestEthAccount),
      granted.GetCallback());
  prompt_observer.Wait();
  ASSERT_TRUE(prompt_observer.request_shown());

  base::test::TestFuture<brave_wallet::mojom::PendingPermissionRequestPtr>
      pending_request;
  handler->GetPendingPermissionRequest(pending_request.GetCallback());
  EXPECT_TRUE(pending_request.Take().is_null());

  handler->CancelConnectToSite();
  EXPECT_FALSE(granted.Get());
}

class WalletPanelHandlerOpenCrossSiteUrlBrowserTest
    : public brave_wallet::WalletCrossSiteTestBase {};

// The panel WebContents is not a tab; OpenCrossSiteUrl still opens a new
// foreground tab with the wallet origin as initiator.
IN_PROC_BROWSER_TEST_F(WalletPanelHandlerOpenCrossSiteUrlBrowserTest,
                       OpenCrossSiteUrl_WithholdsStrictCookies) {
  std::unique_ptr<content::WebContents> panel = content::WebContents::Create(
      content::WebContents::CreateParams(browser()->GetProfile()));
  webui::SetBrowserWindowInterface(panel.get(), browser());
  ASSERT_TRUE(
      content::NavigateToURL(panel.get(), GURL(kBraveUIWalletPanelURL)));
  ASSERT_TRUE(panel->GetWebUI());
  auto* panel_ui = panel->GetWebUI()->GetController()->GetAs<WalletPanelUI>();
  ASSERT_TRUE(panel_ui);

  mojo::Remote<brave_wallet::mojom::PanelHandler> remote;
  WalletPanelHandler handler(remote.BindNewPipeAndPassReceiver(), panel_ui,
                             active_contents());

  OpenAndExpectCrossSite(
      panel.get(), base::BindOnce(&WalletPanelHandler::OpenCrossSiteUrl,
                                  base::Unretained(&handler), explorer_url_));

  webui::SetBrowserWindowInterface(panel.get(), nullptr);
}

// Without a WebUI controller there is nothing to open from.
IN_PROC_BROWSER_TEST_F(WalletPanelHandlerOpenCrossSiteUrlBrowserTest,
                       OpenCrossSiteUrl_NoControllerOpensNothing) {
  const int tab_count = browser()->tab_strip_model()->count();

  mojo::Remote<brave_wallet::mojom::PanelHandler> remote;
  WalletPanelHandler handler(remote.BindNewPipeAndPassReceiver(),
                             /*webui_controller=*/nullptr, active_contents());
  handler.OpenCrossSiteUrl(explorer_url_);
  EXPECT_EQ(tab_count, browser()->tab_strip_model()->count());
}

// What an observer is told first is how things stand when it starts
// listening. There is nothing to be covered when there is no panel to ask, so
// it does not claim it is.
IN_PROC_BROWSER_TEST_F(WalletPanelHandlerBrowserTest,
                       AddObserver_StartsWithNotOccludedWithoutAPanel) {
  auto handler = CreateHandler();
  FakePanelHandlerObserver observer;

  handler->AddObserver(observer.BindNewPipeAndPassRemote());

  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !observer.occluded_changes().empty(); }));
  EXPECT_THAT(observer.occluded_changes(), testing::ElementsAre(false));
}

// The WebUI hears about every change after that, in order, whichever
// observers it set up.
IN_PROC_BROWSER_TEST_F(WalletPanelHandlerBrowserTest,
                       OccludedChanged_ReachesEveryObserver) {
  auto handler = CreateHandler();
  FakePanelHandlerObserver first;
  FakePanelHandlerObserver second;
  handler->AddObserver(first.BindNewPipeAndPassRemote());
  handler->AddObserver(second.BindNewPipeAndPassRemote());

  handler->OnOccludedChanged(true);
  handler->OnOccludedChanged(false);
  handler->OnOccludedChanged(true);

  // The first of each is the state when it was added.
  ASSERT_TRUE(base::test::RunUntil([&] {
    return first.occluded_changes().size() == 4u &&
           second.occluded_changes().size() == 4u;
  }));
  EXPECT_THAT(first.occluded_changes(),
              testing::ElementsAre(false, true, false, true));
  EXPECT_THAT(second.occluded_changes(),
              testing::ElementsAre(false, true, false, true));
}

// An observer added later does not get what came before it, only how things
// stand.
IN_PROC_BROWSER_TEST_F(WalletPanelHandlerBrowserTest,
                       OccludedChanged_DoesNotReplayOnALaterObserver) {
  auto handler = CreateHandler();
  FakePanelHandlerObserver early;
  handler->AddObserver(early.BindNewPipeAndPassRemote());
  handler->OnOccludedChanged(true);
  handler->OnOccludedChanged(false);

  FakePanelHandlerObserver late;
  handler->AddObserver(late.BindNewPipeAndPassRemote());

  ASSERT_TRUE(base::test::RunUntil([&] {
    return early.occluded_changes().size() == 3u &&
           !late.occluded_changes().empty();
  }));
  EXPECT_THAT(early.occluded_changes(),
              testing::ElementsAre(false, true, false));
  EXPECT_THAT(late.occluded_changes(), testing::ElementsAre(false));
}
