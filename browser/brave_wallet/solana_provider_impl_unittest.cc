/* Copyright (c) 2022 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_wallet/browser/solana_provider_impl.h"

#include <memory>
#include <optional>
#include <vector>

#include "base/check.h"
#include "base/containers/to_vector.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/run_loop.h"
#include "base/test/bind.h"
#include "base/test/gmock_callback_support.h"
#include "base/test/run_until.h"
#include "base/test/test_future.h"
#include "base/test/values_test_util.h"
#include "brave/browser/brave_wallet/brave_wallet_provider_delegate_impl.h"
#include "brave/browser/brave_wallet/brave_wallet_provider_delegate_impl_helper_test_util.h"
#include "brave/browser/brave_wallet/brave_wallet_service_delegate_impl.h"
#include "brave/browser/brave_wallet/brave_wallet_tab_helper.h"
#include "brave/components/brave_wallet/browser/brave_wallet_provider_delegate.h"
#include "brave/components/brave_wallet/browser/brave_wallet_service.h"
#include "brave/components/brave_wallet/browser/brave_wallet_utils.h"
#include "brave/components/brave_wallet/browser/json_rpc_service.h"
#include "brave/components/brave_wallet/browser/keyring_service.h"
#include "brave/components/brave_wallet/browser/permission_utils.h"
#include "brave/components/brave_wallet/browser/pref_names.h"
#include "brave/components/brave_wallet/browser/solana_account_meta.h"
#include "brave/components/brave_wallet/browser/solana_instruction.h"
#include "brave/components/brave_wallet/browser/solana_message.h"
#include "brave/components/brave_wallet/browser/test_utils.h"
#include "brave/components/brave_wallet/browser/tx_service.h"
#include "brave/components/brave_wallet/common/brave_wallet_constants.h"
#include "brave/components/brave_wallet/common/encoding_utils.h"
#include "brave/components/brave_wallet/common/solana_utils.h"
#include "brave/components/permissions/contexts/brave_wallet_permission_context.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/permissions/permission_manager_factory.h"
#include "chrome/test/base/testing_profile.h"
#include "components/content_settings/core/browser/content_settings_observer.h"
#include "components/content_settings/core/browser/content_settings_type_set.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/content_settings/core/common/content_settings_types.h"
#include "components/grit/brave_components_strings.h"
#include "components/permissions/permission_manager.h"
#include "components/permissions/permission_request_manager.h"
#include "components/prefs/testing_pref_service.h"
#include "components/tabs/public/mock_tab_interface.h"
#include "components/tabs/public/tab_interface.h"
#include "components/user_prefs/user_prefs.h"
#include "content/public/test/browser_task_environment.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/test_web_contents_factory.h"
#include "content/test/test_web_contents.h"
#include "services/network/public/cpp/weak_wrapper_shared_url_loader_factory.h"
#include "services/network/test/test_url_loader_factory.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/abseil-cpp/absl/strings/str_format.h"
#include "ui/base/l10n/l10n_util.h"
#include "url/gurl.h"
#include "url/origin.h"

using testing::_;

namespace brave_wallet {

namespace {

constexpr char kEncodedSerializedMsg[] =
    "QwE1eawcSfggJRAUzH1a5gqbULPVraB9W4m138wSFvQNmnhL4utKzctTrLQUxLVQs7RHwJhskf"
    "X6xTwbQXWhz2wavFwaZekuiAcJNNYeE36SK5JWq8SX3M6vqEAC3GW456M38RzhsQK5oVYYW69J"
    "UxtUCXVBexiK";
constexpr char kHardwareAccountAddr[] =
    "3Lu176FQzbQJCc8iL9PnmALbpMPhZeknoturApnXRDJw";

class MockEventsListener : public mojom::SolanaEventsListener {
 public:
  MockEventsListener() = default;

  MOCK_METHOD(void,
              AccountChangedEvent,
              (const std::optional<std::string>&),
              (override));
  MOCK_METHOD(void, DisconnectEvent, (), (override));

  // Expects exactly one AccountChangedEvent(|account|). Call WaitAndVerify()
  // after the action that triggers it.
  void ExpectAccountChangedEvent(const std::optional<std::string>& account) {
    run_loop_ = std::make_unique<base::RunLoop>();
    EXPECT_CALL(*this, AccountChangedEvent(account))
        .WillOnce(base::test::RunClosure(run_loop_->QuitClosure()));
  }

  // Expects exactly one DisconnectEvent(). Call WaitAndVerify() after the
  // action that triggers it.
  void ExpectDisconnectEvent() {
    run_loop_ = std::make_unique<base::RunLoop>();
    EXPECT_CALL(*this, DisconnectEvent())
        .WillOnce(base::test::RunClosure(run_loop_->QuitClosure()));
  }

  // Waits for the event set up by ExpectAccountChangedEvent() or
  // ExpectDisconnectEvent() and verifies the expectations.
  void WaitAndVerify() {
    ASSERT_TRUE(run_loop_);
    run_loop_->Run();
    run_loop_.reset();
    testing::Mock::VerifyAndClearExpectations(this);
  }

  void VerifyNoEvents(SolanaProviderImpl& provider) {
    // First deliver account changes to the provider, then deliver any events
    // it emitted while processing those changes.
    provider.FlushKeyringObserverForTesting();
    observer_receiver_.FlushForTesting();
    testing::Mock::VerifyAndClearExpectations(this);
  }

  mojo::PendingRemote<mojom::SolanaEventsListener> GetReceiver() {
    return observer_receiver_.BindNewPipeAndPassRemote();
  }

 private:
  mojo::Receiver<mojom::SolanaEventsListener> observer_receiver_{this};
  std::unique_ptr<base::RunLoop> run_loop_;
};

class MockBraveWalletProviderDelegate : public BraveWalletProviderDelegate {
 public:
  MockBraveWalletProviderDelegate() = default;
  ~MockBraveWalletProviderDelegate() override = default;

  MOCK_METHOD(bool, IsTabVisible, (), (override));
  MOCK_METHOD(void, ShowPanel, (const url::Origin&), (override));
  MOCK_METHOD(void, ShowWalletBackup, (), (override));
  MOCK_METHOD(void, UnlockWallet, (), (override));
  MOCK_METHOD(void, WalletInteractionDetected, (), (override));
  MOCK_METHOD(void,
              ShowAccountCreation,
              (mojom::CoinType, const url::Origin&),
              (override));
  MOCK_METHOD(void,
              RequestPermissions,
              (const std::vector<mojom::AccountIdPtr>&,
               const url::Origin&,
               RequestPermissionsCallback),
              (override));
  MOCK_METHOD(bool, IsAccountAllowed, (const mojom::AccountIdPtr&), (override));
  MOCK_METHOD(std::vector<mojom::AccountIdPtr>,
              GetAllowedAccounts,
              (const std::vector<mojom::AccountIdPtr>&),
              (override));
  MOCK_METHOD(bool, IsPermissionDenied, (mojom::CoinType), (override));
};

class TestSolanaServiceDelegate : public TestBraveWalletServiceDelegate {
 public:
  bool HasPermission(mojom::CoinType coin,
                     const url::Origin& origin,
                     const std::string& account) override {
    return permission_granted;
  }

  bool permission_granted = true;
};

}  // namespace

class SolanaProviderImplUnitTest : public testing::Test {
 public:
  SolanaProviderImplUnitTest() = default;
  ~SolanaProviderImplUnitTest() override = default;

  void TearDown() override {
    provider_.reset();
    brave_wallet_tab_helper_.reset();
    web_contents_.reset();
    profile_.SetPermissionControllerDelegate(nullptr);
  }

  void SetUp() override {
    brave_wallet::RegisterLocalStatePrefs(local_state_.registry());
    web_contents_ =
        content::TestWebContents::Create(browser_context(), nullptr);
    ON_CALL(tab_, GetContents())
        .WillByDefault(testing::Return(web_contents_.get()));
    tabs::TabLookupFromWebContents::CreateForWebContents(web_contents_.get(),
                                                         &tab_);
    brave_wallet_tab_helper_ =
        std::make_unique<brave_wallet::BraveWalletTabHelper>(tab_);
    brave_wallet_tab_helper()->SetSkipDelegateForTesting(true);
    permissions::PermissionRequestManager::CreateForWebContents(web_contents());

    // Return true for checking blockhash.
    url_loader_factory_.SetInterceptor(base::BindLambdaForTesting(
        [&](const network::ResourceRequest& request) {
          url_loader_factory_.ClearResponses();
          url_loader_factory_.AddResponse(
              request.url.spec(),
              R"({"jsonrpc": "2.0", "id": 1, "result": { "value": true }})");
        }));

    auto service_delegate = std::make_unique<TestSolanaServiceDelegate>();
    service_delegate_ = service_delegate.get();
    brave_wallet_service_ = std::make_unique<BraveWalletService>(
        url_loader_factory_.GetSafeWeakWrapper(), std::move(service_delegate),
        profile_.GetPrefs(), &local_state_);
    json_rpc_service_ = brave_wallet_service_->json_rpc_service();
    json_rpc_service_->SetAPIRequestHelperForTesting(
        url_loader_factory_.GetSafeWeakWrapper());
    keyring_service_ = brave_wallet_service_->keyring_service();
    profile_.SetPermissionControllerDelegate(
        base::WrapUnique(static_cast<permissions::PermissionManager*>(
            PermissionManagerFactory::GetInstance()
                ->BuildServiceInstanceForBrowserContext(browser_context())
                .release())));

    GURL url("https://example.com");
    Navigate(url);
  }

  void InitProvider() {
    InitProvider(
        std::make_unique<brave_wallet::BraveWalletProviderDelegateImpl>(
            web_contents(),
            web_contents()->GetPrimaryMainFrame()->GetGlobalId()));
  }

  void InitProvider(std::unique_ptr<BraveWalletProviderDelegate> delegate) {
    auto* host_content_settings_map =
        HostContentSettingsMapFactory::GetForProfile(browser_context());
    ASSERT_TRUE(host_content_settings_map);
    url::Origin origin =
        web_contents()->GetPrimaryMainFrame()->GetLastCommittedOrigin();
    provider_ = std::make_unique<SolanaProviderImpl>(
        *host_content_settings_map, brave_wallet_service_.get(),
        std::move(delegate), origin);
    observer_ = std::make_unique<MockEventsListener>();
    provider_->Init(observer_->GetReceiver());
  }

  content::BrowserContext* browser_context() { return &profile_; }
  content::TestWebContents* web_contents() { return web_contents_.get(); }

  brave_wallet::BraveWalletTabHelper* brave_wallet_tab_helper() {
    return brave_wallet_tab_helper_.get();
  }

  void Navigate(const GURL& url) {
    web_contents()->NavigateAndCommit(url);
    InitProvider();
  }

  url::Origin GetOrigin() {
    return web_contents()->GetPrimaryMainFrame()->GetLastCommittedOrigin();
  }

  std::vector<mojom::SignMessageRequestPtr> GetPendingSignMessageRequests() {
    base::test::TestFuture<std::vector<mojom::SignMessageRequestPtr>> future;
    brave_wallet_service_->GetPendingSignMessageRequests(future.GetCallback());
    std::vector<mojom::SignMessageRequestPtr> requests_out;
    for (const auto& request : future.Get()) {
      if (!request->sign_data->is_solana_sign_data()) {
        ADD_FAILURE() << "Expected Solana sign data";
        continue;
      }
      SCOPED_TRACE(request->sign_data->get_solana_sign_data()->message);
      EXPECT_EQ(request->chain_id, json_rpc_service_->GetChainIdSync(
                                       mojom::CoinType::SOL, GetOrigin()));
      requests_out.push_back(request.Clone());
    }
    return requests_out;
  }

  void CreateWallet() {
    AccountUtils(keyring_service_)
        .CreateWallet(kMnemonicDivideCruise, kTestWalletPassword);
  }

  mojom::AccountInfoPtr AddAccount() {
    return keyring_service_->AddAccountSync(
        mojom::CoinType::SOL, mojom::KeyringId::kSolana, "New Account");
  }

  mojom::AccountInfoPtr AddHardwareAccount(const std::string& address) {
    std::vector<mojom::HardwareWalletAccountPtr> hw_accounts;
    hw_accounts.push_back(mojom::HardwareWalletAccount::New(
        address, "m/44'/501'/0'/0", "name 1", mojom::HardwareVendor::kLedger,
        "device1", mojom::KeyringId::kSolana));

    auto added_accounts =
        keyring_service_->AddHardwareAccountsSync(std::move(hw_accounts));
    return std::move(added_accounts[0]);
  }

  void SetSelectedAccount(const mojom::AccountIdPtr& account_id) {
    base::test::TestFuture<bool> future;
    keyring_service_->SetSelectedAccount(account_id.Clone(),
                                         future.GetCallback());
    EXPECT_TRUE(future.Get());
  }

  mojom::AccountInfoPtr GetAccountByIndex(
      size_t index,
      mojom::KeyringId keyring_id = mojom::KeyringId::kSolana) {
    CHECK(!keyring_service_->IsLockedSync());
    auto all_accounts = keyring_service_->GetAllAccountsSync();
    std::erase_if(all_accounts->accounts, [&](auto& acc) {
      return acc->account_id->keyring_id != keyring_id;
    });
    return all_accounts->accounts[index].Clone();
  }

  void LockWallet() {
    keyring_service_->Lock();
    // Locking is synchronous and the provider only reads the lock state
    // synchronously (it does not handle KeyringServiceObserver::Locked).
    ASSERT_TRUE(keyring_service_->IsLockedSync());
  }

  void UnlockWallet() {
    base::test::TestFuture<bool> future;
    keyring_service_->Unlock("brave", future.GetCallback());
    ASSERT_TRUE(future.Get());
  }

  bool RemoveHardwareAccount(const mojom::AccountIdPtr& account_id) {
    base::test::TestFuture<bool> future;
    keyring_service_->RemoveAccount(account_id.Clone(), "",
                                    future.GetCallback());
    return future.Get();
  }

  void AddSolanaPermission(const mojom::AccountIdPtr& account_id) {
    EXPECT_TRUE(permissions::BraveWalletPermissionContext::AddPermission(
        blink::PermissionType::BRAVE_SOLANA, browser_context(), GetOrigin(),
        account_id->address));
  }

  void ResetSolanaPermission(const mojom::AccountIdPtr& account_id) {
    EXPECT_TRUE(permissions::BraveWalletPermissionContext::ResetPermission(
        blink::PermissionType::BRAVE_SOLANA, browser_context(), GetOrigin(),
        account_id->address));
  }

  std::string Connect(std::optional<base::DictValue> arg,
                      mojom::SolanaProviderError* error_out,
                      std::string* error_message_out) {
    base::test::TestFuture<mojom::SolanaProviderError, const std::string&,
                           const std::string&>
        future;
    provider_->Connect(std::move(arg), future.GetCallback());
    auto [error, error_message, public_key] = future.Take();
    if (error_out) {
      *error_out = error;
    }
    if (error_message_out) {
      *error_message_out = error_message;
    }
    return public_key;
  }

  std::string SignMessage(
      const std::vector<uint8_t>& blob_msg,
      const std::optional<std::string>& display_encoding,
      mojom::SolanaProviderError* error_out,
      std::string* error_message_out,
      bool run_notify = false,
      bool approve = true,
      mojom::EthereumSignatureBytesPtr hw_sig = nullptr,
      const std::optional<std::string>& err_in = std::nullopt) {
    base::test::TestFuture<mojom::SolanaProviderError, const std::string&,
                           base::DictValue>
        future;
    provider_->SignMessage(blob_msg, display_encoding, future.GetCallback());

    if (run_notify) {
      brave_wallet_service_->NotifySignMessageRequestProcessed(
          approve, brave_wallet_service_->sign_message_id_ - 1,
          std::move(hw_sig), err_in);
    }

    auto [error, error_message, result] = future.Take();
    if (error_out) {
      *error_out = error;
    }
    if (error_message_out) {
      *error_message_out = error_message;
    }
    std::string signature_out;
    const std::string* signature = result.FindString("signature");
    if (signature) {
      signature_out = *signature;
    }
    return signature_out;
  }

  base::DictValue SignAndSendTransaction(
      const std::string& encoded_serialized_message,
      mojom::SolanaProviderError expected_error,
      const std::string& expected_error_message) {
    base::test::TestFuture<mojom::SolanaProviderError, const std::string&,
                           base::DictValue>
        future;
    provider_->SignAndSendTransaction(
        mojom::SolanaSignTransactionParam::New(
            encoded_serialized_message,
            std::vector<mojom::SignaturePubkeyPairPtr>()),
        std::nullopt, future.GetCallback());
    auto [error, error_message, result] = future.Take();
    EXPECT_EQ(error, expected_error);
    EXPECT_EQ(error_message, expected_error_message);
    return std::move(result);
  }

  std::vector<uint8_t> SignTransaction(
      const std::string& encoded_serialized_message,
      mojom::SolanaProviderError expected_error,
      const std::string& expected_error_message,
      bool run_notify = false,
      bool approve = true,
      mojom::SolanaSignaturePtr hw_sig = nullptr,
      const std::optional<std::string>& err_in = std::nullopt) {
    base::test::TestFuture<mojom::SolanaProviderError, const std::string&,
                           const std::vector<uint8_t>&,
                           mojom::SolanaMessageVersion>
        future;
    provider_->SignTransaction(
        mojom::SolanaSignTransactionParam::New(
            encoded_serialized_message,
            std::vector<mojom::SignaturePubkeyPairPtr>()),
        future.GetCallback());

    if (run_notify) {
      brave_wallet_service_
          ->SetSignSolTransactionsRequestAddedCallbackForTesting(
              base::BindLambdaForTesting([&]() {
                std::vector<mojom::SolanaSignaturePtr> hw_signatures;
                hw_signatures.push_back(std::move(hw_sig));
                brave_wallet_service_
                    ->NotifySignSolTransactionsRequestProcessed(
                        approve,
                        brave_wallet_service_->sign_sol_transactions_id_ - 1,
                        std::move(hw_signatures), err_in);
              }));
    }

    auto [error, error_message, result, version] = future.Take();
    EXPECT_EQ(error, expected_error);
    EXPECT_EQ(error_message, expected_error_message);
    return std::move(result);
  }

  std::vector<std::vector<uint8_t>> SignAllTransactions(
      const std::vector<std::string>& encoded_serialized_messages,
      mojom::SolanaProviderError expected_error,
      const std::string& expected_error_message,
      bool run_notify = false,
      bool approve = true,
      std::vector<mojom::SolanaSignaturePtr> hw_sigs = {},
      const std::optional<std::string>& err_in = std::nullopt) {
    base::test::TestFuture<mojom::SolanaProviderError, const std::string&,
                           const std::vector<std::vector<uint8_t>>&,
                           const std::vector<mojom::SolanaMessageVersion>&>
        future;
    std::vector<mojom::SolanaSignTransactionParamPtr> params;
    for (const auto& encoded_serialized_message : encoded_serialized_messages) {
      params.push_back(mojom::SolanaSignTransactionParam::New(
          encoded_serialized_message,
          std::vector<mojom::SignaturePubkeyPairPtr>()));
    }
    provider_->SignAllTransactions(std::move(params), future.GetCallback());

    if (run_notify) {
      brave_wallet_service_
          ->SetSignSolTransactionsRequestAddedCallbackForTesting(
              base::BindLambdaForTesting([&]() {
                brave_wallet_service_
                    ->NotifySignSolTransactionsRequestProcessed(
                        approve,
                        brave_wallet_service_->sign_sol_transactions_id_ - 1,
                        std::move(hw_sigs), err_in);
              }));
    }

    auto [error, error_message, result, versions] = future.Take();
    EXPECT_EQ(error, expected_error);
    EXPECT_EQ(error_message, expected_error_message);
    return std::move(result);
  }

  base::DictValue Request(const std::string& json,
                          mojom::SolanaProviderError expected_error,
                          const std::string& expected_error_message) {
    base::test::TestFuture<mojom::SolanaProviderError, const std::string&,
                           base::DictValue>
        future;
    provider_->Request(base::test::ParseJsonDict(json), future.GetCallback());
    auto [error, error_message, result] = future.Take();
    EXPECT_EQ(error, expected_error);
    EXPECT_EQ(error_message, expected_error_message);
    return std::move(result);
  }

  bool IsConnected() { return !!provider_->GetAndVerifyConnectedAccount(); }

 protected:
  std::unique_ptr<SolanaProviderImpl> provider_;
  std::unique_ptr<MockEventsListener> observer_;

 private:
  TestingPrefServiceSimple local_state_;
  std::unique_ptr<content::TestWebContents> web_contents_;
  tabs::MockTabInterface tab_;
  std::unique_ptr<brave_wallet::BraveWalletTabHelper> brave_wallet_tab_helper_;
  content::BrowserTaskEnvironment browser_task_environment_;
  content::TestWebContentsFactory factory_;
  TestingProfile profile_;
  network::TestURLLoaderFactory url_loader_factory_;

  std::unique_ptr<BraveWalletService> brave_wallet_service_;
  raw_ptr<JsonRpcService> json_rpc_service_ = nullptr;

 protected:
  raw_ptr<KeyringService> keyring_service_ = nullptr;
  raw_ptr<TestSolanaServiceDelegate> service_delegate_ = nullptr;
  BraveWalletService* brave_wallet_service() {
    return brave_wallet_service_.get();
  }
};

TEST_F(SolanaProviderImplUnitTest, Connect) {
  CreateWallet();
  auto added_account = AddAccount();
  SetSelectedAccount(added_account->account_id);

  GURL url("https://brave.com");
  Navigate(url);

  // Block the site via "Block sites from accessing the Solana provider API"
  // setting (no permission prompt is shown).
  scoped_refptr<HostContentSettingsMap> map =
      HostContentSettingsMapFactory::GetForProfile(browser_context());
  ASSERT_TRUE(map);
  map->SetContentSettingDefaultScope(
      url, url, ContentSettingsType::BRAVE_SOLANA, CONTENT_SETTING_BLOCK);

  mojom::SolanaProviderError error;
  std::string error_message;
  std::string account = Connect(std::nullopt, &error, &error_message);
  EXPECT_TRUE(account.empty());
  EXPECT_EQ(error, mojom::SolanaProviderError::kUserRejectedRequest);
  EXPECT_EQ(error_message,
            l10n_util::GetStringUTF8(IDS_WALLET_USER_REJECTED_REQUEST));
  EXPECT_FALSE(IsConnected());

  // Clear the block so we can add permission and connect.
  map->SetContentSettingDefaultScope(
      url, url, ContentSettingsType::BRAVE_SOLANA, CONTENT_SETTING_DEFAULT);
  AddSolanaPermission(added_account->account_id);
  account = Connect(std::nullopt, &error, &error_message);
  EXPECT_EQ(account, added_account->address);
  EXPECT_EQ(error, mojom::SolanaProviderError::kSuccess);
  EXPECT_TRUE(error_message.empty());
  EXPECT_TRUE(IsConnected());

  provider_->Disconnect();
  LockWallet();
  base::test::TestFuture<mojom::SolanaProviderError, const std::string&,
                         const std::string&>
      pending_connect_future;
  provider_->Connect(std::nullopt, pending_connect_future.GetCallback());
  // Request will be rejected because it is still waiting for wallet unlock.
  account = Connect(std::nullopt, &error, &error_message);
  EXPECT_TRUE(account.empty());
  EXPECT_EQ(error, mojom::SolanaProviderError::kUserRejectedRequest);
  EXPECT_EQ(error_message,
            l10n_util::GetStringUTF8(IDS_WALLET_USER_REJECTED_REQUEST));
  EXPECT_FALSE(IsConnected());
  // Unlock wallet will continue previous connect, since permission is already
  // granted we don't need to grant it again.
  UnlockWallet();

  // Wait for Unlocked observer to pick up previous connect
  auto [pending_error, pending_error_message, pending_connect_account] =
      pending_connect_future.Take();
  EXPECT_EQ(pending_connect_account, added_account->address);
  EXPECT_EQ(pending_error, mojom::SolanaProviderError::kSuccess);
  EXPECT_TRUE(pending_error_message.empty());
  EXPECT_TRUE(IsConnected());

  // CONTENT_SETTING_BLOCK will rule out previous granted permission.
  map->SetContentSettingDefaultScope(
      url, url, ContentSettingsType::BRAVE_SOLANA, CONTENT_SETTING_BLOCK);
  account = Connect(std::nullopt, &error, &error_message);
  EXPECT_TRUE(account.empty());
  EXPECT_EQ(error, mojom::SolanaProviderError::kUserRejectedRequest);
  EXPECT_EQ(error_message,
            l10n_util::GetStringUTF8(IDS_WALLET_USER_REJECTED_REQUEST));
  // When CONTENT_SETTING_BLOCK is removed, previously granted permission works
  // again.
  map->SetContentSettingDefaultScope(
      url, url, ContentSettingsType::BRAVE_SOLANA, CONTENT_SETTING_DEFAULT);
  account = Connect(std::nullopt, &error, &error_message);
  EXPECT_EQ(account, added_account->address);
  EXPECT_EQ(error, mojom::SolanaProviderError::kSuccess);
  EXPECT_TRUE(error_message.empty());
}

TEST_F(SolanaProviderImplUnitTest, EagerlyConnect) {
  CreateWallet();
  AddAccount();
  auto added_account = AddAccount();
  SetSelectedAccount(added_account->account_id);

  Navigate(GURL("https://brave.com"));
  mojom::SolanaProviderError error;
  std::string error_message;
  base::DictValue dict;
  dict.Set("onlyIfTrusted", true);
  // no permission will be rejected automatically
  std::string account = Connect(dict.Clone(), &error, &error_message);
  EXPECT_TRUE(account.empty());
  EXPECT_EQ(error, mojom::SolanaProviderError::kUserRejectedRequest);
  EXPECT_EQ(error_message,
            l10n_util::GetStringUTF8(IDS_WALLET_USER_REJECTED_REQUEST));
  EXPECT_FALSE(IsConnected());
  // Request will be rejected when wallet is locked (no permission)
  LockWallet();
  account = Connect(dict.Clone(), &error, &error_message);
  EXPECT_TRUE(account.empty());
  EXPECT_EQ(error, mojom::SolanaProviderError::kUserRejectedRequest);
  EXPECT_EQ(error_message,
            l10n_util::GetStringUTF8(IDS_WALLET_USER_REJECTED_REQUEST));
  EXPECT_FALSE(IsConnected());
  UnlockWallet();

  AddSolanaPermission(added_account->account_id);
  // Request will be rejected when wallet is locked (has permission)
  LockWallet();
  account = Connect(dict.Clone(), &error, &error_message);
  EXPECT_TRUE(account.empty());
  EXPECT_EQ(error, mojom::SolanaProviderError::kUserRejectedRequest);
  EXPECT_EQ(error_message,
            l10n_util::GetStringUTF8(IDS_WALLET_USER_REJECTED_REQUEST));
  EXPECT_FALSE(IsConnected());
  UnlockWallet();

  // extra parameters doesn't matter
  dict.Set("ExtraP", "aramters");
  account = Connect(dict.Clone(), &error, &error_message);
  EXPECT_EQ(account, added_account->address);
  EXPECT_EQ(error, mojom::SolanaProviderError::kSuccess);
  EXPECT_TRUE(error_message.empty());
  EXPECT_TRUE(IsConnected());
}

// The provider isn't injected without a wallet, but one can be reset while a
// page still holds it. Account creation must not be offered in that state.
TEST_F(SolanaProviderImplUnitTest, ConnectWithNoWallet) {
  Navigate(GURL("https://brave.com"));

  base::test::TestFuture<std::string_view> account_creation_callback_future;
  ScopedAccountCreationCallbackForTesting account_creation_callback(
      account_creation_callback_future.GetCallback());

  mojom::SolanaProviderError error;
  std::string error_message;
  EXPECT_TRUE(Connect(std::nullopt, &error, &error_message).empty());
  EXPECT_EQ(error, mojom::SolanaProviderError::kInternalError);
  EXPECT_FALSE(IsConnected());
  EXPECT_FALSE(account_creation_callback_future.IsReady());
}

TEST_F(SolanaProviderImplUnitTest, ConnectWithNoSolanaAccount) {
  Navigate(GURL("https://brave.com"));

  mojom::SolanaProviderError error;
  std::string error_message;
  base::test::TestFuture<std::string_view> account_creation_callback_future;
  std::optional<ScopedAccountCreationCallbackForTesting>
      account_creation_callback;
  account_creation_callback.emplace(
      account_creation_callback_future.GetCallback());
  // No solana account
  CreateWallet();
  keyring_service_->SetSelectedDappAccountInternal(mojom::CoinType::SOL, {});
  std::string account = Connect(std::nullopt, &error, &error_message);
  EXPECT_TRUE(account.empty());
  EXPECT_EQ(error, mojom::SolanaProviderError::kInternalError);
  EXPECT_FALSE(IsConnected());
  EXPECT_TRUE(account_creation_callback_future.IsReady());
  EXPECT_EQ(account_creation_callback_future.Take(), "Solana");

  // It should be shown at most once.
  account_creation_callback.emplace(
      account_creation_callback_future.GetCallback());
  account = Connect(std::nullopt, &error, &error_message);
  EXPECT_TRUE(account.empty());
  EXPECT_EQ(error, mojom::SolanaProviderError::kInternalError);
  EXPECT_FALSE(IsConnected());
  EXPECT_FALSE(account_creation_callback_future.IsReady());
}

// The account approved in the connect prompt can be removed while the prompt is
// open. Connect must fail rather than report success for a missing account.
TEST_F(SolanaProviderImplUnitTest, ConnectApprovedAccountRemovedDuringPrompt) {
  CreateWallet();
  auto hw_account = AddHardwareAccount(kHardwareAccountAddr);
  SetSelectedAccount(hw_account->account_id);

  auto delegate =
      std::make_unique<testing::NiceMock<MockBraveWalletProviderDelegate>>();
  EXPECT_CALL(*delegate, RequestPermissions(_, _, _))
      .WillOnce([&](const std::vector<mojom::AccountIdPtr>&, const url::Origin&,
                    BraveWalletProviderDelegate::RequestPermissionsCallback
                        callback) {
        EXPECT_TRUE(RemoveHardwareAccount(hw_account->account_id));
        std::vector<mojom::AccountIdPtr> granted;
        granted.push_back(hw_account->account_id.Clone());
        std::move(callback).Run(mojom::RequestPermissionsError::kNone,
                                std::move(granted));
      });
  InitProvider(std::move(delegate));

  mojom::SolanaProviderError error;
  std::string error_message;
  EXPECT_TRUE(Connect(std::nullopt, &error, &error_message).empty());
  EXPECT_EQ(error, mojom::SolanaProviderError::kInternalError);
  EXPECT_EQ(error_message, l10n_util::GetStringUTF8(IDS_WALLET_INTERNAL_ERROR));
  EXPECT_FALSE(IsConnected());
}

TEST_F(SolanaProviderImplUnitTest, Disconnect) {
  CreateWallet();
  AddAccount();
  auto added_account = AddAccount();
  SetSelectedAccount(added_account->account_id);

  Navigate(GURL("https://brave.com"));
  AddSolanaPermission(added_account->account_id);
  std::string account = Connect(std::nullopt, nullptr, nullptr);
  ASSERT_TRUE(!account.empty());
  ASSERT_TRUE(IsConnected());

  observer_->ExpectDisconnectEvent();
  provider_->Disconnect();
  EXPECT_FALSE(IsConnected());
  observer_->WaitAndVerify();
}

TEST_F(SolanaProviderImplUnitTest, SelectedDappAccountChanged_NotConnected) {
  CreateWallet();
  auto added_account = AddAccount();
  ASSERT_FALSE(IsConnected());

  // Switching the selected dapp account while not connected must not emit
  // AccountChangedEvent or DisconnectEvent: there is nothing to reconcile.
  EXPECT_CALL(*observer_, AccountChangedEvent(_)).Times(0);
  EXPECT_CALL(*observer_, DisconnectEvent()).Times(0);
  SetSelectedAccount(added_account->account_id);
  observer_->VerifyNoEvents(*provider_);
  EXPECT_FALSE(IsConnected());
}

TEST_F(SolanaProviderImplUnitTest,
       AccountChangedEvent_RemoveSelectedHardwareAccount) {
  EXPECT_CALL(*observer_, AccountChangedEvent(_)).Times(0);
  CreateWallet();
  observer_->VerifyNoEvents(*provider_);

  auto added_hw_account = AddHardwareAccount(kHardwareAccountAddr);
  EXPECT_CALL(*observer_, AccountChangedEvent(_)).Times(0);
  observer_->VerifyNoEvents(*provider_);

  EXPECT_CALL(*observer_, AccountChangedEvent(_)).Times(0);
  SetSelectedAccount(added_hw_account->account_id);
  observer_->VerifyNoEvents(*provider_);

  // Connect the account.
  Navigate(GURL("https://brave.com"));
  AddSolanaPermission(added_hw_account->account_id);
  std::string account = Connect(std::nullopt, nullptr, nullptr);
  ASSERT_TRUE(!account.empty());
  ASSERT_TRUE(IsConnected());

  // Account is empty because GetSelectedAccount returns std::nullopt.
  observer_->ExpectAccountChangedEvent(std::nullopt);
  // Remove selected hardware account.
  EXPECT_TRUE(RemoveHardwareAccount(added_hw_account->account_id));
  observer_->WaitAndVerify();
}

TEST_F(SolanaProviderImplUnitTest, AccountChangedEvent) {
  // No events should be triggered before wallet creation.
  EXPECT_CALL(*observer_, AccountChangedEvent(_)).Times(0);
  CreateWallet();
  observer_->VerifyNoEvents(*provider_);

  // Since it is not connected, account change does not happen.
  EXPECT_CALL(*observer_, AccountChangedEvent(_)).Times(0);
  auto added_account = AddAccount();
  observer_->VerifyNoEvents(*provider_);

  // Selecting same account does not trigger any notifications.
  EXPECT_CALL(*observer_, AccountChangedEvent(_)).Times(0);
  SetSelectedAccount(added_account->account_id);
  observer_->VerifyNoEvents(*provider_);

  // connect the account
  Navigate(GURL("https://brave.com"));
  AddSolanaPermission(added_account->account_id);
  std::string account = Connect(std::nullopt, nullptr, nullptr);
  ASSERT_TRUE(!account.empty());
  ASSERT_TRUE(IsConnected());

  // add another account selects it; since it is not permitted for this page,
  // the page disconnects.
  observer_->ExpectAccountChangedEvent(std::nullopt);
  auto added_another_account = AddAccount();
  observer_->WaitAndVerify();
  EXPECT_FALSE(IsConnected());

  // selecting same account does not trigger any notifications.
  EXPECT_CALL(*observer_, AccountChangedEvent(_)).Times(0);
  SetSelectedAccount(added_another_account->account_id);
  observer_->VerifyNoEvents(*provider_);

  // Once disconnected, switching selection back to a permitted account must
  // not silently reconnect the page - that requires an explicit connect().
  EXPECT_CALL(*observer_, AccountChangedEvent(_)).Times(0);
  SetSelectedAccount(added_account->account_id);
  observer_->VerifyNoEvents(*provider_);
  EXPECT_FALSE(IsConnected());

  // Explicitly reconnect, then confirm account-change notifications resume
  // now that the page is connected again.
  account = Connect(std::nullopt, nullptr, nullptr);
  ASSERT_TRUE(!account.empty());
  ASSERT_TRUE(IsConnected());

  observer_->ExpectAccountChangedEvent(std::nullopt);
  SetSelectedAccount(added_another_account->account_id);
  observer_->WaitAndVerify();
  EXPECT_FALSE(IsConnected());

  EXPECT_CALL(*observer_, AccountChangedEvent(_)).Times(0);
  // select non SOL account
  auto eth_account = GetAccountByIndex(0, mojom::KeyringId::kDefault);
  SetSelectedAccount(eth_account->account_id);
  observer_->VerifyNoEvents(*provider_);
}

TEST_F(SolanaProviderImplUnitTest, NoSelectedAccount) {
  Navigate(GURL("https://brave.com"));
  mojom::SolanaProviderError error;
  std::string error_message;
  // connect
  std::string account = Connect(std::nullopt, &error, &error_message);
  EXPECT_TRUE(account.empty());
  EXPECT_EQ(error, mojom::SolanaProviderError::kInternalError);
  EXPECT_EQ(error_message, l10n_util::GetStringUTF8(IDS_WALLET_INTERNAL_ERROR));
  EXPECT_FALSE(IsConnected());

  base::DictValue dict;
  dict.Set("onlyIfTrusted", true);
  // eagerly connect
  account = Connect(dict.Clone(), &error, &error_message);
  EXPECT_TRUE(account.empty());
  EXPECT_EQ(error, mojom::SolanaProviderError::kInternalError);
  EXPECT_EQ(error_message, l10n_util::GetStringUTF8(IDS_WALLET_INTERNAL_ERROR));
  EXPECT_FALSE(IsConnected());

  // sign message
  const std::string signature =
      SignMessage({1, 2, 3, 4}, std::nullopt, &error, &error_message);
  EXPECT_TRUE(signature.empty());
  EXPECT_EQ(error, mojom::SolanaProviderError::kUnauthorized);
  EXPECT_EQ(error_message, l10n_util::GetStringUTF8(IDS_WALLET_NOT_AUTHED));
}

TEST_F(SolanaProviderImplUnitTest, SignMessage) {
  CreateWallet();
  auto added_account = AddAccount();
  SetSelectedAccount(added_account->account_id);
  GURL url("https://brave.com");
  Navigate(url);

  mojom::SolanaProviderError error;
  std::string error_message;

  // Disconnected state will be rejected.
  ASSERT_FALSE(IsConnected());
  std::string signature =
      SignMessage({1, 2, 3, 4}, std::nullopt, &error, &error_message);
  EXPECT_TRUE(signature.empty());
  EXPECT_EQ(error, mojom::SolanaProviderError::kUnauthorized);
  EXPECT_EQ(error_message, l10n_util::GetStringUTF8(IDS_WALLET_NOT_AUTHED));

  // transaction payload message will be rejected
  signature = SignMessage(
      {1,   0,   1,   3,   161, 51,  89,  91,  115, 210, 217, 212, 76,  159,
       171, 200, 40,  150, 157, 70,  197, 71,  24,  44,  209, 108, 143, 4,
       58,  251, 215, 62,  201, 172, 159, 197, 255, 224, 228, 245, 94,  238,
       23,  132, 206, 40,  82,  249, 219, 203, 103, 158, 110, 219, 93,  249,
       143, 134, 207, 172, 179, 76,  67,  6,   169, 164, 149, 38,  0,   0,
       0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
       0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
       0,   0,   131, 191, 83,  201, 108, 193, 222, 255, 176, 67,  136, 209,
       219, 42,  6,   169, 240, 137, 142, 185, 169, 6,   17,  87,  123, 6,
       42,  55,  162, 64,  120, 91,  1,   2,   2,   0,   1,   12,  2,   0,
       0,   0,   128, 150, 152, 0,   0,   0,   0,   0},
      std::nullopt, &error, &error_message);
  EXPECT_TRUE(signature.empty());
  EXPECT_EQ(error, mojom::SolanaProviderError::kUnauthorized);
  EXPECT_EQ(error_message, l10n_util::GetStringUTF8(IDS_WALLET_NOT_AUTHED));

  AddSolanaPermission(added_account->account_id);
  Connect(std::nullopt, &error, &error_message);
  ASSERT_TRUE(IsConnected());

  // V1 transaction should not be accepted as message for signing.
  constexpr uint8_t kV1Transaction[] = {
      0x81, 0x01, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x01, 0x02, 0x0c, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x40,
      0x42, 0x0f, 0x00, 0x00, 0x00, 0x00, 0x00,
  };
  EXPECT_TRUE(SolanaMessage::DeserializeAsV1(kV1Transaction));
  signature = SignMessage(base::ToVector(kV1Transaction), std::nullopt, &error,
                          &error_message);
  EXPECT_TRUE(signature.empty());
  EXPECT_EQ(error, mojom::SolanaProviderError::kUnauthorized);
  EXPECT_EQ(error_message, l10n_util::GetStringUTF8(IDS_WALLET_NOT_AUTHED));

  // Non-UTF-8 binary payload should be rejected (matches Phantom behavior).
  signature =
      SignMessage({0xFF, 0xFE, 0xFD}, std::nullopt, &error, &error_message);
  EXPECT_TRUE(signature.empty());
  EXPECT_EQ(error, mojom::SolanaProviderError::kUnauthorized);
  EXPECT_EQ(error_message, l10n_util::GetStringUTF8(IDS_WALLET_NOT_AUTHED));

  // User rejected.
  signature = SignMessage({1, 2, 3, 4}, std::nullopt, &error, &error_message,
                          true, false /* approve */);
  EXPECT_EQ(error, mojom::SolanaProviderError::kUserRejectedRequest);
  EXPECT_EQ(error_message,
            l10n_util::GetStringUTF8(IDS_WALLET_USER_REJECTED_REQUEST));

  // test encoding, sign message requests won't be processed so callbacks will
  // not run
  const std::vector<uint8_t> message = {66, 82, 65, 86, 69};
  provider_->SignMessage(message, std::nullopt, base::DoNothing());
  provider_->SignMessage(message, "utf8", base::DoNothing());
  provider_->SignMessage(message, "hex", base::DoNothing());
  provider_->SignMessage(message, "invalid", base::DoNothing());

  // wait for requests getting added
  ASSERT_TRUE(base::test::RunUntil([&] {
    return brave_wallet_service()->GetPendingSignMessageRequestsSync().size() ==
           4u;
  }));
  auto requests = GetPendingSignMessageRequests();
  ASSERT_EQ(requests.size(), 4u);
  EXPECT_EQ(requests[0]->sign_data->get_solana_sign_data()->message, "BRAVE");
  EXPECT_EQ(requests[1]->sign_data->get_solana_sign_data()->message, "BRAVE");
  EXPECT_EQ(requests[2]->sign_data->get_solana_sign_data()->message,
            "0x4252415645");
  EXPECT_EQ(requests[3]->sign_data->get_solana_sign_data()->message, "BRAVE");
}

TEST_F(SolanaProviderImplUnitTest,
       SignMessage_PermissionRevokedWhileQueued_RejectedBeforeSigning) {
  CreateWallet();
  auto added_account = AddAccount();
  SetSelectedAccount(added_account->account_id);
  GURL url("https://brave.com");
  Navigate(url);
  AddSolanaPermission(added_account->account_id);
  Connect(std::nullopt, nullptr, nullptr);
  ASSERT_TRUE(IsConnected());

  base::test::TestFuture<mojom::SolanaProviderError, const std::string&,
                         base::DictValue>
      future;
  provider_->SignMessage({1, 2, 3, 4}, std::nullopt, future.GetCallback());
  ASSERT_TRUE(base::test::RunUntil([&] {
    return !brave_wallet_service()->GetPendingSignMessageRequestsSync().empty();
  }));

  // Revoke the site's authorization while the request is still queued.
  // Clear HCSM, flip the service delegate's permission and trigger the
  // drain manually (the test delegate doesn't observe HCSM).
  ResetSolanaPermission(added_account->account_id);
  service_delegate_->permission_granted = false;
  brave_wallet_service()->OnContentSettingChanged(
      ContentSettingsPattern(), ContentSettingsPattern(),
      ContentSettingsTypeSet(ContentSettingsType::BRAVE_SOLANA));

  auto [error, error_message, result] = future.Take();
  std::string signature;
  const std::string* sig = result.FindString("signature");
  if (sig) {
    signature = *sig;
  }

  EXPECT_TRUE(signature.empty());
  EXPECT_EQ(error, mojom::SolanaProviderError::kUserRejectedRequest);
  EXPECT_EQ(error_message,
            l10n_util::GetStringUTF8(IDS_WALLET_USER_REJECTED_REQUEST));
}

TEST_F(SolanaProviderImplUnitTest,
       PermissionChangeQueueUntouched_NegativeCase) {
  // Covers the negative paths of the permission-revocation drains:
  // - an unrelated content settings type must not trigger any drain;
  // - a wallet permission change while the origin is still permitted must
  //   leave queued requests alone.
  CreateWallet();
  auto added_account = AddAccount();
  SetSelectedAccount(added_account->account_id);
  GURL url("https://brave.com");
  Navigate(url);
  AddSolanaPermission(added_account->account_id);
  Connect(std::nullopt, nullptr, nullptr);
  ASSERT_TRUE(IsConnected());

  base::test::TestFuture<mojom::SolanaProviderError, const std::string&,
                         base::DictValue>
      future;
  provider_->SignMessage({1, 2, 3, 4}, std::nullopt, future.GetCallback());
  ASSERT_TRUE(base::test::RunUntil([&] {
    return !brave_wallet_service()->GetPendingSignMessageRequestsSync().empty();
  }));

  // A change of an unrelated content settings type early-returns.
  brave_wallet_service()->OnContentSettingChanged(
      ContentSettingsPattern(), ContentSettingsPattern(),
      ContentSettingsTypeSet(ContentSettingsType::COOKIES));
  ASSERT_EQ(brave_wallet_service()->GetPendingSignMessageRequestsSync().size(),
            1u);

  // A wallet-type change while the origin is still permitted drains nothing.
  brave_wallet_service()->OnContentSettingChanged(
      ContentSettingsPattern(), ContentSettingsPattern(),
      ContentSettingsTypeSet(ContentSettingsType::BRAVE_SOLANA));
  ASSERT_EQ(brave_wallet_service()->GetPendingSignMessageRequestsSync().size(),
            1u);
}

TEST_F(SolanaProviderImplUnitTest,
       SignTransaction_PermissionRevokedWhileQueued_RejectedBeforeSigning) {
  CreateWallet();
  auto added_account = AddAccount();
  SetSelectedAccount(added_account->account_id);
  GURL url("https://brave.com");
  Navigate(url);
  AddSolanaPermission(added_account->account_id);
  Connect(std::nullopt, nullptr, nullptr);
  ASSERT_TRUE(IsConnected());

  SolanaInstruction instruction(
      mojom::kSolanaSystemProgramId,
      {SolanaAccountMeta(added_account->address, std::nullopt, true, true),
       SolanaAccountMeta(added_account->address, std::nullopt, false, true)},
      std::vector<uint8_t>({2, 0, 0, 0, 128, 150, 152, 0, 0, 0, 0, 0}));
  auto msg = SolanaMessage::CreateLegacyMessage(
      "9sHcv6xwn9YkB8nxTUGKDwPwNnmqVp5oAXxU8Fdkm4J6", 0, added_account->address,
      {instruction});
  ASSERT_TRUE(msg);
  auto encoded_serialized_msg = Base58Encode(*msg->Serialize(nullptr));

  base::test::TestFuture<mojom::SolanaProviderError, const std::string&,
                         const std::vector<uint8_t>&,
                         mojom::SolanaMessageVersion>
      future;
  provider_->SignTransaction(
      mojom::SolanaSignTransactionParam::New(
          encoded_serialized_msg, std::vector<mojom::SignaturePubkeyPairPtr>()),
      future.GetCallback());
  ASSERT_TRUE(base::test::RunUntil([&] {
    return !brave_wallet_service()
                ->GetPendingSignSolTransactionsRequestsSync()
                .empty();
  }));

  // Revoke the site's authorization while the request is still queued and
  // trigger the drain manually (the test delegate doesn't observe HCSM).
  ResetSolanaPermission(added_account->account_id);
  service_delegate_->permission_granted = false;
  brave_wallet_service()->OnContentSettingChanged(
      ContentSettingsPattern(), ContentSettingsPattern(),
      ContentSettingsTypeSet(ContentSettingsType::BRAVE_SOLANA));

  auto [error, error_message, result, version] = future.Take();

  EXPECT_EQ(error, mojom::SolanaProviderError::kUserRejectedRequest);
  EXPECT_EQ(error_message,
            l10n_util::GetStringUTF8(IDS_WALLET_USER_REJECTED_REQUEST));
}

TEST_F(SolanaProviderImplUnitTest, SignMessage_Hardware) {
  mojom::SolanaProviderError error;
  std::string error_message;
  auto mock_hw_sig = mojom::EthereumSignatureBytes::New(
      std::vector<uint8_t>(kSolanaSignatureSize, 1));
  const std::vector<uint8_t> mock_msg({1, 2, 3, 4});

  CreateWallet();
  auto added_hw_account = AddHardwareAccount(kHardwareAccountAddr);
  SetSelectedAccount(added_hw_account->account_id);
  Navigate(GURL("https://brave.com"));

  AddSolanaPermission(added_hw_account->account_id);
  Connect(std::nullopt, &error, &error_message);
  ASSERT_TRUE(IsConnected());

  // User accepted.
  std::string signature =
      SignMessage(mock_msg, std::nullopt, &error, &error_message, true, true,
                  mock_hw_sig.Clone());
  EXPECT_EQ(signature, Base58Encode(mock_hw_sig->bytes));
  EXPECT_EQ(error, mojom::SolanaProviderError::kSuccess);
  EXPECT_TRUE(error_message.empty());

  // User rejected.
  signature =
      SignMessage(mock_msg, std::nullopt, &error, &error_message, true, false);
  EXPECT_EQ(error, mojom::SolanaProviderError::kUserRejectedRequest);
  EXPECT_EQ(error_message,
            l10n_util::GetStringUTF8(IDS_WALLET_USER_REJECTED_REQUEST));

  // Hardware signing has error.
  signature = SignMessage(mock_msg, std::nullopt, &error, &error_message, true,
                          true, mock_hw_sig.Clone(), "error");
  EXPECT_EQ(error, mojom::SolanaProviderError::kInternalError);
  EXPECT_EQ(error_message, "error");

  // Invalid signatures: null signature, empty signature.
  std::vector<mojom::EthereumSignatureBytesPtr> invalid_sigs;
  invalid_sigs.push_back(nullptr);
  invalid_sigs.push_back(mojom::EthereumSignatureBytes::New());

  for (auto& invalid_sig : invalid_sigs) {
    signature = SignMessage(mock_msg, std::nullopt, &error, &error_message,
                            true, true, std::move(invalid_sig));
    EXPECT_EQ(error, mojom::SolanaProviderError::kInternalError);
    EXPECT_EQ(error_message,
              l10n_util::GetStringUTF8(IDS_WALLET_INTERNAL_ERROR));
  }
}

TEST_F(SolanaProviderImplUnitTest, GetDeserializedMessage) {
  CreateWallet();
  auto added_account = AddAccount();
  EXPECT_FALSE(provider_->GetDeserializedMessage(""));

  SolanaInstruction instruction(
      mojom::kSolanaSystemProgramId,
      {SolanaAccountMeta(added_account->address, std::nullopt, true, true),
       SolanaAccountMeta(added_account->address, std::nullopt, false, true)},
      std::vector<uint8_t>({2, 0, 0, 0, 128, 150, 152, 0, 0, 0, 0, 0}));
  auto msg = SolanaMessage::CreateLegacyMessage(
      "9sHcv6xwn9YkB8nxTUGKDwPwNnmqVp5oAXxU8Fdkm4J6", 0, added_account->address,
      {instruction});
  ASSERT_TRUE(msg);
  auto serialized_msg = msg->Serialize(nullptr);
  ASSERT_TRUE(serialized_msg);

  auto deserialized_msg =
      provider_->GetDeserializedMessage(Base58Encode(*serialized_msg));
  EXPECT_TRUE(deserialized_msg);

  // Test current selected account is not the same as the fee payer in the
  // serialized message.
  deserialized_msg =
      provider_->GetDeserializedMessage(Base58Encode(*serialized_msg));
  EXPECT_TRUE(deserialized_msg);
}

TEST_F(SolanaProviderImplUnitTest, SignTransactionAPIs) {
  CreateWallet();
  auto added_account = AddAccount();
  SetSelectedAccount(added_account->account_id);
  Navigate(GURL("https://brave.com"));

  // Disconnected state will be rejected.
  ASSERT_FALSE(IsConnected());
  auto value = SignAndSendTransaction(
      kEncodedSerializedMsg, mojom::SolanaProviderError::kUnauthorized,
      l10n_util::GetStringUTF8(IDS_WALLET_NOT_AUTHED));
  EXPECT_EQ(value, base::DictValue());
  auto signed_tx = SignTransaction(
      kEncodedSerializedMsg, mojom::SolanaProviderError::kUnauthorized,
      l10n_util::GetStringUTF8(IDS_WALLET_NOT_AUTHED));
  EXPECT_EQ(signed_tx, std::vector<uint8_t>());
  auto signed_txs = SignAllTransactions(
      {kEncodedSerializedMsg}, mojom::SolanaProviderError::kUnauthorized,
      l10n_util::GetStringUTF8(IDS_WALLET_NOT_AUTHED));
  EXPECT_EQ(signed_txs, std::vector<std::vector<uint8_t>>());

  AddSolanaPermission(added_account->account_id);
  Connect(std::nullopt, nullptr, nullptr);
  ASSERT_TRUE(IsConnected());

  // Test message can't be deserialized.
  value = SignAndSendTransaction(
      "", mojom::SolanaProviderError::kInternalError,
      l10n_util::GetStringUTF8(IDS_WALLET_INTERNAL_ERROR));
  EXPECT_EQ(value, base::DictValue());
  signed_tx =
      SignTransaction("", mojom::SolanaProviderError::kInternalError,
                      l10n_util::GetStringUTF8(IDS_WALLET_INTERNAL_ERROR));
  EXPECT_EQ(signed_tx, std::vector<uint8_t>());
  signed_txs =
      SignAllTransactions({""}, mojom::SolanaProviderError::kInternalError,
                          l10n_util::GetStringUTF8(IDS_WALLET_INTERNAL_ERROR));
  EXPECT_EQ(signed_txs, std::vector<std::vector<uint8_t>>());
}

TEST_F(SolanaProviderImplUnitTest, SignTransactionAPIs_Hardware) {
  CreateWallet();
  auto added_hw_account = AddHardwareAccount(kHardwareAccountAddr);
  SetSelectedAccount(added_hw_account->account_id);
  Navigate(GURL("https://brave.com"));
  AddSolanaPermission(added_hw_account->account_id);
  Connect(std::nullopt, nullptr, nullptr);
  ASSERT_TRUE(IsConnected());

  SolanaInstruction instruction(
      mojom::kSolanaSystemProgramId,
      {SolanaAccountMeta(kHardwareAccountAddr, std::nullopt, true, true),
       SolanaAccountMeta(kHardwareAccountAddr, std::nullopt, false, true)},
      {});
  auto msg = SolanaMessage::CreateLegacyMessage(
      "9sHcv6xwn9YkB8nxTUGKDwPwNnmqVp5oAXxU8Fdkm4J6", 0, kHardwareAccountAddr,
      {instruction});
  ASSERT_TRUE(msg);
  auto serialized_msg = msg->Serialize(nullptr);
  ASSERT_TRUE(serialized_msg);
  auto encoded_serialized_msg = Base58Encode(*serialized_msg);

  auto mock_hw_sig = mojom::SolanaSignature::New(
      std::vector<uint8_t>(kSolanaSignatureSize, 2));
  std::vector<mojom::SolanaSignaturePtr> mock_hw_sigs;
  mock_hw_sigs.push_back(mock_hw_sig.Clone());
  mock_hw_sigs.push_back(mock_hw_sig.Clone());
  std::vector<uint8_t> expected_signed_tx = {1};  // size of sig array
  expected_signed_tx.insert(expected_signed_tx.end(),
                            mock_hw_sig->bytes.begin(),
                            mock_hw_sig->bytes.end());
  expected_signed_tx.insert(expected_signed_tx.end(), serialized_msg->begin(),
                            serialized_msg->end());
  std::vector<std::vector<uint8_t>> expected_signed_txs;
  expected_signed_txs.push_back(expected_signed_tx);
  expected_signed_txs.push_back(expected_signed_tx);

  // User accepted.
  auto signed_tx = SignTransaction(encoded_serialized_msg,
                                   mojom::SolanaProviderError::kSuccess, "",
                                   true, true, mock_hw_sig.Clone());
  EXPECT_EQ(signed_tx, expected_signed_tx);

  auto signed_txs =
      SignAllTransactions({encoded_serialized_msg, encoded_serialized_msg},
                          mojom::SolanaProviderError::kSuccess, "", true, true,
                          std::move(mock_hw_sigs));
  EXPECT_EQ(signed_txs, expected_signed_txs);

  // User rejected.
  signed_tx = SignTransaction(
      encoded_serialized_msg, mojom::SolanaProviderError::kUserRejectedRequest,
      l10n_util::GetStringUTF8(IDS_WALLET_USER_REJECTED_REQUEST), true, false);
  EXPECT_TRUE(signed_tx.empty());
  signed_txs = SignAllTransactions(
      {encoded_serialized_msg},
      mojom::SolanaProviderError::kUserRejectedRequest,
      l10n_util::GetStringUTF8(IDS_WALLET_USER_REJECTED_REQUEST), true, false);
  EXPECT_TRUE(signed_txs.empty());

  // Hardware signing has error.
  signed_tx = SignTransaction(encoded_serialized_msg,
                              mojom::SolanaProviderError::kInternalError,
                              "error", true, true, nullptr, "error");
  EXPECT_TRUE(signed_tx.empty());
  signed_txs = SignAllTransactions({encoded_serialized_msg},
                                   mojom::SolanaProviderError::kInternalError,
                                   "error", true, true, {}, "error");
  EXPECT_TRUE(signed_txs.empty());

  // Invalid signatures: null signature, empty signature.
  std::vector<mojom::SolanaSignaturePtr> invalid_sigs;
  invalid_sigs.push_back(nullptr);
  invalid_sigs.push_back(mojom::SolanaSignature::New());

  for (auto& invalid_sig : invalid_sigs) {
    signed_tx = SignTransaction(
        encoded_serialized_msg, mojom::SolanaProviderError::kInternalError,
        l10n_util::GetStringUTF8(IDS_WALLET_INTERNAL_ERROR), true, true,
        invalid_sig.Clone());
    std::vector<mojom::SolanaSignaturePtr> sigs;
    sigs.push_back(std::move(invalid_sig));
    signed_txs = SignAllTransactions(
        {encoded_serialized_msg}, mojom::SolanaProviderError::kInternalError,
        l10n_util::GetStringUTF8(IDS_WALLET_INTERNAL_ERROR), true, true,
        std::move(sigs));
  }
}

TEST_F(SolanaProviderImplUnitTest, Request) {
  // no method
  base::DictValue result =
      Request(R"({"params": {}})", mojom::SolanaProviderError::kParsingError,
              l10n_util::GetStringUTF8(IDS_WALLET_PARSING_ERROR));
  EXPECT_TRUE(result.empty());

  // params not dictionary
  result = Request(R"({"method": "signTransaction", "params": []})",
                   mojom::SolanaProviderError::kParsingError,
                   l10n_util::GetStringUTF8(IDS_WALLET_PARSING_ERROR));
  EXPECT_TRUE(result.empty());

  // no params for non connect and disconnect
  for (const std::string& method : {"signTransaction", "signAndSendTransaction",
                                    "signAllTransactions", "signMessage"}) {
    result =
        Request(content::JsReplace(R"({"method": $1, "params": {}})", method),
                mojom::SolanaProviderError::kParsingError,
                l10n_util::GetStringUTF8(IDS_WALLET_PARSING_ERROR));
    EXPECT_TRUE(result.empty());
  }

  // method not found
  result =
      Request(R"({"method": "newMethod", "params": {}})",
              mojom::SolanaProviderError::kMethodNotFound,
              l10n_util::GetStringUTF8(IDS_WALLET_REQUEST_PROCESSING_ERROR));
  EXPECT_TRUE(result.empty());
  result = Request(
      R"({"method": "newMethod"})", mojom::SolanaProviderError::kMethodNotFound,
      l10n_util::GetStringUTF8(IDS_WALLET_REQUEST_PROCESSING_ERROR));
  EXPECT_TRUE(result.empty());

  // errors should be propagated; no connected account exists here.
  for (const std::string& method :
       {"signTransaction", "signAndSendTransaction"}) {
    result = Request(absl::StrFormat(R"({"method": "%s",
                                         "params": {"message": "%s"}})",
                                     method, kEncodedSerializedMsg),
                     mojom::SolanaProviderError::kUnauthorized,
                     l10n_util::GetStringUTF8(IDS_WALLET_NOT_AUTHED));
    EXPECT_TRUE(result.empty());
  }
  result = Request(absl::StrFormat(R"({"method": "signAllTransactions",
                                       "params": {"message": ["%s"]}})",
                                   kEncodedSerializedMsg),
                   mojom::SolanaProviderError::kUnauthorized,
                   l10n_util::GetStringUTF8(IDS_WALLET_NOT_AUTHED));
  EXPECT_TRUE(result.empty());

  // signMessage requires a blob message, a string is a parsing error.
  result = Request(absl::StrFormat(R"({"method": "signMessage",
                                       "params": {"message": "%s"}})",
                                   kEncodedSerializedMsg),
                   mojom::SolanaProviderError::kParsingError,
                   l10n_util::GetStringUTF8(IDS_WALLET_PARSING_ERROR));
  EXPECT_TRUE(result.empty());
}

}  // namespace brave_wallet
