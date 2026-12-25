/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include <optional>

#include "base/command_line.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/test/run_until.h"
#include "base/test/test_future.h"
#include "brave/browser/brave_wallet/brave_wallet_service_factory.h"
#include "brave/browser/brave_wallet/brave_wallet_tab_helper.h"
#include "brave/components/brave_wallet/browser/brave_wallet_service.h"
#include "brave/components/brave_wallet/browser/brave_wallet_utils.h"
#include "brave/components/brave_wallet/browser/json_rpc_service.h"
#include "brave/components/brave_wallet/browser/keyring_service.h"
#include "brave/components/brave_wallet/browser/permission_utils.h"
#include "brave/components/brave_wallet/browser/pref_names.h"
#include "brave/components/brave_wallet/browser/test_utils.h"
#include "brave/components/brave_wallet/browser/tx_service.h"
#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"
#include "brave/components/brave_wallet/common/hex_utils.h"
#include "brave/components/brave_wallet/common/test_utils.h"
#include "brave/components/permissions/contexts/brave_wallet_permission_context.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/grit/brave_components_strings.h"
#include "components/network_session_configurator/common/network_switches.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/content_mock_cert_verifier.h"
#include "content/public/test/test_utils.h"
#include "mojo/public/cpp/bindings/self_owned_receiver.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "third_party/abseil-cpp/absl/strings/str_format.h"
#include "ui/base/l10n/l10n_util.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace {

std::unique_ptr<net::test_server::HttpResponse> HandleRequest(
    const net::test_server::HttpRequest& request) {
  std::unique_ptr<net::test_server::BasicHttpResponse> http_response(
      new net::test_server::BasicHttpResponse());
  http_response->set_code(net::HTTP_OK);
  http_response->set_content_type("text/html");
  http_response->set_content(R"({
    "jsonrpc": "2.0",
    "id": 1,
    "result": "0x00000000000009604"
  })");
  return std::move(http_response);
}

constexpr char kSignedTransaction[] =
    "0xf8688296048525f38e9e0082960494084dcb94038af1715963f149079ce011c4b2296211"
    "80820135a0a1816813f50a34074d948e38405afca1efc3b3b656d9bf5430dc457f6a845491"
    "a001e969580492a64d11967ba507dcb5436f11795a207171cded8b363a718aed87";

}  // namespace

namespace brave_wallet {

class TestTxServiceObserver : public brave_wallet::mojom::TxServiceObserver {
 public:
  TestTxServiceObserver() = default;

  void OnNewUnapprovedTx(mojom::TransactionInfoPtr tx) override {
    new_unapproved_tx_seen_ = true;
    ASSERT_TRUE(tx->tx_data_union->is_eth_tx_data_1559());

    auto& tx_data_1559 = tx->tx_data_union->get_eth_tx_data_1559();
    if (expect_eip1559_tx_) {
      EXPECT_NE(tx_data_1559->max_fee_per_gas, "");
      EXPECT_NE(tx_data_1559->max_priority_fee_per_gas, "");
    } else {
      EXPECT_EQ(tx_data_1559->max_fee_per_gas, "");
      EXPECT_EQ(tx_data_1559->max_priority_fee_per_gas, "");
    }
  }

  void OnUnapprovedTxUpdated(mojom::TransactionInfoPtr tx) override {}

  void OnTransactionStatusChanged(mojom::TransactionInfoPtr tx) override {
    if (tx->tx_status == mojom::TransactionStatus::Rejected) {
      rejected_status_seen_ = true;
    }
  }

  void OnTxServiceReset() override {}

  void WaitForNewUnapprovedTx() {
    ASSERT_TRUE(
        base::test::RunUntil([&]() { return new_unapproved_tx_seen_; }));
    new_unapproved_tx_seen_ = false;
  }

  void WaitForRejectedStatus() {
    ASSERT_TRUE(base::test::RunUntil([&]() { return rejected_status_seen_; }));
    rejected_status_seen_ = false;
  }

  mojo::PendingRemote<brave_wallet::mojom::TxServiceObserver> GetReceiver() {
    return observer_receiver_.BindNewPipeAndPassRemote();
  }

  void SetExpectEip1559Tx(bool eip1559) { expect_eip1559_tx_ = eip1559; }
  bool expect_eip1559_tx() { return expect_eip1559_tx_; }

 private:
  mojo::Receiver<brave_wallet::mojom::TxServiceObserver> observer_receiver_{
      this};
  bool new_unapproved_tx_seen_ = false;
  bool rejected_status_seen_ = false;
  bool expect_eip1559_tx_ = false;
};

class TestJsonRpcServiceObserver : public mojom::JsonRpcServiceObserver {
 public:
  explicit TestJsonRpcServiceObserver(base::OnceClosure callback)
      : callback_(std::move(callback)) {}

  void OnAddEthereumChainRequestCompleted(const std::string& chain_id,
                                          const std::string& error) override {
    std::move(callback_).Run();
  }

  void ChainChangedEvent(const std::string& chain_id,
                         brave_wallet::mojom::CoinType coin,
                         const std::optional<::url::Origin>& origin) override {}

  ::mojo::PendingRemote<mojom::JsonRpcServiceObserver> GetReceiver() {
    return observer_receiver_.BindNewPipeAndPassRemote();
  }

  base::OnceClosure callback_;
  mojo::Receiver<mojom::JsonRpcServiceObserver> observer_receiver_{this};
};

class SendOrSignTransactionBrowserTest : public InProcessBrowserTest {
 public:
  SendOrSignTransactionBrowserTest() = default;
  ~SendOrSignTransactionBrowserTest() override = default;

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
    brave_wallet::SetDefaultEthereumWallet(
        browser()->GetProfile()->GetPrefs(),
        brave_wallet::mojom::DefaultWallet::BraveWallet);
    mock_cert_verifier_.mock_cert_verifier()->set_default_result(net::OK);
    host_resolver()->AddRule("*", "127.0.0.1");

    https_server_for_files()->ServeFilesFromDirectory(
        BraveWalletTestDataFolder());
    ASSERT_TRUE(https_server_for_files()->Start());

    json_rpc_service()->SetSkipEthChainIdValidationForTesting(true);

    tx_service()->AddObserver(observer()->GetReceiver());

    StartRPCServer(base::BindRepeating(&HandleRequest));
  }

  void StartRPCServer(
      const net::EmbeddedTestServer::HandleRequestCallback& callback) {
    https_server_for_rpc()->SetSSLConfig(net::EmbeddedTestServer::CERT_OK);
    https_server_for_rpc()->RegisterRequestHandler(callback);
    ASSERT_TRUE(https_server_for_rpc()->Start());
    SetNetworkForTesting(mojom::kPolygonMainnetChainId, std::nullopt);
  }

  content::WebContents* web_contents() {
    return browser()->tab_strip_model()->GetActiveWebContents();
  }

  BraveWalletService* brave_wallet_service() {
    return BraveWalletServiceFactory::GetServiceForContext(
        browser()->GetProfile());
  }

  KeyringService* keyring_service() {
    return brave_wallet_service()->keyring_service();
  }

  NetworkManager* network_manager() {
    return brave_wallet_service()->network_manager();
  }

  JsonRpcService* json_rpc_service() {
    return brave_wallet_service()->json_rpc_service();
  }

  TxService* tx_service() { return brave_wallet_service()->tx_service(); }

  HostContentSettingsMap* host_content_settings_map() {
    return HostContentSettingsMapFactory::GetForProfile(
        browser()->GetProfile());
  }

  net::EmbeddedTestServer* https_server_for_files() {
    return &https_server_for_files_;
  }
  net::EmbeddedTestServer* https_server_for_rpc() {
    return &https_server_for_rpc_;
  }
  TestTxServiceObserver* observer() { return &observer_; }

  void RestoreWallet() {
    base::test::TestFuture<bool> restore_future;
    keyring_service()->RestoreWallet(kMnemonicDripCaution, kTestWalletPassword,
                                     false, restore_future.GetCallback());
    ASSERT_TRUE(restore_future.Get());

    default_account_ =
        keyring_service()->GetAllAccountsSync()->accounts[0]->Clone();
    EXPECT_EQ(base::ToLowerASCII(default_account_->address),
              "0x084dcb94038af1715963f149079ce011c4b22961");
  }

  void LockWallet() { keyring_service()->Lock(); }

  void UnlockWallet() {
    base::test::TestFuture<bool> future;
    keyring_service()->Unlock(kTestWalletPassword, future.GetCallback());
    ASSERT_TRUE(future.Get());
  }

  // Waits in the page until window.ethereum.selectedAddress is `expected`
  // (the provider updates it when accountsChanged reaches the renderer).
  void ExpectSelectedAddressEventually(const std::string& expected) {
    EXPECT_EQ(
        EvalJs(web_contents(),
               content::JsReplace("waitForSelectedAddress($1)", expected)),
        expected);
  }

  // Waits in the page until window.ethereum.chainId is `expected`
  // (the provider updates it when chainChanged reaches the renderer).
  void ExpectChainIdEventually(const std::string& expected) {
    EXPECT_EQ(EvalJs(web_contents(),
                     content::JsReplace("waitForChainId($1)", expected)),
              expected);
  }

  mojom::AccountInfoPtr AddAccount(const std::string& account_name) {
    return keyring_service()->AddAccountSync(
        mojom::CoinType::ETH, mojom::KeyringId::kDefault, account_name);
  }

  void SetSelectedAccount(const mojom::AccountIdPtr& account_id) {
    base::test::TestFuture<bool> future;
    keyring_service()->SetSelectedAccount(account_id.Clone(),
                                          future.GetCallback());
    ASSERT_TRUE(future.Get());
  }

  void AddEthereumChain(const url::Origin& origin,
                        const std::string& chain_id) {
    mojom::NetworkInfo chain = GetTestNetworkInfo1(chain_id);
    chain.rpc_endpoints =
        std::vector<GURL>({https_server_for_rpc()->base_url()});
    auto error_message =
        json_rpc_service()->AddEthereumChainForOrigin(chain.Clone(), origin);
    if (!error_message.empty()) {
      return;
    }

    // Wait for OnAddEthereumChainRequestCompleted
    base::test::TestFuture<void> chain_request_completed;
    auto observer = std::make_unique<TestJsonRpcServiceObserver>(
        chain_request_completed.GetCallback());
    json_rpc_service()->AddObserver(observer->GetReceiver());
    mojo::PendingRemote<mojom::JsonRpcServiceObserver> receiver;
    mojo::MakeSelfOwnedReceiver(std::move(observer),
                                receiver.InitWithNewPipeAndPassReceiver());
    json_rpc_service()->AddEthereumChainRequestCompleted(chain_id, true);
    ASSERT_TRUE(chain_request_completed.Wait());
  }

  void CallEthereumEnable(bool is_repeat_call = false) {
    base::test::TestFuture<void> bubble_shown;
    auto* tab_helper = brave_wallet::BraveWalletTabHelper::From(
        tabs::TabInterface::MaybeGetFromContents(web_contents()));
    tab_helper->SetShowBubbleCallbackForTesting(bubble_shown.GetCallback());

    ASSERT_TRUE(ExecJs(web_contents(), "ethereumEnable()"));
    if (!is_repeat_call) {
      ASSERT_TRUE(bubble_shown.Wait());
    }

    // The bubble should be showing at this point. If it's a repeat call then
    // the bubble should already be shown from the initial call.
    ASSERT_TRUE(tab_helper->IsShowingBubble());
  }

  void UserGrantPermission(bool granted) {
    std::string expected_address = "undefined";
    if (granted) {
      permissions::BraveWalletPermissionContext::AcceptOrCancel(
          default_account()->account_id,
          mojom::PermissionLifetimeOption::kForever, web_contents());
      expected_address = base::ToLowerASCII(default_account()->address);
    } else {
      permissions::BraveWalletPermissionContext::Cancel(web_contents());
    }
    ASSERT_EQ(
        EvalJs(web_contents(),
               content::JsReplace("waitForPermissionGranted($1)", granted)),
        granted);
    // Check that window.ethereum.selectedAddress is set correctly
    ExpectSelectedAddressEventually(expected_address);
  }

  void AddEthereumPermission(const mojom::AccountIdPtr& account_id) {
    EXPECT_TRUE(permissions::BraveWalletPermissionContext::AddPermission(
        browser()->GetProfile(),
        web_contents()->GetPrimaryMainFrame()->GetLastCommittedOrigin(),
        account_id));
  }

  const mojom::AccountInfoPtr& default_account() const {
    return default_account_;
  }

  void ApproveTransaction(const std::string& chain_id,
                          const std::string& tx_meta_id) {
    base::test::TestFuture<bool, mojom::ProviderErrorUnionPtr,
                           const std::string&>
        future;
    tx_service()->ApproveTransaction(mojom::CoinType::ETH, chain_id, tx_meta_id,
                                     future.GetCallback());
    auto [success, error_union, error_message] = future.Take();
    EXPECT_TRUE(success);
    ASSERT_TRUE(error_union->is_provider_error());
    EXPECT_EQ(error_union->get_provider_error(),
              mojom::ProviderError::kSuccess);
    EXPECT_TRUE(error_message.empty());
  }

  void RejectTransaction(const std::string& chain_id,
                         const std::string& tx_meta_id) {
    base::test::TestFuture<bool> future;
    tx_service()->RejectTransaction(mojom::CoinType::ETH, chain_id, tx_meta_id,
                                    future.GetCallback());
    EXPECT_TRUE(future.Get());
    observer()->WaitForRejectedStatus();
  }

  void WaitForSendOrSignTransactionResultReady() {
    EXPECT_EQ(
        EvalJs(web_contents(), "waitForSendOrSignTransactionResultReady()"),
        true);
  }

  void TestUserApproved(
      std::optional<std::string> expected_signed_tx,
      const std::string& test_method,
      const std::string& data = "",
      bool skip_restore = false,
      const std::string& chain_id = mojom::kPolygonMainnetChainId) {
    if (!skip_restore) {
      RestoreWallet();
    }
    bool sign_only = expected_signed_tx.has_value();
    GURL url = https_server_for_files()->GetURL(
        "a.com", "/send_or_sign_transaction.html");
    ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
    EXPECT_TRUE(WaitForLoadStop(web_contents()));

    CallEthereumEnable();
    UserGrantPermission(true);
    ASSERT_TRUE(ExecJs(
        web_contents(),
        absl::StrFormat(
            "sendOrSignTransaction(%s, %s, '%s', "
            "'0x084DCb94038af1715963F149079cE011C4B22961', "
            "'0x084dcB94038af1715963f149079CE011c4b22962', '0x11', '%s');",
            sign_only ? "true" : "false",
            observer()->expect_eip1559_tx() ? "true" : "false", test_method,
            data)));
    observer()->WaitForNewUnapprovedTx();
    ASSERT_TRUE(base::test::RunUntil([&]() {
      return brave_wallet::BraveWalletTabHelper::From(
                 tabs::TabInterface::MaybeGetFromContents(web_contents()))
          ->IsShowingBubble();
    }));

    auto infos = GetAllTransactionInfo(chain_id);
    ASSERT_EQ(1UL, infos.size());
    EXPECT_EQ(default_account()->account_id, infos[0]->from_account_id);
    EXPECT_EQ(mojom::TransactionStatus::Unapproved, infos[0]->tx_status);
    EXPECT_EQ(MakeDappOriginInfo(https_server_for_files()->GetOrigin("a.com")),
              infos[0]->dapp_origin_info);
    ASSERT_TRUE(infos[0]->tx_data_union->is_eth_tx_data_1559());
    EXPECT_TRUE(infos[0]
                    ->tx_data_union->get_eth_tx_data_1559()
                    ->base_data->nonce.empty());

    ApproveTransaction(chain_id, infos[0]->id);

    infos = GetAllTransactionInfo(chain_id);
    ASSERT_EQ(1UL, infos.size());
    EXPECT_EQ(default_account()->account_id, infos[0]->from_account_id);
    if (sign_only) {
      EXPECT_EQ(mojom::TransactionStatus::Signed, infos[0]->tx_status);
    } else {
      EXPECT_EQ(mojom::TransactionStatus::Submitted, infos[0]->tx_status);
    }
    EXPECT_FALSE(infos[0]->tx_hash.empty());
    ASSERT_TRUE(infos[0]->tx_data_union->is_eth_tx_data_1559());
    EXPECT_EQ(infos[0]->tx_data_union->get_eth_tx_data_1559()->base_data->nonce,
              "0x9604");

    WaitForSendOrSignTransactionResultReady();
    if (sign_only) {
      EXPECT_EQ(EvalJs(web_contents(), "getSendOrSignTransactionResult()")
                    .ExtractString(),
                *expected_signed_tx);
      EXPECT_EQ(tx_service()->GetEthSignedTransaction(infos[0]->id),
                expected_signed_tx);
    } else {
      EXPECT_EQ(EvalJs(web_contents(), "getSendOrSignTransactionResult()")
                    .ExtractString(),
                "0x00000000000009604");
    }
  }

  void TestUserRejected(
      bool sign_only,
      const std::string& test_method,
      const std::string& chain_id = mojom::kPolygonMainnetChainId) {
    RestoreWallet();
    GURL url = https_server_for_files()->GetURL(
        "a.com", "/send_or_sign_transaction.html");
    ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
    EXPECT_TRUE(WaitForLoadStop(web_contents()));

    CallEthereumEnable();
    UserGrantPermission(true);

    ASSERT_TRUE(
        ExecJs(web_contents(),
               absl::StrFormat(
                   "sendOrSignTransaction(%s, false, '%s', "
                   "'0x084DCb94038af1715963F149079cE011C4B22961', "
                   "'0x084dcB94038af1715963f149079CE011c4b22962', '0x11');",
                   sign_only ? "true" : "false", test_method)));
    observer()->WaitForNewUnapprovedTx();

    ASSERT_TRUE(base::test::RunUntil([&]() {
      return brave_wallet::BraveWalletTabHelper::From(
                 tabs::TabInterface::MaybeGetFromContents(web_contents()))
          ->IsShowingBubble();
    }));

    auto infos = GetAllTransactionInfo(chain_id);

    ASSERT_EQ(1UL, infos.size());
    EXPECT_EQ(default_account()->account_id, infos[0]->from_account_id);
    EXPECT_EQ(mojom::TransactionStatus::Unapproved, infos[0]->tx_status);
    EXPECT_EQ(MakeDappOriginInfo(https_server_for_files()->GetOrigin("a.com")),
              infos[0]->dapp_origin_info);
    ASSERT_TRUE(infos[0]->tx_data_union->is_eth_tx_data_1559());
    EXPECT_TRUE(infos[0]
                    ->tx_data_union->get_eth_tx_data_1559()
                    ->base_data->nonce.empty());

    RejectTransaction(mojom::kPolygonMainnetChainId, infos[0]->id);

    infos = GetAllTransactionInfo(chain_id);
    ASSERT_EQ(1UL, infos.size());
    EXPECT_EQ(default_account()->account_id, infos[0]->from_account_id);
    EXPECT_EQ(mojom::TransactionStatus::Rejected, infos[0]->tx_status);
    EXPECT_TRUE(infos[0]->tx_hash.empty());
    ASSERT_TRUE(infos[0]->tx_data_union->is_eth_tx_data_1559());
    EXPECT_TRUE(infos[0]
                    ->tx_data_union->get_eth_tx_data_1559()
                    ->base_data->nonce.empty());

    WaitForSendOrSignTransactionResultReady();
    EXPECT_EQ(EvalJs(web_contents(), "getSendOrSignTransactionError()")
                  .ExtractString(),
              l10n_util::GetStringUTF8(
                  IDS_WALLET_ETH_SEND_TRANSACTION_USER_REJECTED));
  }

  std::vector<mojom::TransactionInfoPtr> GetAllTransactionInfo(
      const std::string& chain_id) {
    base::test::TestFuture<std::vector<mojom::TransactionInfoPtr>> future;
    tx_service()->GetAllTransactionInfo(mojom::CoinType::ETH, chain_id,
                                        default_account()->account_id.Clone(),
                                        future.GetCallback());
    return future.Take();
  }

  void TestSendTransactionError(bool sign_only,
                                const std::string& test_method) {
    RestoreWallet();
    GURL url = https_server_for_files()->GetURL(
        "a.com", "/send_or_sign_transaction.html");
    ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
    EXPECT_TRUE(WaitForLoadStop(web_contents()));

    CallEthereumEnable();
    UserGrantPermission(true);
    ASSERT_TRUE(ExecJs(
        web_contents(),
        absl::StrFormat("sendOrSignTransaction(%s, false, '%s', "
                        "'0x084dcB94038af1715963f149079CE011c4b22962', "
                        "'0x084dcB94038af1715963f149079CE011c4b22962', '0x11', "
                        "'invalid');",
                        sign_only ? "true" : "false", test_method)));

    WaitForSendOrSignTransactionResultReady();
    EXPECT_EQ(EvalJs(web_contents(), "getSendOrSignTransactionError()")
                  .ExtractString(),
              "Internal JSON-RPC error");
  }

  void SetNetworkForTesting(const std::string& chain_id,
                            const std::optional<::url::Origin>& origin,
                            bool skip_rpc_url_override = false) {
    mojom::NetworkInfoPtr chain;
    ASSERT_TRUE(
        json_rpc_service()->SetNetwork(chain_id, mojom::CoinType::ETH, origin));
    base::test::TestFuture<mojom::NetworkInfoPtr> network_future;
    json_rpc_service()->GetNetwork(mojom::CoinType::ETH, origin,
                                   network_future.GetCallback());
    chain = network_future.Take();
    if (chain && !skip_rpc_url_override) {
      browser()->GetProfile()->GetPrefs()->ClearPref(
          kBraveWalletCustomNetworks);
      chain->rpc_endpoints =
          std::vector<GURL>({https_server_for_rpc()->base_url()});
      base::test::TestFuture<const std::string&, mojom::ProviderError,
                             const std::string&>
          add_chain_future;
      json_rpc_service()->AddChain(std::move(chain),
                                   add_chain_future.GetCallback());
      auto [chain_id_out, error, error_message] = add_chain_future.Take();
      ASSERT_EQ(chain_id_out, chain_id);
      ASSERT_EQ(error, mojom::ProviderError::kSuccess);
      ASSERT_TRUE(error_message.empty());
    }
  }

  std::string chain_id(const std::optional<::url::Origin>& origin) {
    return json_rpc_service()->GetChainIdSync(mojom::CoinType::ETH, origin);
  }

 protected:
  mojom::AccountInfoPtr default_account_;

 private:
  content::ContentMockCertVerifier mock_cert_verifier_;
  TestTxServiceObserver observer_;
  net::test_server::EmbeddedTestServer https_server_for_files_{
      net::EmbeddedTestServer::TYPE_HTTPS};
  net::test_server::EmbeddedTestServer https_server_for_rpc_{
      net::EmbeddedTestServer::TYPE_HTTPS};
};

IN_PROC_BROWSER_TEST_F(SendOrSignTransactionBrowserTest,
                       UserApprovedRequestSend) {
  TestUserApproved(std::nullopt, "request");
}

IN_PROC_BROWSER_TEST_F(SendOrSignTransactionBrowserTest, UserApprovedSend1) {
  TestUserApproved(std::nullopt, "send1");
}

IN_PROC_BROWSER_TEST_F(SendOrSignTransactionBrowserTest, UserApprovedSend2) {
  TestUserApproved(std::nullopt, "send2");
}

IN_PROC_BROWSER_TEST_F(SendOrSignTransactionBrowserTest,
                       UserApprovedSendAsync) {
  TestUserApproved(std::nullopt, "sendAsync");
}

IN_PROC_BROWSER_TEST_F(SendOrSignTransactionBrowserTest,
                       UserApprovedRequestData0x) {
  TestUserApproved(std::nullopt, "request", "0x");
}

IN_PROC_BROWSER_TEST_F(SendOrSignTransactionBrowserTest,
                       UserApprovedSend1Data0x) {
  TestUserApproved(std::nullopt, "send1", "0x1");
}

IN_PROC_BROWSER_TEST_F(SendOrSignTransactionBrowserTest,
                       UserApprovedSend2Data0x) {
  TestUserApproved(std::nullopt, "send2", "0x11");
}

IN_PROC_BROWSER_TEST_F(SendOrSignTransactionBrowserTest,
                       UserApprovedSendAsyncData0x) {
  TestUserApproved(std::nullopt, "sendAsync", "0x");
}

IN_PROC_BROWSER_TEST_F(SendOrSignTransactionBrowserTest, UserRejectedRequest) {
  TestUserRejected(false, "request");
}

IN_PROC_BROWSER_TEST_F(SendOrSignTransactionBrowserTest, UserRejectedSend1) {
  TestUserRejected(false, "send1");
}

IN_PROC_BROWSER_TEST_F(SendOrSignTransactionBrowserTest, UserRejectedSend2) {
  TestUserRejected(false, "send2");
}

IN_PROC_BROWSER_TEST_F(SendOrSignTransactionBrowserTest,
                       UserRejectedSendAsync) {
  TestUserRejected(false, "sendAsync");
}

IN_PROC_BROWSER_TEST_F(SendOrSignTransactionBrowserTest,
                       SendTransactionErrorRequest) {
  TestSendTransactionError(false, "request");
}

IN_PROC_BROWSER_TEST_F(SendOrSignTransactionBrowserTest,
                       SendTransactionErrorSend1) {
  TestSendTransactionError(false, "send1");
}

IN_PROC_BROWSER_TEST_F(SendOrSignTransactionBrowserTest,
                       SendTransactionErrorSend2) {
  TestSendTransactionError(false, "send2");
}

IN_PROC_BROWSER_TEST_F(SendOrSignTransactionBrowserTest,
                       SendTransactionErrorSendAsync) {
  TestSendTransactionError(false, "sendAsync");
}

IN_PROC_BROWSER_TEST_F(SendOrSignTransactionBrowserTest,
                       UserApprovedRequestSign) {
  TestUserApproved(kSignedTransaction, "request");
}

IN_PROC_BROWSER_TEST_F(SendOrSignTransactionBrowserTest,
                       UserApprovedSend1Sign) {
  TestUserApproved(kSignedTransaction, "send1");
}

IN_PROC_BROWSER_TEST_F(SendOrSignTransactionBrowserTest,
                       UserApprovedSend2Sign) {
  TestUserApproved(kSignedTransaction, "send2");
}

IN_PROC_BROWSER_TEST_F(SendOrSignTransactionBrowserTest,
                       UserApprovedSendAsyncSign) {
  TestUserApproved(kSignedTransaction, "sendAsync");
}

IN_PROC_BROWSER_TEST_F(SendOrSignTransactionBrowserTest,
                       UserApprovedRequestData0xSign) {
  TestUserApproved(kSignedTransaction, "request", "0x");
}

IN_PROC_BROWSER_TEST_F(SendOrSignTransactionBrowserTest,
                       UserApprovedSend1Data0xSign) {
  TestUserApproved(
      "0xf8688296048525f38e9e0082960494084dcb94038af1715963f149079ce011c4b22962"
      "1101820136a0a05ea78a4bb565339f7c51a3d0c5526f9ffb1f9c3996054231f18300dc94"
      "aa4da046426e4cc0948ebe5f99aa48d2f7eb6f5e76cdf968fd8758b270cf9ebb5dd651",
      "send1", "0x1");
}

IN_PROC_BROWSER_TEST_F(SendOrSignTransactionBrowserTest,
                       UserApprovedSend2Data0xSign) {
  TestUserApproved(
      "0xf8688296048525f38e9e0082960494084dcb94038af1715963f149079ce011c4b22962"
      "1111820135a03af5edf4bfb8a376bf4cf70847a627e4ae37adbd370ad0d9cad1204c1904"
      "636da00e71b124873cd1c70c08c5746af102d994a1fb2dda9926a1e38d6d27ddcb7046",
      "send2", "0x11");
}

IN_PROC_BROWSER_TEST_F(SendOrSignTransactionBrowserTest,
                       UserApprovedSendAsyncData0xSign) {
  TestUserApproved(kSignedTransaction, "sendAsync", "0x");
}

IN_PROC_BROWSER_TEST_F(SendOrSignTransactionBrowserTest,
                       UserRejectedRequestSign) {
  TestUserRejected(true, "request");
}

IN_PROC_BROWSER_TEST_F(SendOrSignTransactionBrowserTest,
                       UserRejectedSend1Sign) {
  TestUserRejected(true, "send1");
}

IN_PROC_BROWSER_TEST_F(SendOrSignTransactionBrowserTest,
                       UserRejectedSend2Sign) {
  TestUserRejected(true, "send2");
}

IN_PROC_BROWSER_TEST_F(SendOrSignTransactionBrowserTest,
                       UserRejectedSendAsyncSign) {
  TestUserRejected(true, "sendAsync");
}

IN_PROC_BROWSER_TEST_F(SendOrSignTransactionBrowserTest,
                       SignTransactionErrorRequest) {
  TestSendTransactionError(true, "request");
}

IN_PROC_BROWSER_TEST_F(SendOrSignTransactionBrowserTest,
                       SignTransactionErrorSend1) {
  TestSendTransactionError(true, "send1");
}

IN_PROC_BROWSER_TEST_F(SendOrSignTransactionBrowserTest,
                       SignTransactionErrorSend2) {
  TestSendTransactionError(true, "send2");
}

IN_PROC_BROWSER_TEST_F(SendOrSignTransactionBrowserTest,
                       SignTransactionErrorSendAsync) {
  TestSendTransactionError(true, "sendAsync");
}

IN_PROC_BROWSER_TEST_F(SendOrSignTransactionBrowserTest, InvalidAddress) {
  RestoreWallet();
  GURL url = https_server_for_files()->GetURL("a.com",
                                              "/send_or_sign_transaction.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  EXPECT_TRUE(WaitForLoadStop(web_contents()));

  CallEthereumEnable();
  UserGrantPermission(true);
  for (bool sign_only : {true, false}) {
    ASSERT_TRUE(
        ExecJs(web_contents(),
               content::JsReplace(
                   "sendOrSignTransaction($1, false, 'request', "
                   "'0x6b1Bd828cF8CE051B6282dCFEf6863746E2E1909', "
                   "'0x084dcB94038af1715963f149079CE011c4b22962', '0x11');",
                   sign_only)));

    WaitForSendOrSignTransactionResultReady();
    EXPECT_FALSE(brave_wallet::BraveWalletTabHelper::From(
                     tabs::TabInterface::MaybeGetFromContents(web_contents()))
                     ->IsShowingBubble());
    EXPECT_EQ(EvalJs(web_contents(), "getSendOrSignTransactionError()")
                  .ExtractString(),
              l10n_util::GetStringUTF8(IDS_WALLET_NOT_AUTHED));
  }
}

IN_PROC_BROWSER_TEST_F(SendOrSignTransactionBrowserTest, NoEthPermission) {
  RestoreWallet();
  GURL url = https_server_for_files()->GetURL("a.com",
                                              "/send_or_sign_transaction.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  EXPECT_TRUE(WaitForLoadStop(web_contents()));

  CallEthereumEnable();
  UserGrantPermission(false);
  for (bool sign_only : {true, false}) {
    ASSERT_TRUE(
        ExecJs(web_contents(),
               content::JsReplace(
                   "sendOrSignTransaction($1, false, 'request', "
                   "'0x084DCb94038af1715963F149079cE011C4B22961', "
                   "'0x084dcB94038af1715963f149079CE011c4b22962', '0x11');",
                   sign_only)));

    WaitForSendOrSignTransactionResultReady();
    EXPECT_FALSE(brave_wallet::BraveWalletTabHelper::From(
                     tabs::TabInterface::MaybeGetFromContents(web_contents()))
                     ->IsShowingBubble());
    EXPECT_EQ(EvalJs(web_contents(), "getSendOrSignTransactionError()")
                  .ExtractString(),
              l10n_util::GetStringUTF8(IDS_WALLET_NOT_AUTHED));
  }
}

IN_PROC_BROWSER_TEST_F(SendOrSignTransactionBrowserTest, SelectedAddress) {
  RestoreWallet();
  auto added_account = AddAccount("account 2");
  GURL url = https_server_for_files()->GetURL("a.com",
                                              "/send_or_sign_transaction.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  EXPECT_TRUE(WaitForLoadStop(web_contents()));

  CallEthereumEnable();
  UserGrantPermission(true);

  EXPECT_EQ(EvalJs(web_contents(), "getSelectedAddress()").ExtractString(),
            base::ToLowerASCII(default_account()->address));

  // Locking the wallet makes the selectedAddress property undefined
  LockWallet();
  ExpectSelectedAddressEventually("undefined");

  // Unlock wallet restores the selectedAddress property
  UnlockWallet();
  ExpectSelectedAddressEventually(
      base::ToLowerASCII(default_account()->address));

  // Changing the selected account doesn't change selectedAddress property
  // because it's not allowed yet. This is a non-event, so there is nothing to
  // wait for; the assertion runs right after the change.
  SetSelectedAccount(added_account->account_id);
  EXPECT_EQ(EvalJs(web_contents(), "getSelectedAddress()").ExtractString(),
            base::ToLowerASCII(default_account()->address));

  // But it does update the selectedAddress if the account is allowed
  AddEthereumPermission(added_account->account_id);
  // The provider gets the new allowed accounts asynchronously (via
  // KeyringService::GetSelectedAccount called by
  // BraveWalletProviderDelegateImpl::GetAllowedAccounts), so wait in the page.
  ExpectSelectedAddressEventually(base::ToLowerASCII(added_account->address));
}

IN_PROC_BROWSER_TEST_F(SendOrSignTransactionBrowserTest, NetworkVersion) {
  RestoreWallet();
  GURL url = https_server_for_files()->GetURL("a.com",
                                              "/send_or_sign_transaction.html");
  const auto& origin = url::Origin::Create(url);
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  EXPECT_TRUE(WaitForLoadStop(web_contents()));
  EXPECT_EQ(EvalJs(web_contents(), "getChainId()").ExtractString(),
            chain_id(origin));
  uint256_t chain_id_uint256;
  EXPECT_TRUE(HexValueToUint256(chain_id(origin), &chain_id_uint256));
  EXPECT_EQ(EvalJs(web_contents(), "getNetworkVersion()").ExtractString(),
            base::NumberToString((uint64_t)chain_id_uint256));

  // Newly added network change
  std::string chain_id = "0x38";
  AddEthereumChain(origin, chain_id);
  SetNetworkForTesting(chain_id, origin, true);
  ExpectChainIdEventually(chain_id);
  EXPECT_TRUE(HexValueToUint256(chain_id, &chain_id_uint256));
  EXPECT_EQ(EvalJs(web_contents(), "getNetworkVersion()").ExtractString(),
            base::NumberToString((uint64_t)chain_id_uint256));

  // Make sure chainId > uint64_t has networkVersion undefined. This is
  // just a current limitation that we will likely get rid of in the future.
  chain_id = "0x878678326eac900000000";
  AddEthereumChain(origin, chain_id);
  SetNetworkForTesting(chain_id, origin, true);
  ExpectChainIdEventually(chain_id);
  EXPECT_TRUE(HexValueToUint256(chain_id, &chain_id_uint256));
  EXPECT_EQ(EvalJs(web_contents(), "getNetworkVersion()").ExtractString(),
            "undefined");
}

IN_PROC_BROWSER_TEST_F(SendOrSignTransactionBrowserTest, IsUnlocked) {
  RestoreWallet();
  GURL url = https_server_for_files()->GetURL("a.com",
                                              "/send_or_sign_transaction.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  EXPECT_TRUE(WaitForLoadStop(web_contents()));

  EXPECT_TRUE(EvalJs(web_contents(), "getIsUnlocked()").ExtractBool());
  LockWallet();
  EXPECT_FALSE(EvalJs(web_contents(), "getIsUnlocked()").ExtractBool());
  UnlockWallet();
  EXPECT_TRUE(EvalJs(web_contents(), "getIsUnlocked()").ExtractBool());
}

IN_PROC_BROWSER_TEST_F(SendOrSignTransactionBrowserTest, IsConnected) {
  RestoreWallet();
  GURL url = https_server_for_files()->GetURL("a.com",
                                              "/send_or_sign_transaction.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  EXPECT_TRUE(WaitForLoadStop(web_contents()));
  EXPECT_TRUE(EvalJs(web_contents(), "getIsConnected()").ExtractBool());
}

IN_PROC_BROWSER_TEST_F(SendOrSignTransactionBrowserTest, CallViaProxy) {
  RestoreWallet();
  GURL url = https_server_for_files()->GetURL("a.com",
                                              "/send_or_sign_transaction.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  EXPECT_TRUE(WaitForLoadStop(web_contents()));
  EXPECT_TRUE(EvalJs(web_contents(), "getIsConnectedViaProxy()").ExtractBool());
  EXPECT_TRUE(
      EvalJs(web_contents(), "getIsBraveWalletViaProxy()").ExtractBool());
}

IN_PROC_BROWSER_TEST_F(SendOrSignTransactionBrowserTest,
                       EthSendTransactionEIP1559Tx) {
  SetNetworkForTesting(mojom::kMainnetChainId, std::nullopt);
  observer()->SetExpectEip1559Tx(true);
  TestUserApproved(std::nullopt, "request", "", false, mojom::kMainnetChainId);
}

IN_PROC_BROWSER_TEST_F(SendOrSignTransactionBrowserTest,
                       EthSendTransactionLegacyTx) {
  SetNetworkForTesting(mojom::kPolygonMainnetChainId, std::nullopt);
  observer()->SetExpectEip1559Tx(false);
  TestUserApproved(std::nullopt, "request");
}

IN_PROC_BROWSER_TEST_F(SendOrSignTransactionBrowserTest,
                       EthSendTransactionCustomNetworkLegacyTx) {
  RestoreWallet();

  mojom::NetworkInfo chain = GetTestNetworkInfo1("0x5566");
  network_manager()->AddCustomNetwork(chain);

  SetNetworkForTesting("0x5566", std::nullopt);
  observer()->SetExpectEip1559Tx(false);

  TestUserApproved(std::nullopt, "request", "", true /* skip_restore */,
                   "0x5566");
}

IN_PROC_BROWSER_TEST_F(SendOrSignTransactionBrowserTest,
                       EthSignTransactionEIP1559Tx) {
  SetNetworkForTesting(mojom::kMainnetChainId, std::nullopt);
  observer()->SetExpectEip1559Tx(true);
  TestUserApproved(
      "0x02f86d0182960484f38e9e008525f38e9e0082960494084dcb94038af1715963f14907"
      "9ce011c4b229621180c001a0e152033adac7e7316007446c0cd45b97a21911b4e414b087"
      "2d0f207dd9ac4226a07ed1a15909a925716d97ab6e2c7077c7b4b0616c8bc522bcd4914a"
      "79ef5e6d1d",
      "request", "", false, mojom::kMainnetChainId);
}

IN_PROC_BROWSER_TEST_F(SendOrSignTransactionBrowserTest,
                       EthSignTransactionLegacyTx) {
  SetNetworkForTesting(mojom::kPolygonMainnetChainId, std::nullopt);
  observer()->SetExpectEip1559Tx(false);
  TestUserApproved(kSignedTransaction, "request");
}

IN_PROC_BROWSER_TEST_F(SendOrSignTransactionBrowserTest,
                       EthSignTransactionCustomNetworkLegacyTx) {
  RestoreWallet();

  mojom::NetworkInfo chain = GetTestNetworkInfo1("0x5566");
  network_manager()->AddCustomNetwork(chain);

  SetNetworkForTesting("0x5566", std::nullopt);
  observer()->SetExpectEip1559Tx(false);

  TestUserApproved(
      "0xf8688296048525f38e9e0082960494084dcb94038af1715963f149079ce011c4b22962"
      "118082aaf0a01789b12329c3b46db7bc23af14df45ebc54f6ce8da40f4db4cec866c73bf"
      "2ed5a0642ca22062c10f05bfce787107c44001ed8bf1a1d8416cf2e9b133aadbc88076",
      "request", "", true /* skip_restore */, "0x5566");
}

IN_PROC_BROWSER_TEST_F(SendOrSignTransactionBrowserTest,
                       SecondEnableCallFails) {
  RestoreWallet();
  AddAccount("account 2");
  GURL url = https_server_for_files()->GetURL("a.com",
                                              "/send_or_sign_transaction.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  EXPECT_TRUE(WaitForLoadStop(web_contents()));

  CallEthereumEnable();

  // 2nd call should fail
  CallEthereumEnable(/*is_repeat_call*/ true);
  ASSERT_EQ(EvalJs(web_contents(), "waitForPermissionGranted(false)"), false);

  // But now user should still be able to resolve the first call
  UserGrantPermission(true);
  ASSERT_EQ(EvalJs(web_contents(), "waitForPermissionGranted(true)"), true);
}

IN_PROC_BROWSER_TEST_F(SendOrSignTransactionBrowserTest,
                       EnableCallRequestsUnlockIfLocked) {
  RestoreWallet();
  AddAccount("account 2");
  GURL url = https_server_for_files()->GetURL("a.com",
                                              "/send_or_sign_transaction.html");
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), url));
  EXPECT_TRUE(WaitForLoadStop(web_contents()));

  CallEthereumEnable();

  // 2nd call should fail
  CallEthereumEnable(/*is_repeat_call*/ true);
  ASSERT_EQ(EvalJs(web_contents(), "waitForPermissionGranted(false)"), false);

  // But now user should still be able to resolve the first call
  UserGrantPermission(true);
  ASSERT_EQ(EvalJs(web_contents(), "waitForPermissionGranted(true)"), true);
}

}  // namespace brave_wallet
