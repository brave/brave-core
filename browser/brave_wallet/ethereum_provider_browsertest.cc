/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include <string>
#include <utility>
#include <vector>

#include "base/command_line.h"
#include "base/test/bind.h"
#include "base/test/test_future.h"
#include "brave/browser/brave_wallet/brave_wallet_service_factory.h"
#include "brave/browser/brave_wallet/brave_wallet_tab_helper.h"
#include "brave/components/brave_wallet/browser/blockchain_list_parser.h"
#include "brave/components/brave_wallet/browser/blockchain_registry.h"
#include "brave/components/brave_wallet/browser/brave_wallet_service.h"
#include "brave/components/brave_wallet/browser/brave_wallet_utils.h"
#include "brave/components/brave_wallet/browser/keyring_service.h"
#include "brave/components/brave_wallet/browser/test_utils.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/network_session_configurator/common/network_switches.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/content_mock_cert_verifier.h"
#include "content/public/test/test_utils.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "third_party/abseil-cpp/absl/strings/str_format.h"
#include "ui/base/mojom/window_open_disposition.mojom.h"
#include "url/gurl.h"

namespace {

std::string CheckForEventScript(std::string_view event_var) {
  return absl::StrFormat(R"(
      new Promise(resolve => {
        const timer = setInterval(function () {
          if (%s) {
            clearInterval(timer);
            resolve(true);
          }
        }, 100);
      });
    )",
                         event_var);
}

// Registers a listener, emits to it, then unregisters it. `provider_expr` is a
// JS expression for the provider to exercise.
std::string EmitterScript(std::string_view provider_expr) {
  return absl::StrFormat(R"(
      (() => {
        const provider = %s;
        let received = '';
        const listener = (arg) => { received = arg; };
        provider.on('accountsChanged', listener);
        provider.emit('accountsChanged', 'emitted');
        provider.removeListener('accountsChanged', listener);
        provider.emit('accountsChanged', 'ignored');
        return received;
      })();
    )",
                         provider_expr);
}

}  // namespace

namespace brave_wallet {

class EthereumProviderBrowserTest : public InProcessBrowserTest {
 public:
  EthereumProviderBrowserTest()
      : https_server_(net::EmbeddedTestServer::TYPE_HTTPS) {}

  ~EthereumProviderBrowserTest() override = default;

  void SetUpCommandLine(base::CommandLine* command_line) override {
    InProcessBrowserTest::SetUpCommandLine(command_line);
    mock_cert_verifier_.SetUpCommandLine(command_line);
  }

  void SetUpInProcessBrowserTestFixture() override {
    InProcessBrowserTest::SetUpInProcessBrowserTestFixture();
    mock_cert_verifier_.SetUpInProcessBrowserTestFixture();
  }

  void TearDownInProcessBrowserTestFixture() override {
    InProcessBrowserTest::TearDownInProcessBrowserTestFixture();
    mock_cert_verifier_.TearDownInProcessBrowserTestFixture();
  }

  void SetUpOnMainThread() override {
    mock_cert_verifier_.mock_cert_verifier()->set_default_result(net::OK);
    host_resolver()->AddRule("*", "127.0.0.1");

    https_server_.ServeFilesFromDirectory(BraveWalletTestDataFolder());
    https_server_.SetSSLConfig(net::EmbeddedTestServer::CERT_TEST_NAMES);
    ASSERT_TRUE(https_server()->Start());
    // Unknown contracts wait on eth_call before the panel opens. Register
    // the address so the test stays on the synchronous path.
    EnsureSuggestedTokensAreKnown();
  }

  void TearDownOnMainThread() override {
    if (restore_mainnet_token_list_) {
      BlockchainRegistry::GetInstance()->UpdateTokenList(
          GetTokenListKey(mojom::CoinType::ETH, mojom::kMainnetChainId),
          std::move(original_mainnet_tokens_));
    }
    InProcessBrowserTest::TearDownOnMainThread();
  }

  content::WebContents* web_contents() {
    return browser()->tab_strip_model()->GetActiveWebContents();
  }

  net::EmbeddedTestServer* https_server() { return &https_server_; }

  KeyringService* keyring_service() {
    return BraveWalletServiceFactory::GetServiceForContext(
               browser()->GetProfile())
        ->keyring_service();
  }

  void EnsureSuggestedTokensAreKnown() {
    auto* registry = BlockchainRegistry::GetInstance();
    bool called = false;
    registry->GetAllTokens(
        mojom::kMainnetChainId, mojom::CoinType::ETH,
        base::BindLambdaForTesting(
            [&](std::vector<mojom::BlockchainTokenPtr> tokens) {
              original_mainnet_tokens_ = std::move(tokens);
              called = true;
            }));
    ASSERT_TRUE(called);

    if (registry->GetTokenByAddress(mojom::kMainnetChainId,
                                    mojom::CoinType::ETH, kSuggestedAddress)) {
      return;
    }
    std::vector<mojom::BlockchainTokenPtr> updated;
    updated.reserve(original_mainnet_tokens_.size() + 1);
    for (const auto& token : original_mainnet_tokens_) {
      updated.push_back(token.Clone());
    }
    updated.push_back(mojom::BlockchainToken::New(
        kSuggestedAddress, "USDC", "", false, true, false, false,
        mojom::SPLTokenProgram::kUnsupported, false, false, "USDC", 6, true, "",
        "", mojom::kMainnetChainId, mojom::CoinType::ETH,
        mojom::ZCashTokenType::kNone));
    restore_mainnet_token_list_ = true;
    registry->UpdateTokenList(
        GetTokenListKey(mojom::CoinType::ETH, mojom::kMainnetChainId),
        std::move(updated));
  }

  void RestoreWallet() {
    base::test::TestFuture<bool> restore_future;
    keyring_service()->RestoreWallet(kMnemonicDripCaution, kTestWalletPassword,
                                     false, restore_future.GetCallback());
    ASSERT_TRUE(restore_future.Get());
  }

  void ReloadAndWaitForLoadStop(BrowserWindowInterface* browser) {
    chrome::Reload(browser, ui::mojom::WindowOpenDisposition::kCurrentTab);
    ASSERT_TRUE(content::WaitForLoadStop(web_contents()));
  }

 private:
  static constexpr char kSuggestedAddress[] =
      "0x6B175474E89094C44Da98b954EedeAC495271d0F";

  content::ContentMockCertVerifier mock_cert_verifier_;
  net::test_server::EmbeddedTestServer https_server_;
  bool restore_mainnet_token_list_ = false;
  std::vector<mojom::BlockchainTokenPtr> original_mainnet_tokens_;
};

IN_PROC_BROWSER_TEST_F(EthereumProviderBrowserTest, InactiveTabRequest) {
  RestoreWallet();
  GURL url = https_server()->GetURL("a.com", "/ethereum_provider.html");

  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  content::WebContents* first_tab_web_contents = web_contents();

  // Add a new tab and switch to it
  ASSERT_TRUE(AddTabAtIndex(1, url, ui::PAGE_TRANSITION_TYPED));
  ASSERT_EQ(browser()->tab_strip_model()->active_index(), 1);

  // Add an asset using the first page web contents
  ASSERT_TRUE(
      ExecJs(first_tab_web_contents,
             "wallet_watchAsset('ERC20', "
             "'0x6B175474E89094C44Da98b954EedeAC495271d0F', 'USDC', 6)"));

  auto result_first =
      EvalJs(first_tab_web_contents, CheckForEventScript("inactiveTabError"));
  EXPECT_EQ(base::Value(true), result_first);
}

// This test is flaky on MacOS CI, but mostly works locally.
#if BUILDFLAG(IS_MAC)
#define MAYBE_ActiveTabRequest DISABLED_ActiveTabRequest
#else
#define MAYBE_ActiveTabRequest ActiveTabRequest
#endif
IN_PROC_BROWSER_TEST_F(EthereumProviderBrowserTest, MAYBE_ActiveTabRequest) {
  RestoreWallet();
  GURL url = https_server()->GetURL("a.com", "/ethereum_provider.html");

  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));

  // Add a new tab and switch to it
  ASSERT_TRUE(AddTabAtIndex(1, url, ui::PAGE_TRANSITION_TYPED));
  ASSERT_EQ(browser()->tab_strip_model()->active_index(), 1);

  // Switch back to first tab
  browser()->tab_strip_model()->ActivateTabAt(0);
  ASSERT_EQ(browser()->tab_strip_model()->active_index(), 0);

  auto* tab_helper = BraveWalletTabHelper::From(
      tabs::TabInterface::MaybeGetFromContents(web_contents()));
  ASSERT_TRUE(tab_helper);
  base::test::TestFuture<void> shown;
  tab_helper->SetShowBubbleCallbackForTesting(shown.GetCallback());

  // Add an asset using the first page web contents
  ASSERT_TRUE(
      ExecJs(web_contents(),
             "wallet_watchAsset('ERC20', "
             "'0x6B175474E89094C44Da98b954EedeAC495271d0F', 'USDC', 6)"));

  // The request from the active tab is handled by showing the wallet panel.
  ASSERT_TRUE(shown.Wait());

  // The request is still pending and was not rejected as an inactive tab.
  EXPECT_EQ(base::Value(true),
            EvalJs(web_contents(), "inactiveTabError === undefined"));
}

IN_PROC_BROWSER_TEST_F(EthereumProviderBrowserTest,
                       NoCrashOnShortLivedIframes) {
  RestoreWallet();
  GURL url = https_server()->GetURL("a.com", "/short_lived_iframes.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));

  ReloadAndWaitForLoadStop(browser());
}

IN_PROC_BROWSER_TEST_F(EthereumProviderBrowserTest, EventEmitter) {
  RestoreWallet();
  GURL url = https_server()->GetURL("a.com", "/ethereum_provider.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));

  for (const std::string& provider :
       {"window.ethereum", "window.braveEthereum"}) {
    SCOPED_TRACE(provider);
    EXPECT_EQ(base::Value("emitted"),
              EvalJs(web_contents(), EmitterScript(provider)));
  }
}

}  // namespace brave_wallet
