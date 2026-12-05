/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_wallet/browser/ethereum_provider_impl.h"

#include <algorithm>
#include <array>
#include <memory>
#include <optional>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "base/files/scoped_temp_dir.h"
#include "base/functional/callback_helpers.h"
#include "base/json/json_reader.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/test/bind.h"
#include "base/test/run_until.h"
#include "base/test/task_environment.h"
#include "base/test/test_future.h"
#include "base/test/values_test_util.h"
#include "base/values.h"
#include "brave/browser/brave_wallet/brave_wallet_provider_delegate_impl.h"
#include "brave/browser/brave_wallet/brave_wallet_service_delegate_impl.h"
#include "brave/browser/brave_wallet/brave_wallet_tab_helper.h"
#include "brave/components/brave_wallet/browser/asset_ratio_service.h"
#include "brave/components/brave_wallet/browser/brave_wallet_constants.h"
#include "brave/components/brave_wallet/browser/brave_wallet_service.h"
#include "brave/components/brave_wallet/browser/brave_wallet_utils.h"
#include "brave/components/brave_wallet/browser/eth_tx_manager.h"
#include "brave/components/brave_wallet/browser/json_rpc_service.h"
#include "brave/components/brave_wallet/browser/json_rpc_service_test_utils.h"
#include "brave/components/brave_wallet/browser/keyring_service.h"
#include "brave/components/brave_wallet/browser/pref_names.h"
#include "brave/components/brave_wallet/browser/test_utils.h"
#include "brave/components/brave_wallet/browser/tx_service.h"
#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"
#include "brave/components/brave_wallet/common/eth_address.h"
#include "brave/components/brave_wallet/common/hex_utils.h"
#include "brave/components/brave_wallet/common/test_utils.h"
#include "brave/components/permissions/contexts/brave_wallet_permission_context.h"
#include "brave/components/version_info/version_info.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/permissions/permission_manager_factory.h"
#include "chrome/test/base/testing_profile.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/grit/brave_components_strings.h"
#include "components/permissions/permission_manager.h"
#include "components/permissions/permission_request_manager.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/testing_pref_service.h"
#include "components/tabs/public/mock_tab_interface.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/test/browser_task_environment.h"
#include "content/public/test/test_web_contents_factory.h"
#include "content/test/test_web_contents.h"
#include "services/network/public/cpp/weak_wrapper_shared_url_loader_factory.h"
#include "services/network/test/test_url_loader_factory.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/abseil-cpp/absl/strings/str_format.h"
#include "ui/base/l10n/l10n_util.h"
#include "url/origin.h"

using base::test::ParseJson;
using base::test::ParseJsonDict;
using testing::ElementsAre;
using testing::IsEmpty;

namespace brave_wallet {

namespace {

base::ListValue ParamsListFromJson(std::string_view json) {
  return std::move(*ParseJsonDict(json).FindList("params"));
}

// Returns `address` with the case of its first hex letter flipped, breaking
// checksumming.
std::string BreakAddressChecksum(std::string_view address) {
  if (address.size() < 2) {
    ADD_FAILURE() << address << " must be a valid hex string.";
    return "";
  }

  std::string result(address);
  auto pos = std::ranges::find_if(result.begin() + 2, result.end(),
                                  [](char c) { return base::IsAsciiAlpha(c); });
  if (pos == result.end()) {
    ADD_FAILURE() << address << " must contain an non-numeric hex digit.";
    return "";
  }

  auto& c = *pos;
  c = base::IsAsciiUpper(c) ? base::ToLowerASCII(c) : base::ToUpperASCII(c);
  if (EthAddress::IsValidAddress(result)) {
    ADD_FAILURE() << result;
  }
  return result;
}

// Extracts the signature (when present) and provider error info from a
// SignMessage response.
// Extracts the signature (when present) and provider error info from a
// SignMessage response.
std::tuple<std::string, mojom::ProviderError, std::string>
ParseSignMessageResponse(mojom::EthereumProviderResponsePtr response);

void GetErrorCodeMessage(base::Value formed_response,
                         mojom::ProviderError* error,
                         std::string* error_message) {
  if (!formed_response.is_dict()) {
    *error = mojom::ProviderError::kSuccess;
    error_message->clear();
    return;
  }
  auto code = formed_response.GetDict().FindInt("code");
  if (code) {
    *error = static_cast<mojom::ProviderError>(*code);
  }
  const std::string* message = formed_response.GetDict().FindString("message");
  if (message) {
    *error_message = *message;
  }
}

std::tuple<std::string, mojom::ProviderError, std::string>
ParseSignMessageResponse(mojom::EthereumProviderResponsePtr response) {
  std::string signature;
  if (const auto* signature_string = response->formed_response.GetIfString()) {
    signature = *signature_string;
  }
  mojom::ProviderError error = mojom::ProviderError::kUnknown;
  std::string error_message;
  GetErrorCodeMessage(std::move(response->formed_response), &error,
                      &error_message);
  return {signature, error, error_message};
}

void ValidateErrorCode(EthereumProviderImpl* provider,
                       const std::string& payload,
                       mojom::ProviderError expected) {
  bool callback_is_called = false;
  provider->AddEthereumChain(
      ParamsListFromJson(payload),
      base::BindLambdaForTesting(
          [&callback_is_called,
           &expected](mojom::EthereumProviderResponsePtr response) {
            mojom::ProviderError error = mojom::ProviderError::kUnknown;
            std::string error_message;
            GetErrorCodeMessage(std::move(response->formed_response), &error,
                                &error_message);
            EXPECT_EQ(error, expected);
            ASSERT_FALSE(error_message.empty());
            callback_is_called = true;
          }),
      base::Value());
  ASSERT_TRUE(callback_is_called);
}

std::vector<uint8_t> DecodeHexHash(const std::string& hash_hex) {
  std::vector<uint8_t> hash;
  base::HexStringToBytes(hash_hex, &hash);
  return hash;
}

// The canonical "Ether Mail" EIP-712 payload. `domain.chainId` is replaced by
// the chain id under test.
constexpr char kSignTypedDataV4Json[] = R"({
  "types": {
    "EIP712Domain": [
      {"name": "name", "type": "string"},
      {"name": "version", "type": "string"},
      {"name": "chainId", "type": "uint256"},
      {"name": "verifyingContract", "type": "address"}
    ],
    "Mail": [
      {"name": "from", "type": "Person"},
      {"name": "to", "type": "Person"},
      {"name": "contents", "type": "string"}
    ],
    "Person": [
      {"name": "name", "type": "string"},
      {"name": "wallet", "type": "address"}
    ]
  },
  "primaryType": "Mail",
  "domain": {
    "name": "Ether Mail",
    "version": "1",
    "chainId": 1,
    "verifyingContract": "0xCcCCccccCCCCcCCCCCCcCcCccCcCCCcCcccccccC"
  },
  "message": {
    "from": {
      "name": "Cow",
      "wallet": "0xCD2a3d9F938E13CD947Ec05AbC7FE734Df8DD826"
    },
    "to": {
      "name": "Bob",
      "wallet": "0xbBbBBBBbbBBBbbbBbbBbbbbBBbBbbbbBbBbbBBbB"
    },
    "contents": "Hello, Bob!"
  }
})";

class TestEventsListener : public brave_wallet::mojom::EventsListener {
 public:
  TestEventsListener() = default;

  MOCK_METHOD1(ChainChangedEvent, void(const std::string&));

  void AccountsChangedEvent(const std::vector<std::string>& accounts) override {
    lowercase_accounts_.resize(accounts.size());
    std::transform(accounts.cbegin(), accounts.cend(),
                   lowercase_accounts_.begin(),
                   [](auto&& account) { return base::ToLowerASCII(account); });
    accounts_changed_fired_ = true;
  }

  void MessageEvent(const std::string& subscription_id,
                    base::Value result) override {
    message_event_fired_ = true;
    last_message_ = std::move(result);
  }

  bool AccountsChangedFired() const { return accounts_changed_fired_; }

  bool MessageEventFired() const { return message_event_fired_; }

  base::Value GetLastMessage() const { return last_message_.Clone(); }

  std::vector<std::string> GetLowercaseAccounts() const {
    return lowercase_accounts_;
  }

  mojo::PendingRemote<brave_wallet::mojom::EventsListener> GetReceiver() {
    return observer_receiver_.BindNewPipeAndPassRemote();
  }

  void Reset() {
    lowercase_accounts_.clear();
    accounts_changed_fired_ = false;
    message_event_fired_ = false;
  }

  bool accounts_changed_fired_ = false;
  bool message_event_fired_ = false;
  std::vector<std::string> lowercase_accounts_;
  base::Value last_message_;

 private:
  mojo::Receiver<brave_wallet::mojom::EventsListener> observer_receiver_{this};
};

std::string AbiEncodeUint(int value) {
  return absl::StrFormat("0x%064x", value);
}

std::string AbiEncodeString(std::string_view value) {
  std::string encoded = "0x";
  absl::StrAppendFormat(&encoded, "%064x", 32);
  absl::StrAppendFormat(&encoded, "%064x", static_cast<unsigned>(value.size()));
  const size_t header_size = encoded.size();
  for (unsigned char c : value) {
    absl::StrAppendFormat(&encoded, "%02x", c);
  }
  while ((encoded.size() - header_size) % 64 != 0) {
    encoded.push_back('0');
  }
  return encoded;
}

}  // namespace

class EthereumProviderImplUnitTest : public testing::Test {
 public:
  EthereumProviderImplUnitTest()
      : browser_task_environment_(
            base::test::TaskEnvironment::TimeSource::MOCK_TIME) {}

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
    permissions::PermissionRequestManager::CreateForWebContents(web_contents());
    auto scoped_disable_autolock =
        BraveWalletServiceDelegateBase::GetScopedDisableAutolockForTesting();
    brave_wallet_service_ = std::make_unique<BraveWalletService>(
        url_loader_factory_.GetSafeWeakWrapper(),
        BraveWalletServiceDelegate::Create(browser_context()), prefs(),
        &local_state_, host_content_settings_map());
    brave_wallet_service_->asset_ratio_service()->SetAPIRequestHelperForTesting(
        url_loader_factory_.GetSafeWeakWrapper());

    ASSERT_TRUE(brave_wallet_service_.get());
    json_rpc_service()->SetAPIRequestHelperForTesting(
        url_loader_factory_.GetSafeWeakWrapper());
    SetNetwork(mojom::kMainnetChainId, std::nullopt);
    WaitForTxStorageInitialized(tx_service()->GetTxStorageForTesting());
    SetNetwork(mojom::kMainnetChainId, std::nullopt);

    profile_.SetPermissionControllerDelegate(
        base::WrapUnique(static_cast<permissions::PermissionManager*>(
            PermissionManagerFactory::GetInstance()
                ->BuildServiceInstanceForBrowserContext(browser_context())
                .release())));
  }

  void InitProvider() {
    CHECK(web_contents()->GetPrimaryMainFrame());
    url::Origin origin =
        web_contents()->GetPrimaryMainFrame()->GetLastCommittedOrigin();
    provider_ = std::make_unique<EthereumProviderImpl>(
        host_content_settings_map(), brave_wallet_service_.get(),
        std::make_unique<brave_wallet::BraveWalletProviderDelegateImpl>(
            web_contents(),
            web_contents()->GetPrimaryMainFrame()->GetGlobalId()),
        prefs(), origin);
    observer_ = std::make_unique<TestEventsListener>();
    provider_->Init(observer_->GetReceiver());
  }

  EthTxManager* eth_tx_manager() {
    return static_cast<EthTxManager*>(
        tx_service()->GetTxManager(mojom::CoinType::ETH));
  }

  void SetInterceptor(const std::string& content) {
    url_loader_factory_.SetInterceptor(base::BindLambdaForTesting(
        [&, content](const network::ResourceRequest& request) {
          url_loader_factory_.ClearResponses();
          url_loader_factory_.AddResponse(request.url.spec(), content);
        }));
  }

  void SetSuggestedTokenMetadataInterceptor(const std::string& symbol,
                                            int decimals) {
    const std::string symbol_result = AbiEncodeString(symbol);
    const std::string decimals_result = AbiEncodeUint(decimals);
    url_loader_factory_.SetInterceptor(base::BindLambdaForTesting(
        [=, this](const network::ResourceRequest& request) {
          const auto request_string = GetRpcRequestBody(request);
          url_loader_factory_.ClearResponses();
          if (request_string.find("0x95d89b41") != std::string::npos) {
            url_loader_factory_.AddResponse(
                request.url.spec(),
                "{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":\"" + symbol_result +
                    "\"}");
          } else if (request_string.find("0x313ce567") != std::string::npos) {
            url_loader_factory_.AddResponse(
                request.url.spec(),
                "{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":\"" +
                    decimals_result + "\"}");
          } else {
            RejectUnexpectedRpcRequest(url_loader_factory_, request);
          }
        }));
  }

  void SetNetwork(const std::string& chain_id,
                  const std::optional<::url::Origin>& origin) {
    EXPECT_TRUE(
        json_rpc_service()->SetNetwork(chain_id, mojom::CoinType::ETH, origin));
  }

  void CreateWallet() {
    GetAccountUtils().CreateWallet(kMnemonicDivideCruise, kTestWalletPassword);
  }

  mojom::AccountInfoPtr AddHardwareAccount(const std::string& address) {
    std::vector<mojom::HardwareWalletAccountPtr> hw_accounts;
    hw_accounts.push_back(mojom::HardwareWalletAccount::New(
        address, "m/44'/60'/1'/0/0", "name 1", mojom::HardwareVendor::kLedger,
        "device1", mojom::KeyringId::kDefault));

    auto added_accounts =
        keyring_service()->AddHardwareAccountsSync(std::move(hw_accounts));
    if (added_accounts.empty()) {
      ADD_FAILURE() << "AddHardwareAccountsSync returned no accounts";
      return nullptr;
    }
    return std::move(added_accounts[0]);
  }

  void Unlock() {
    base::test::TestFuture<bool> future;
    keyring_service()->Unlock("brave", future.GetCallback());
    EXPECT_TRUE(future.Get());
  }

  void Lock() { keyring_service()->Lock(); }

  // Events reach the listener over mojo; wait for them explicitly.
  bool WaitForAccountsChanged() {
    return base::test::RunUntil(
        [&] { return observer_->AccountsChangedFired(); });
  }

  bool WaitForMessageEvent() {
    return base::test::RunUntil([&] { return observer_->MessageEventFired(); });
  }

  void SetSelectedAccount(const mojom::AccountIdPtr& account_id) {
    base::test::TestFuture<bool> future;
    keyring_service()->SetSelectedAccount(account_id.Clone(),
                                          future.GetCallback());
    EXPECT_TRUE(future.Get());
  }

  std::vector<std::string> GetAllowedAccounts(
      bool include_accounts_when_locked) {
    std::vector<std::string> addresses;
    for (const auto& account :
         provider()->GetAllowedAccounts(include_accounts_when_locked)) {
      addresses.push_back(base::ToLowerASCII(account->address));
    }
    return addresses;
  }

  std::pair<bool, base::Value> CommonRequestOrSendAsync(
      base::Value input_value,
      bool format_json_rpc_response = false) {
    base::test::TestFuture<mojom::EthereumProviderResponsePtr> future;
    provider()->CommonRequestOrSendAsync(
        std::move(input_value), future.GetCallback(), format_json_rpc_response);
    return ToResponsePair(future.Take());
  }

  std::vector<std::string> RequestEthereumPermissions() {
    std::vector<std::string> allowed_accounts;
    base::test::TestFuture<mojom::EthereumProviderResponsePtr> future;
    provider()->RequestEthereumPermissions(future.GetCallback(), base::Value(),
                                           "");
    auto response = future.Take();
    for (auto& account : response->formed_response.GetList()) {
      allowed_accounts.push_back(account.GetString());
    }
    return allowed_accounts;
  }

  static std::pair<bool, base::Value> ToResponsePair(
      mojom::EthereumProviderResponsePtr response) {
    return std::make_pair(response->reject,
                          std::move(response->formed_response));
  }

  std::pair<bool, base::Value> Enable() {
    base::test::TestFuture<mojom::EthereumProviderResponsePtr> future;
    provider()->Enable(future.GetCallback());
    return ToResponsePair(future.Take());
  }

  std::pair<bool, base::Value> Request(base::Value input) {
    base::test::TestFuture<mojom::EthereumProviderResponsePtr> future;
    provider()->Request(std::move(input), future.GetCallback());
    return ToResponsePair(future.Take());
  }

  std::pair<bool, base::Value> Send(const std::string& method,
                                    base::ListValue params) {
    base::test::TestFuture<mojom::EthereumProviderResponsePtr> future;
    provider()->Send(method, std::move(params), future.GetCallback());
    return ToResponsePair(future.Take());
  }

  std::pair<bool, base::Value> SendAsync(base::Value input) {
    base::test::TestFuture<mojom::EthereumProviderResponsePtr> future;
    provider()->SendAsync(std::move(input), future.GetCallback());
    return ToResponsePair(future.Take());
  }

  ~EthereumProviderImplUnitTest() override = default;

  content::TestWebContents* web_contents() { return web_contents_.get(); }
  BraveWalletService* brave_wallet_service() {
    return brave_wallet_service_.get();
  }
  TxService* tx_service() { return brave_wallet_service_->tx_service(); }
  JsonRpcService* json_rpc_service() {
    return brave_wallet_service_->json_rpc_service();
  }
  KeyringService* keyring_service() {
    return brave_wallet_service_->keyring_service();
  }
  AccountUtils GetAccountUtils() { return AccountUtils(keyring_service()); }
  EthereumProviderImpl* provider() {
    CHECK(provider_);
    return provider_.get();
  }
  content::BrowserContext* browser_context() { return &profile_; }
  PrefService* prefs() { return profile_.GetPrefs(); }
  HostContentSettingsMap* host_content_settings_map() {
    return HostContentSettingsMapFactory::GetForProfile(&profile_);
  }

  void Navigate(const GURL& url) {
    web_contents()->NavigateAndCommit(url);
    InitProvider();
  }

  url::Origin GetOrigin() {
    return web_contents()->GetPrimaryMainFrame()->GetLastCommittedOrigin();
  }

  void CreateBraveWalletTabHelper() {
    ON_CALL(tab_, GetContents())
        .WillByDefault(testing::Return(web_contents_.get()));
    tabs::TabLookupFromWebContents::CreateForWebContents(web_contents_.get(),
                                                         &tab_);
    brave_wallet_tab_helper_ =
        std::make_unique<brave_wallet::BraveWalletTabHelper>(tab_);
  }
  brave_wallet::BraveWalletTabHelper* brave_wallet_tab_helper() {
    return brave_wallet_tab_helper_.get();
  }

  void AddEthereumPermission(const mojom::AccountIdPtr& account_id) {
    EXPECT_TRUE(permissions::BraveWalletPermissionContext::AddPermission(
        blink::PermissionType::BRAVE_ETHEREUM, browser_context(), GetOrigin(),
        account_id->address));
  }

  void ResetEthereumPermission(const mojom::AccountIdPtr& account_id) {
    base::test::TestFuture<bool> future;
    brave_wallet_service_->ResetPermission(
        GetOrigin().Serialize(), account_id.Clone(), future.GetCallback());
    EXPECT_TRUE(future.Get());
  }

  void Web3ClientVersion(std::string* version,
                         mojom::ProviderError* error_out,
                         std::string* error_message_out) {
    if (!version || !error_out || !error_message_out) {
      return;
    }
    base::test::TestFuture<mojom::EthereumProviderResponsePtr> future;
    provider()->Web3ClientVersion(future.GetCallback(), base::Value());
    auto response = future.Take();
    if (response->formed_response.type() == base::Value::Type::STRING) {
      *version = response->formed_response.GetString();
    }
    GetErrorCodeMessage(std::move(response->formed_response), error_out,
                        error_message_out);
  }

  // `statement_block` is everything between the address line and "URI: ";
  // "\n\n" means no statement.
  std::string GetSIWEMessage(const std::string& domain,
                             const std::string& account,
                             const std::string& uri,
                             const std::string& network,
                             std::string_view statement_block = "\n\n") {
    return absl::StrFormat(
        "%s wants you to sign in with your Ethereum account:\n"
        "%s\n"
        "%s"
        "URI: %s\n"
        "Version: 1\n"
        "Chain ID: %s\n"
        "Nonce: 32891756\n"
        "Issued At: 2021-09-30T16:25:24Z)",
        domain, account, statement_block, uri, network);
  }

  void SignMessageHardware(
      bool user_approved,
      const std::string& address,
      const std::string& message,
      const mojom::EthereumSignatureBytesPtr& hardware_signature,
      const std::string& error_in,
      mojom::EthereumSignatureBytesPtr* signature_out,
      mojom::ProviderError* error_out,
      std::string* error_message_out) {
    if (!signature_out || !error_out || !error_message_out) {
      return;
    }

    const size_t previous_size = GetSignMessageQueueSize();
    base::test::TestFuture<mojom::EthereumProviderResponsePtr> future;
    provider()->SignMessage(address, message, future.GetCallback(),
                            base::Value());
    // Wait for EthereumProviderImpl::ContinueSignMessage
    ASSERT_TRUE(WaitForSignMessageRequestOrResponse(previous_size, future));
    brave_wallet_service_->NotifySignMessageRequestProcessed(
        user_approved, brave_wallet_service_->sign_message_id_ - 1,
        hardware_signature.Clone(), error_in);
    auto response = future.Take();
    signature_out->reset();
    if (response->formed_response.type() == base::Value::Type::STRING) {
      auto signature_bytes =
          PrefixedHexStringToBytes(response->formed_response.GetString());
      ASSERT_TRUE(signature_bytes);
      *signature_out =
          mojom::EthereumSignatureBytes::New(std::move(*signature_bytes));
    }
    GetErrorCodeMessage(std::move(response->formed_response), error_out,
                        error_message_out);
  }

  void SignMessage(std::optional<bool> user_approved,
                   const std::string& address,
                   const std::string& message,
                   std::string* signature_out,
                   mojom::ProviderError* error_out,
                   std::string* error_message_out) {
    if (!signature_out || !error_out || !error_message_out) {
      return;
    }

    const size_t previous_size = GetSignMessageQueueSize();
    base::test::TestFuture<mojom::EthereumProviderResponsePtr> future;
    provider()->SignMessage(address, message, future.GetCallback(),
                            base::Value());
    if (user_approved) {
      // Wait for EthereumProviderImpl::ContinueSignMessage
      ASSERT_TRUE(WaitForSignMessageRequestOrResponse(previous_size, future));
      brave_wallet_service_->NotifySignMessageRequestProcessed(
          *user_approved, brave_wallet_service_->sign_message_id_ - 1, nullptr,
          std::nullopt);
    }
    auto response = future.Take();
    signature_out->clear();
    if (response->formed_response.type() == base::Value::Type::STRING) {
      *signature_out = response->formed_response.GetString();
    }
    GetErrorCodeMessage(std::move(response->formed_response), error_out,
                        error_message_out);
  }

  void RecoverAddress(const std::string& message,
                      const std::string& signature,
                      std::string* address_out,
                      mojom::ProviderError* error_out,
                      std::string* error_message_out) {
    if (!address_out || !error_out || !error_message_out) {
      return;
    }

    base::test::TestFuture<mojom::EthereumProviderResponsePtr> future;
    provider()->RecoverAddress(message, signature, future.GetCallback(),
                               base::Value());
    auto response = future.Take();
    address_out->clear();
    if (response->formed_response.type() == base::Value::Type::STRING) {
      *address_out = response->formed_response.GetString();
    }
    GetErrorCodeMessage(std::move(response->formed_response), error_out,
                        error_message_out);
  }

  void SignTypedMessage(std::optional<bool> user_approved,
                        const std::string& address,
                        const std::string& message,
                        const std::vector<uint8_t>& domain_hash,
                        const std::vector<uint8_t>& primary_hash,
                        const std::string& chain_id,
                        mojom::EthSignTypedDataMetaPtr meta,
                        std::string* signature_out,
                        mojom::ProviderError* error_out,
                        std::string* error_message_out) {
    if (!signature_out || !error_out || !error_message_out) {
      return;
    }

    mojom::EthSignTypedDataPtr eth_sign_typed_data =
        mojom::EthSignTypedData::New();
    eth_sign_typed_data->address_param = address;
    eth_sign_typed_data->message_json = message;
    eth_sign_typed_data->meta = std::move(meta);
    eth_sign_typed_data->domain_hash = domain_hash;
    eth_sign_typed_data->primary_hash = primary_hash;
    eth_sign_typed_data->chain_id = chain_id;

    const size_t previous_size = GetSignMessageQueueSize();
    base::test::TestFuture<mojom::EthereumProviderResponsePtr> future;
    provider()->SignTypedMessage(std::move(eth_sign_typed_data),
                                 future.GetCallback(), base::Value());
    if (user_approved) {
      // Wait for EthereumProviderImpl::ContinueSignMessage
      ASSERT_TRUE(WaitForSignMessageRequestOrResponse(previous_size, future));
      brave_wallet_service_->NotifySignMessageRequestProcessed(
          *user_approved, brave_wallet_service_->sign_message_id_ - 1, nullptr,
          std::nullopt);
    }
    auto response = future.Take();
    signature_out->clear();
    if (response->formed_response.type() == base::Value::Type::STRING) {
      *signature_out = response->formed_response.GetString();
    }
    GetErrorCodeMessage(std::move(response->formed_response), error_out,
                        error_message_out);
  }

  void SignTypedMessageV4Request(std::optional<bool> user_approved,
                                 const std::string& address,
                                 base::Value chain_id,
                                 std::string* signature_out,
                                 mojom::ProviderError* error_out,
                                 std::string* error_message_out) {
    if (!signature_out || !error_out || !error_message_out) {
      return;
    }

    auto typed_data = ParseJsonDict(kSignTypedDataV4Json);
    typed_data.SetByDottedPath("domain.chainId", std::move(chain_id));

    base::ListValue params;
    params.Append(address);
    params.Append(base::Value(std::move(typed_data)));

    base::DictValue request;
    request.Set("id", "1");
    request.Set("jsonrpc", "2.0");
    request.Set("method", "eth_signTypedData_v4");
    request.Set("params", std::move(params));

    const size_t previous_size = GetSignMessageQueueSize();
    base::test::TestFuture<mojom::EthereumProviderResponsePtr> future;

    provider()->Request(base::Value(std::move(request)), future.GetCallback());
    if (user_approved) {
      // Wait for EthereumProviderImpl::ContinueSignMessage
      ASSERT_TRUE(WaitForSignMessageRequestOrResponse(previous_size, future));
      brave_wallet_service_->NotifySignMessageRequestProcessed(
          *user_approved, brave_wallet_service_->sign_message_id_ - 1, nullptr,
          std::nullopt);
    }

    auto response = future.Take();
    signature_out->clear();
    if (response->formed_response.type() == base::Value::Type::STRING) {
      *signature_out = response->formed_response.GetString();
    }
    GetErrorCodeMessage(std::move(response->formed_response), error_out,
                        error_message_out);
  }

  // current request id will be returned
  int SignMessageRequest(const std::string& address,
                         const std::string& message) {
    const size_t previous_size = GetSignMessageQueueSize();
    provider()->SignMessage(address, message, base::DoNothing(), base::Value());
    EXPECT_TRUE(base::test::RunUntil(
        [&] { return GetSignMessageQueueSize() > previous_size; }));
    return brave_wallet_service_->sign_message_id_ - 1;
  }

  // Waits until a sign request is queued, or the provider has already answered
  // it (e.g. on an early error).
  bool WaitForSignMessageRequestOrResponse(
      size_t previous_size,
      const base::test::TestFuture<mojom::EthereumProviderResponsePtr>&
          future) {
    return base::test::RunUntil([&] {
      return future.IsReady() || GetSignMessageQueueSize() > previous_size;
    });
  }

  size_t GetSignMessageQueueSize() const {
    return brave_wallet_service_->GetPendingSignMessageRequestsSync().size();
  }

  mojom::SignMessageRequestPtr GetSignMessageQueueFront() const {
    return brave_wallet_service_->GetPendingSignMessageRequestsSync()
        .front()
        .Clone();
  }
  std::vector<mojom::SignMessageErrorPtr> GetPendingSignMessageErrors() const {
    base::test::TestFuture<std::vector<mojom::SignMessageErrorPtr>> future;
    brave_wallet_service_->GetPendingSignMessageErrors(future.GetCallback());
    return future.Take();
  }

  std::vector<mojom::SignMessageRequestPtr> GetPendingSignMessageRequests() {
    return brave_wallet_service_->GetPendingSignMessageRequestsSync();
  }

  std::vector<std::string> GetAddresses() {
    std::vector<std::string> result;
    for (const auto& account_info : keyring_service()->GetAllAccountInfos()) {
      if (account_info->account_id->coin == mojom::CoinType::ETH) {
        result.push_back(account_info->address);
      }
    }
    return result;
  }

  mojom::TransactionInfoPtr GetTransactionInfo(const std::string& meta_id) {
    base::test::TestFuture<mojom::TransactionInfoPtr> future;
    tx_service()->GetTransactionInfo(mojom::CoinType::ETH, meta_id,
                                     future.GetCallback());
    return future.Take();
  }

  std::vector<mojom::TransactionInfoPtr> GetAllTransactionInfo(
      const mojom::AccountIdPtr& account_id,
      const std::string& chain_id) {
    base::test::TestFuture<std::vector<mojom::TransactionInfoPtr>> future;
    tx_service()->GetAllTransactionInfo(mojom::CoinType::ETH, chain_id,
                                        account_id.Clone(),
                                        future.GetCallback());
    return future.Take();
  }

  bool ApproveTransaction(const std::string& chain_id,
                          const std::string& tx_meta_id,
                          mojom::ProviderError* error_out,
                          std::string* error_message_out) {
    base::test::TestFuture<bool, mojom::ProviderErrorUnionPtr,
                           const std::string&>
        future;
    tx_service()->ApproveTransaction(mojom::CoinType::ETH, chain_id, tx_meta_id,
                                     future.GetCallback());
    auto [success, error, error_message] = future.Take();
    if (!error || !error->is_provider_error()) {
      ADD_FAILURE() << "Expected a provider error union";
      return false;
    }
    *error_out = error->get_provider_error();
    *error_message_out = error_message;
    return success;
  }

  void SwitchEthereumChain(const std::string& chain_id,
                           std::optional<bool> user_approved,
                           mojom::ProviderError* error_out,
                           std::string* error_message_out) {
    base::test::TestFuture<mojom::EthereumProviderResponsePtr> future;
    provider_->SwitchEthereumChain(chain_id, future.GetCallback(),
                                   base::Value());
    if (user_approved) {
      const auto request_id = GetPendingSwitchChainRequestId();
      ASSERT_TRUE(request_id);
      json_rpc_service()->NotifySwitchChainRequestProcessed(*request_id,
                                                            *user_approved);
    }
    auto response = future.Take();
    GetErrorCodeMessage(std::move(response->formed_response), error_out,
                        error_message_out);
  }

  void AddSuggestToken(mojom::BlockchainTokenPtr token,
                       bool approved,
                       bool* approved_out,
                       mojom::ProviderError* error_out,
                       std::string* error_message_out) {
    if (token) {
      SetSuggestedTokenMetadataInterceptor(token->symbol, token->decimals);
    }
    base::test::TestFuture<mojom::EthereumProviderResponsePtr> future;
    provider_->AddSuggestToken(token.Clone(), future.GetCallback(),
                               base::Value());
    if (token) {
      // Decimals and symbol are read from the contract before the suggestion
      // is queued and the panel opens.
      ASSERT_TRUE(base::test::RunUntil([&] {
        return GetPendingAddSuggestTokenRequests().size() == 1u &&
               brave_wallet_tab_helper()->IsShowingBubble();
      }));
    }
    auto requests = GetPendingAddSuggestTokenRequests();
    if (!token) {
      ASSERT_TRUE(requests.empty());
    } else {
      ASSERT_EQ(requests.size(), 1u);
      EXPECT_EQ(requests[0]->token->contract_address, token->contract_address);
      EXPECT_EQ(requests[0]->token->symbol, token->symbol);
      EXPECT_EQ(requests[0]->token->decimals, token->decimals);
      EXPECT_TRUE(brave_wallet_tab_helper()->IsShowingBubble());
      brave_wallet_service_->NotifyAddSuggestTokenRequestsProcessed(
          approved, {token->contract_address});
    }
    auto response = future.Take();
    if (response->formed_response.type() == base::Value::Type::BOOLEAN) {
      *approved_out = response->formed_response.GetBool();
    }
    GetErrorCodeMessage(std::move(response->formed_response), error_out,
                        error_message_out);
  }

  std::vector<mojom::AddSuggestTokenRequestPtr>
  GetPendingAddSuggestTokenRequests() const {
    base::test::TestFuture<std::vector<mojom::AddSuggestTokenRequestPtr>>
        future;
    brave_wallet_service_->GetPendingAddSuggestTokenRequests(
        future.GetCallback());
    return future.Take();
  }

  // Returns the id of the only pending switch chain request, or std::nullopt
  // when there is not exactly one.
  std::optional<std::string> GetPendingSwitchChainRequestId() {
    auto requests = json_rpc_service()->GetPendingSwitchChainRequestsSync();
    if (requests.size() != 1u) {
      return std::nullopt;
    }
    return requests[0]->request_id;
  }

 protected:
  content::BrowserTaskEnvironment browser_task_environment_;
  std::unique_ptr<TestEventsListener> observer_;
  network::TestURLLoaderFactory url_loader_factory_;
  std::unique_ptr<EthereumProviderImpl> provider_;

 private:
  TestingPrefServiceSimple local_state_;
  content::TestWebContentsFactory factory_;
  std::unique_ptr<content::TestWebContents> web_contents_;
  tabs::MockTabInterface tab_;
  std::unique_ptr<brave_wallet::BraveWalletTabHelper> brave_wallet_tab_helper_;
  base::ScopedTempDir temp_dir_;
  TestingProfile profile_;

 protected:
  std::unique_ptr<BraveWalletService> brave_wallet_service_;
};

TEST_F(EthereumProviderImplUnitTest, ValidateBrokenPayloads) {
  GURL url("https://brave.com");
  Navigate(url);

  ValidateErrorCode(provider(), R"({"params": []})",
                    mojom::ProviderError::kInvalidParams);
  ValidateErrorCode(provider(), R"({"params": [{}]})",
                    mojom::ProviderError::kInvalidParams);
  ValidateErrorCode(provider(), R"({"params": [{
        "chainName": "Binance1 Smart Chain",
      }]})",
                    mojom::ProviderError::kInvalidParams);
  ValidateErrorCode(provider(), R"({"params": [{
      "chainId": "0x386"
    }]})",
                    mojom::ProviderError::kInvalidParams);
  ValidateErrorCode(provider(), R"({"params": [{
      "rpcUrls": ["https://bsc-dataseed.binance.org/"],
    }]})",
                    mojom::ProviderError::kInvalidParams);
  ValidateErrorCode(provider(), R"({"params": [{
      "chainName": "Binance1 Smart Chain",
      "rpcUrls": ["https://bsc-dataseed.binance.org/"],
    }]})",
                    mojom::ProviderError::kInvalidParams);
}

TEST_F(EthereumProviderImplUnitTest, EmptyDelegate) {
  EthereumProviderImpl provider_impl(
      host_content_settings_map(), brave_wallet_service_.get(), nullptr,
      prefs(), url::Origin::Create(GURL("https://brave.com")));
  ValidateErrorCode(&provider_impl,
                    R"({"params": [{
        "chainId": "0x111",
        "chainName": "Binance1 Smart Chain",
        "rpcUrls": ["https://bsc-dataseed.binance.org/"]
      }]})",
                    mojom::ProviderError::kInternalError);
}

TEST_F(EthereumProviderImplUnitTest, OnAddEthereumChain) {
  GURL url("https://brave.com");
  Navigate(url);

  // Test missing valid rpc URLs.
  base::test::TestFuture<mojom::EthereumProviderResponsePtr> future;
  provider()->AddEthereumChain(ParamsListFromJson(R"({"params": [{
        "chainId": "0x222",
        "chainName": "Bad Chain",
        "rpcUrls": ["ftp://bar"],
      },]})"),
                               future.GetCallback(), base::Value());
  auto response = future.Take();
  mojom::ProviderError error = mojom::ProviderError::kUnknown;
  std::string error_message;
  GetErrorCodeMessage(std::move(response->formed_response), &error,
                      &error_message);
  EXPECT_EQ(error, mojom::ProviderError::kInvalidParams);
  EXPECT_EQ(error_message,
            l10n_util::GetStringUTF8(IDS_WALLET_INVALID_PARAMETERS));
}

TEST_F(EthereumProviderImplUnitTest, OnAddEthereumChainRequestCompletedError) {
  GURL url("https://brave.com");
  Navigate(url);
  base::test::TestFuture<mojom::EthereumProviderResponsePtr> future;
  provider()->AddEthereumChain(ParamsListFromJson(R"({"params": [{
        "chainId": "0x111",
        "chainName": "Binance1 Smart Chain",
        "rpcUrls": ["https://bsc-dataseed.binance.org/"]
      }]})"),
                               future.GetCallback(), base::Value());
  provider()->OnAddEthereumChainRequestCompleted("0x111", "test message");
  provider()->OnAddEthereumChainRequestCompleted("0x111", "test message");
  auto response = future.Take();
  mojom::ProviderError error = mojom::ProviderError::kUnknown;
  std::string error_message;
  GetErrorCodeMessage(std::move(response->formed_response), &error,
                      &error_message);
  EXPECT_EQ(error, mojom::ProviderError::kUserRejectedRequest);
  EXPECT_EQ(error_message, "test message");
}

TEST_F(EthereumProviderImplUnitTest, AddAndApproveTransaction) {
  bool callback_called = false;
  std::string tx_hash;
  CreateWallet();
  auto account_0 = GetAccountUtils().EnsureEthAccount(0);

  GURL url("https://brave.com");
  Navigate(url);
  AddEthereumPermission(account_0->account_id);

  std::string normalized_json_request =
      "{\"id\":\"1\",\"jsonrpc\":\"2.0\",\"method\":\"eth_sendTransaction\","
      "\"params\":[{\"from\":\"" +
      account_0->address +
      "\",\"gasPrice\":\"0x09184e72a000\","
      "\"gas\":\"0x0974\",\"to\":"
      "\"0xbe862ad9abfe6f22bcb087716c7d89a26051f74c\","
      "\"value\":\"0x016345785d8a0000\"}]}";
  provider()->Request(
      ParseJson(normalized_json_request),
      base::BindLambdaForTesting(
          [&](mojom::EthereumProviderResponsePtr response) {
            if (response->formed_response.type() == base::Value::Type::STRING) {
              tx_hash = response->formed_response.GetString();
            }
            mojom::ProviderError error = mojom::ProviderError::kUnknown;
            std::string error_message;
            GetErrorCodeMessage(std::move(response->formed_response), &error,
                                &error_message);
            EXPECT_EQ(error, mojom::ProviderError::kSuccess);
            EXPECT_FALSE(tx_hash.empty());
            EXPECT_TRUE(error_message.empty());
            callback_called = true;
          }));
  // The response is only sent once the tx is approved; wait for the tx to be
  // added instead.
  const auto& chain_id =
      json_rpc_service()->GetChainIdSync(mojom::CoinType::ETH, GetOrigin());
  ASSERT_TRUE(base::test::RunUntil([&] {
    return GetAllTransactionInfo(account_0->account_id, chain_id).size() == 1u;
  }));
  std::vector<mojom::TransactionInfoPtr> infos =
      GetAllTransactionInfo(account_0->account_id, chain_id);
  ASSERT_EQ(infos.size(), 1UL);
  EXPECT_EQ(infos[0]->from_account_id, account_0->account_id);
  EXPECT_EQ(infos[0]->tx_status, mojom::TransactionStatus::Unapproved);
  EXPECT_EQ(infos[0]->tx_hash, tx_hash);
  EXPECT_EQ(infos[0]->chain_id, chain_id);

  auto tx_info = GetTransactionInfo(infos[0]->id);
  ASSERT_TRUE(tx_info);
  EXPECT_EQ(*tx_info, *infos[0]);
  EXPECT_TRUE(GetTransactionInfo("unknown_id").is_null());

  // Set an interceptor and just fake a common response for
  // eth_getTransactionCount and eth_sendRawTransaction
  SetInterceptor("{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":\"0x0\"}");

  mojom::ProviderError error = mojom::ProviderError::kUnknown;
  std::string error_message;

  EXPECT_TRUE(
      ApproveTransaction(chain_id, infos[0]->id, &error, &error_message));
  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));

  EXPECT_EQ(error, mojom::ProviderError::kSuccess);
  EXPECT_TRUE(error_message.empty());
  EXPECT_TRUE(callback_called);
  infos = GetAllTransactionInfo(account_0->account_id, chain_id);
  ASSERT_EQ(infos.size(), 1UL);
  EXPECT_EQ(infos[0]->from_account_id, account_0->account_id);
  EXPECT_EQ(infos[0]->tx_status, mojom::TransactionStatus::Submitted);
  EXPECT_EQ(infos[0]->tx_hash, tx_hash);
}

TEST_F(EthereumProviderImplUnitTest, AddAndApproveTransactionError) {
  // We don't need to check every error type since that is checked by
  // eth_tx_manager_unittest but make sure an error type is handled
  // correctly.
  bool callback_called = false;
  CreateWallet();
  auto account_0 = GetAccountUtils().EnsureEthAccount(0);

  GURL url("https://brave.com");
  Navigate(url);
  AddEthereumPermission(account_0->account_id);
  // Bad address
  std::string normalized_json_request =
      "{\"id\":\"1\",\"jsonrpc\":\"2.0\",\"method\":\"eth_sendTransaction\","
      "\"params\":[{\"from\":\"" +
      account_0->address +
      "\",\"gasPrice\":\"0x09184e72a000\","
      "\"gas\":\"0x0974\",\"to\":\"0xbe8\","
      "\"value\":\"0x016345785d8a0000\"}]}";
  provider()->Request(
      ParseJson(normalized_json_request),
      base::BindLambdaForTesting(
          [&](mojom::EthereumProviderResponsePtr response) {
            std::string hash;
            if (response->formed_response.type() == base::Value::Type::STRING) {
              hash = response->formed_response.GetString();
            }
            mojom::ProviderError error = mojom::ProviderError::kUnknown;
            std::string error_message;
            GetErrorCodeMessage(std::move(response->formed_response), &error,
                                &error_message);
            EXPECT_NE(error, mojom::ProviderError::kSuccess);
            EXPECT_TRUE(hash.empty());
            EXPECT_FALSE(error_message.empty());
            callback_called = true;
          }));
  EXPECT_TRUE(base::test::RunUntil([&] { return callback_called; }));
}

TEST_F(EthereumProviderImplUnitTest, AddAndApproveTransactionNoPermission) {
  bool callback_called = false;
  CreateWallet();
  GURL url("https://brave.com");
  Navigate(url);
  auto account_0 = GetAccountUtils().EnsureEthAccount(0);

  std::string normalized_json_request =
      "{\"id\":\"1\",\"jsonrpc\":\"2.0\",\"method\":\"eth_sendTransaction\","
      "\"params\":[{\"from\":\"" +
      account_0->address +
      "\",\"gasPrice\":\"0x09184e72a000\","
      "\"gas\":\"0x0974\",\"to\":"
      "\"0xbe862ad9abfe6f22bcb087716c7d89a26051f74c\","
      "\"value\":\"0x016345785d8a0000\"}]}";
  provider()->Request(
      ParseJson(normalized_json_request),
      base::BindLambdaForTesting(
          [&](mojom::EthereumProviderResponsePtr response) {
            std::string hash;
            if (response->formed_response.type() == base::Value::Type::STRING) {
              hash = response->formed_response.GetString();
            }
            mojom::ProviderError error = mojom::ProviderError::kUnknown;
            std::string error_message;
            GetErrorCodeMessage(std::move(response->formed_response), &error,
                                &error_message);
            EXPECT_NE(error, mojom::ProviderError::kSuccess);
            EXPECT_TRUE(hash.empty());
            EXPECT_FALSE(error_message.empty());
            callback_called = true;
          }));
  EXPECT_TRUE(base::test::RunUntil([&] { return callback_called; }));
}

TEST_F(EthereumProviderImplUnitTest, AddAndApprove1559Transaction) {
  bool callback_called = false;
  std::string tx_hash;
  CreateWallet();
  auto account_0 = GetAccountUtils().EnsureEthAccount(0);

  GURL url("https://brave.com");
  Navigate(url);
  AddEthereumPermission(account_0->account_id);
  std::string normalized_json_request =
      "{\"id\":\"1\",\"jsonrpc\":\"2.0\",\"method\":\"eth_sendTransaction\","
      "\"params\":[{\"from\":\"" +
      account_0->address +
      "\",\"maxFeePerGas\":\"0x1\",\"maxPriorityFeePerGas\":\"0x1\","
      "\"gas\":\"0x1\",\"to\":\"0xbe862ad9abfe6f22bcb087716c7d89a26051f74c\","
      "\"value\":\"0x00\"}]}";
  provider()->Request(
      ParseJson(normalized_json_request),
      base::BindLambdaForTesting(
          [&](mojom::EthereumProviderResponsePtr response) {
            if (response->formed_response.type() == base::Value::Type::STRING) {
              tx_hash = response->formed_response.GetString();
            }
            mojom::ProviderError error = mojom::ProviderError::kUnknown;
            std::string error_message;
            GetErrorCodeMessage(std::move(response->formed_response), &error,
                                &error_message);
            EXPECT_EQ(error, mojom::ProviderError::kSuccess);
            EXPECT_FALSE(tx_hash.empty());
            EXPECT_TRUE(error_message.empty());
            callback_called = true;
          }));
  // The response is only sent once the tx is approved; wait for the tx to be
  // added instead.
  const auto& chain_id =
      json_rpc_service()->GetChainIdSync(mojom::CoinType::ETH, GetOrigin());
  ASSERT_TRUE(base::test::RunUntil([&] {
    return GetAllTransactionInfo(account_0->account_id, chain_id).size() == 1u;
  }));
  std::vector<mojom::TransactionInfoPtr> infos =
      GetAllTransactionInfo(account_0->account_id, chain_id);
  ASSERT_EQ(infos.size(), 1UL);
  EXPECT_EQ(infos[0]->from_account_id, account_0->account_id);
  EXPECT_EQ(infos[0]->tx_status, mojom::TransactionStatus::Unapproved);
  EXPECT_EQ(infos[0]->tx_hash, tx_hash);
  EXPECT_EQ(infos[0]->chain_id, chain_id);

  // Set an interceptor and just fake a common response for
  // eth_getTransactionCount and eth_sendRawTransaction
  SetInterceptor("{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":\"0x0\"}");

  mojom::ProviderError error = mojom::ProviderError::kUnknown;
  std::string error_message;

  EXPECT_TRUE(
      ApproveTransaction(chain_id, infos[0]->id, &error, &error_message));
  ASSERT_TRUE(base::test::RunUntil([&] { return callback_called; }));

  EXPECT_EQ(error, mojom::ProviderError::kSuccess);
  EXPECT_TRUE(error_message.empty());
  EXPECT_TRUE(callback_called);
  infos = GetAllTransactionInfo(account_0->account_id, chain_id);
  ASSERT_EQ(infos.size(), 1UL);
  EXPECT_EQ(infos[0]->from_account_id, account_0->account_id);
  EXPECT_EQ(infos[0]->tx_status, mojom::TransactionStatus::Submitted);
  EXPECT_EQ(infos[0]->tx_hash, tx_hash);
  EXPECT_EQ(infos[0]->chain_id, chain_id);
}

TEST_F(EthereumProviderImplUnitTest, AddAndApprove1559TransactionNoChainId) {
  CreateWallet();
  auto account_0 = GetAccountUtils().EnsureEthAccount(0);

  GURL url("https://brave.com");
  Navigate(url);
  SetNetwork(mojom::kSepoliaChainId, GetOrigin());

  AddEthereumPermission(account_0->account_id);
  auto json_request = ParseJson(absl::StrFormat(
      R"json(
          {
            "id": "1",
            "jsonrpc": "2.0",
            "method": "eth_sendTransaction",
            "params": [
              {
                "from": "%s",
                "maxFeePerGas": "0x1",
                "maxPriorityFeePerGas": "0x1",
                "gas": "0x1",
                "to": "0xbe862ad9abfe6f22bcb087716c7d89a26051f74c",
                "value": "0x00"
              }
            ]
          }
      )json",
      account_0->address));
  // The responses are only sent once a tx is approved, which this test never
  // does; wait for each tx to be added instead.
  provider()->Request(json_request.Clone(), base::DoNothing());
  ASSERT_TRUE(base::test::RunUntil([&] {
    return GetAllTransactionInfo(account_0->account_id, mojom::kSepoliaChainId)
               .size() == 1u;
  }));
  provider()->Request(json_request.Clone(), base::DoNothing());
  ASSERT_TRUE(base::test::RunUntil([&] {
    return GetAllTransactionInfo(account_0->account_id, mojom::kSepoliaChainId)
               .size() == 2u;
  }));
  std::vector<mojom::TransactionInfoPtr> infos =
      GetAllTransactionInfo(account_0->account_id, mojom::kSepoliaChainId);
  ASSERT_EQ(infos.size(), 2UL);
  ASSERT_TRUE(infos[0]->tx_data_union->is_eth_tx_data_1559());
  EXPECT_EQ(
      infos[0]->tx_data_union->get_eth_tx_data_1559()->base_data->chain_id,
      mojom::kSepoliaChainId);
  EXPECT_EQ(
      infos[1]->tx_data_union->get_eth_tx_data_1559()->base_data->chain_id,
      mojom::kSepoliaChainId);
}

TEST_F(EthereumProviderImplUnitTest, AddAndApprove1559TransactionError) {
  // We don't need to check every error type since that is checked by
  // eth_tx_manager_unittest but make sure an error type is handled
  // correctly.
  bool callback_called = false;
  CreateWallet();
  auto account_0 = GetAccountUtils().EnsureEthAccount(0);

  GURL url("https://brave.com");
  Navigate(url);
  AddEthereumPermission(account_0->account_id);
  std::string normalized_json_request =
      "{\"id\":\"1\",\"jsonrpc\":\"2.0\",\"method\":\"eth_sendTransaction\","
      "\"params\":[{\"from\":\"" +
      account_0->address +
      "\",\"maxFeePerGas\":\"0x0\",\"maxPriorityFeePerGas\":\"0x0\","
      "\"gasPrice\":\"0x01\", "
      "\"gas\":\"0x00\",\"to\":\"0xbe862ad9abfe6f22bcb087716c7d89a26051f74c\","
      "\"value\":\"0x00\"}]}";
  provider()->Request(
      ParseJson(normalized_json_request),
      base::BindLambdaForTesting(
          [&](mojom::EthereumProviderResponsePtr response) {
            std::string tx_hash;
            if (response->formed_response.type() == base::Value::Type::STRING) {
              tx_hash = response->formed_response.GetString();
            }
            mojom::ProviderError error = mojom::ProviderError::kUnknown;
            std::string error_message;
            GetErrorCodeMessage(std::move(response->formed_response), &error,
                                &error_message);
            EXPECT_NE(error, mojom::ProviderError::kSuccess);
            EXPECT_TRUE(tx_hash.empty());
            EXPECT_FALSE(error_message.empty());
            callback_called = true;
          }));
  EXPECT_TRUE(base::test::RunUntil([&] { return callback_called; }));
}

TEST_F(EthereumProviderImplUnitTest, AddAndApprove1559TransactionNoPermission) {
  bool callback_called = false;
  CreateWallet();
  auto account_0 = GetAccountUtils().EnsureEthAccount(0);

  GURL url("https://brave.com");
  Navigate(url);

  std::string normalized_json_request =
      "{\"id\":\"1\",\"jsonrpc\":\"2.0\",\"method\":\"eth_sendTransaction\","
      "\"params\":[{\"from\":\"" +
      account_0->address +
      "\",\"maxFeePerGas\":\"0x0\",\"maxPriorityFeePerGas\":\"0x0\","
      "\"gas\":\"0x00\",\"to\":\"0xbe862ad9abfe6f22bcb087716c7d89a26051f74c\","
      "\"value\":\"0x00\"}]}";
  provider()->Request(
      ParseJson(normalized_json_request),
      base::BindLambdaForTesting(
          [&](mojom::EthereumProviderResponsePtr response) {
            std::string tx_hash;
            if (response->formed_response.type() == base::Value::Type::STRING) {
              tx_hash = response->formed_response.GetString();
            }
            mojom::ProviderError error = mojom::ProviderError::kUnknown;
            std::string error_message;
            GetErrorCodeMessage(std::move(response->formed_response), &error,
                                &error_message);
            EXPECT_NE(error, mojom::ProviderError::kSuccess);
            EXPECT_TRUE(tx_hash.empty());
            EXPECT_FALSE(error_message.empty());
            callback_called = true;
          }));
  EXPECT_TRUE(base::test::RunUntil([&] { return callback_called; }));
}

TEST_F(EthereumProviderImplUnitTest, RequestEthereumPermissionsNoPermission) {
  CreateWallet();
  GetAccountUtils().EnsureEthAccount(0);

  GURL url("https://brave.com");
  Navigate(url);

  // Block the site via "Block sites from accessing the Ethereum provider API"
  // setting (no permission prompt is shown).
  host_content_settings_map()->SetContentSettingDefaultScope(
      url, url, ContentSettingsType::BRAVE_ETHEREUM, CONTENT_SETTING_BLOCK);

  base::test::TestFuture<mojom::EthereumProviderResponsePtr> permission_future;
  provider()->RequestEthereumPermissions(permission_future.GetCallback(),
                                         base::Value(), "");
  auto permission_response = permission_future.Take();
  ASSERT_TRUE(permission_response);
  mojom::ProviderError error = mojom::ProviderError::kUnknown;
  std::string error_message;
  GetErrorCodeMessage(std::move(permission_response->formed_response), &error,
                      &error_message);
  EXPECT_EQ(error, mojom::ProviderError::kUserRejectedRequest);
  EXPECT_EQ(error_message,
            l10n_util::GetStringUTF8(IDS_WALLET_USER_REJECTED_REQUEST));
}

// The provider isn't injected without a wallet, but the request must still fail
// cleanly if one is reset while a page holds a provider.
TEST_F(EthereumProviderImplUnitTest, RequestEthereumPermissionsNoWallet) {
  GURL url("https://brave.com");
  Navigate(url);

  base::test::TestFuture<mojom::EthereumProviderResponsePtr> future;
  provider()->RequestEthereumPermissions(future.GetCallback(), base::Value(),
                                         "");
  auto response = future.Take();
  mojom::ProviderError error = mojom::ProviderError::kUnknown;
  std::string error_message;
  GetErrorCodeMessage(std::move(response->formed_response), &error,
                      &error_message);
  EXPECT_NE(error, mojom::ProviderError::kSuccess);
  EXPECT_FALSE(error_message.empty());
}

TEST_F(EthereumProviderImplUnitTest, RequestEthereumPermissionsWithAccounts) {
  CreateWallet();
  auto account_0 = GetAccountUtils().EnsureEthAccount(0);
  auto account_1 = GetAccountUtils().EnsureEthAccount(1);
  auto account_2 = GetAccountUtils().EnsureEthAccount(2);

  auto address_0 = base::ToLowerASCII(account_0->address);
  auto address_1 = base::ToLowerASCII(account_1->address);

  GURL url("https://brave.com");
  Navigate(url);

  // Allowing 1 account should return that account for allowed accounts
  AddEthereumPermission(account_0->account_id);
  EXPECT_THAT(RequestEthereumPermissions(), ElementsAre(address_0));

  // Multiple accounts can be returned
  AddEthereumPermission(account_1->account_id);
  EXPECT_THAT(RequestEthereumPermissions(), ElementsAre(address_0, address_1));

  // Resetting permissions should return the remaining allowed account
  ResetEthereumPermission(account_1->account_id);
  EXPECT_THAT(RequestEthereumPermissions(), ElementsAre(address_0));

  // Selected account should filter the accounts returned
  AddEthereumPermission(account_1->account_id);
  SetSelectedAccount(account_0->account_id);
  EXPECT_THAT(RequestEthereumPermissions(), ElementsAre(address_0));
  SetSelectedAccount(account_1->account_id);
  EXPECT_THAT(RequestEthereumPermissions(), ElementsAre(address_1));
  SetSelectedAccount(account_2->account_id);
  EXPECT_THAT(RequestEthereumPermissions(), ElementsAre(address_0, address_1));

  // CONTENT_SETTING_BLOCK will rule out previous granted permission.
  host_content_settings_map()->SetContentSettingDefaultScope(
      url, url, ContentSettingsType::BRAVE_ETHEREUM, CONTENT_SETTING_BLOCK);
  base::test::TestFuture<mojom::EthereumProviderResponsePtr> blocked_future;
  provider()->RequestEthereumPermissions(blocked_future.GetCallback(),
                                         base::Value(), "");
  auto blocked_response = blocked_future.Take();
  mojom::ProviderError error = mojom::ProviderError::kUnknown;
  std::string error_message;
  GetErrorCodeMessage(std::move(blocked_response->formed_response), &error,
                      &error_message);
  EXPECT_EQ(error, mojom::ProviderError::kUserRejectedRequest);
  EXPECT_EQ(error_message,
            l10n_util::GetStringUTF8(IDS_WALLET_USER_REJECTED_REQUEST));
  // When CONTENT_SETTING_BLOCK is removed, previously granted permission works
  // again.
  host_content_settings_map()->SetContentSettingDefaultScope(
      url, url, ContentSettingsType::BRAVE_ETHEREUM, CONTENT_SETTING_DEFAULT);
  EXPECT_THAT(RequestEthereumPermissions(), ElementsAre(address_0, address_1));
}

TEST_F(EthereumProviderImplUnitTest, RequestEthereumPermissionsLocked) {
  CreateWallet();
  auto account_0 = GetAccountUtils().EnsureEthAccount(0);
  auto address_0 = base::ToLowerASCII(account_0->address);

  GURL url("https://brave.com");
  Navigate(url);

  // Allowing 1 account should return that account for allowed accounts
  AddEthereumPermission(account_0->account_id);
  Lock();
  // Allowed accounts are empty when locked
  EXPECT_THAT(GetAllowedAccounts(false), IsEmpty());
  EXPECT_THAT(GetAllowedAccounts(true), ElementsAre(address_0));
  base::test::TestFuture<mojom::EthereumProviderResponsePtr> permission_future;
  provider()->RequestEthereumPermissions(permission_future.GetCallback(),
                                         base::Value(), "");
  ASSERT_TRUE(keyring_service()->HasPendingUnlockRequest());
  // Allowed accounts are still empty when locked
  EXPECT_THAT(GetAllowedAccounts(false), IsEmpty());
  EXPECT_THAT(GetAllowedAccounts(true), ElementsAre(address_0));
  Unlock();
  auto permission_response = permission_future.Take();
  ASSERT_TRUE(permission_response);
  ASSERT_TRUE(permission_response->formed_response.is_list());
  std::vector<std::string> allowed_accounts;
  for (const auto& account : permission_response->formed_response.GetList()) {
    allowed_accounts.push_back(account.GetString());
  }

  EXPECT_FALSE(keyring_service()->HasPendingUnlockRequest());
  EXPECT_THAT(allowed_accounts, ElementsAre(address_0));
}

TEST_F(EthereumProviderImplUnitTest, SignMessage) {
  CreateWallet();
  auto account_0 = GetAccountUtils().EnsureEthAccount(0);
  Navigate(GURL("https://brave.com"));
  for (const auto& message : {
           std::string("0x1234"),
           ToHex(GetSIWEMessage("https://brave.com", account_0->address,
                                "https://brave.com/login", "1")),
       }) {
    SCOPED_TRACE(message);
    std::string signature;
    mojom::ProviderError error = mojom::ProviderError::kUnknown;
    std::string error_message;
    SignMessage(std::nullopt, "1234", message, &signature, &error,
                &error_message);
    EXPECT_TRUE(signature.empty());
    EXPECT_EQ(error, mojom::ProviderError::kInvalidParams);
    EXPECT_EQ(error_message,
              l10n_util::GetStringUTF8(IDS_WALLET_INVALID_PARAMETERS));

    SignMessage(std::nullopt, "0x12345678", message, &signature, &error,
                &error_message);
    EXPECT_TRUE(signature.empty());
    EXPECT_EQ(error, mojom::ProviderError::kInvalidParams);
    EXPECT_EQ(error_message,
              l10n_util::GetStringUTF8(IDS_WALLET_INVALID_PARAMETERS));

    SignMessage(std::nullopt, GetAccountUtils().EthUnkownAccount()->address,
                message, &signature, &error, &error_message);
    EXPECT_TRUE(signature.empty());
    EXPECT_EQ(error, mojom::ProviderError::kUnauthorized);
    EXPECT_EQ(error_message, l10n_util::GetStringUTF8(IDS_WALLET_NOT_AUTHED));

    // No permission
    SignMessage(std::nullopt, account_0->address, message, &signature, &error,
                &error_message);
    EXPECT_TRUE(signature.empty());
    EXPECT_EQ(error, mojom::ProviderError::kUnauthorized);
    EXPECT_EQ(error_message, l10n_util::GetStringUTF8(IDS_WALLET_NOT_AUTHED));
    AddEthereumPermission(account_0->account_id);
    SignMessage(true, account_0->address, message, &signature, &error,
                &error_message);

    EXPECT_FALSE(signature.empty());
    EXPECT_EQ(error, mojom::ProviderError::kSuccess);
    EXPECT_TRUE(error_message.empty());

    // User reject request
    SignMessage(false, account_0->address, message, &signature, &error,
                &error_message);
    EXPECT_TRUE(signature.empty());
    EXPECT_EQ(error, mojom::ProviderError::kUserRejectedRequest);
    EXPECT_EQ(error_message,
              l10n_util::GetStringUTF8(IDS_WALLET_USER_REJECTED_REQUEST));

    Lock();

    // nullopt for the first param here because we don't AddSignMessageRequest
    // when there are no accounts returned.
    SignMessage(std::nullopt, account_0->address, message, &signature, &error,
                &error_message);
    EXPECT_TRUE(signature.empty());
    EXPECT_EQ(error, mojom::ProviderError::kUnauthorized);
    EXPECT_EQ(error_message, l10n_util::GetStringUTF8(IDS_WALLET_NOT_AUTHED));

    Unlock();
    ResetEthereumPermission(account_0->account_id);
  }
}

TEST_F(EthereumProviderImplUnitTest,
       SignMessage_PermissionRevokedWhileQueued_RejectedBeforeSigning) {
  CreateWallet();
  auto account_0 = GetAccountUtils().EnsureEthAccount(0);
  Navigate(GURL("https://brave.com"));
  AddEthereumPermission(account_0->account_id);

  const std::string message = "0x1234";
  base::test::TestFuture<mojom::EthereumProviderResponsePtr> response_future;
  provider()->SignMessage(account_0->address, message,
                          response_future.GetCallback(), base::Value());
  ASSERT_TRUE(base::test::RunUntil([&] {
    return !brave_wallet_service()->GetPendingSignMessageRequestsSync().empty();
  }));

  // Revoke the site's authorization while the request is still queued.
  // This triggers the drain, which rejects the request.
  ResetEthereumPermission(account_0->account_id);

  auto [signature, error, error_message] =
      ParseSignMessageResponse(response_future.Take());

  EXPECT_TRUE(signature.empty());
  EXPECT_EQ(error, mojom::ProviderError::kUserRejectedRequest);
  EXPECT_EQ(error_message,
            l10n_util::GetStringUTF8(IDS_WALLET_USER_REJECTED_REQUEST));
}

TEST_F(EthereumProviderImplUnitTest,
       SignMessage_MultipleRequestsPermissionRevoked_AllDrained) {
  CreateWallet();
  auto account_0 = GetAccountUtils().EnsureEthAccount(0);
  Navigate(GURL("https://brave.com"));
  AddEthereumPermission(account_0->account_id);

  const std::string message = "0x1234";
  base::test::TestFuture<mojom::EthereumProviderResponsePtr> response_future1;
  base::test::TestFuture<mojom::EthereumProviderResponsePtr> response_future2;

  provider()->SignMessage(account_0->address, message,
                          response_future1.GetCallback(), base::Value());
  provider()->SignMessage(account_0->address, message,
                          response_future2.GetCallback(), base::Value());
  ASSERT_TRUE(base::test::RunUntil([&] {
    return brave_wallet_service()->GetPendingSignMessageRequestsSync().size() ==
           2u;
  }));

  // Revoke permission — the drain must reject both queued requests.
  ResetEthereumPermission(account_0->account_id);

  std::vector<std::string> signatures;
  std::vector<mojom::ProviderError> errors;
  std::vector<std::string> error_messages;
  for (auto* future : {&response_future1, &response_future2}) {
    auto [signature, error, error_message] =
        ParseSignMessageResponse(future->Take());
    signatures.push_back(std::move(signature));
    errors.push_back(error);
    error_messages.push_back(std::move(error_message));
  }

  ASSERT_EQ(signatures.size(), 2u);
  ASSERT_EQ(errors.size(), 2u);
  ASSERT_EQ(error_messages.size(), 2u);
  for (size_t i = 0; i < 2; ++i) {
    EXPECT_TRUE(signatures[i].empty()) << "i=" << i;
    EXPECT_EQ(errors[i], mojom::ProviderError::kUserRejectedRequest)
        << "i=" << i;
    EXPECT_EQ(error_messages[i],
              l10n_util::GetStringUTF8(IDS_WALLET_USER_REJECTED_REQUEST))
        << "i=" << i;
  }
  EXPECT_TRUE(
      brave_wallet_service()->GetPendingSignMessageRequestsSync().empty());
}

TEST_F(EthereumProviderImplUnitTest,
       PanelEvmTransaction_SitePermissionRevoked_TxKept) {
  CreateWallet();
  auto account_0 = GetAccountUtils().EnsureEthAccount(0);
  Navigate(GURL("https://brave.com"));
  AddEthereumPermission(account_0->account_id);

  auto params = mojom::NewEvmTransactionParams::New(
      mojom::kMainnetChainId, account_0->account_id.Clone(),
      "0xbe862ad9abfe6f22bcb087716c7d89a26051f74c", "0x1", "0x5208",
      std::vector<uint8_t>(), nullptr);
  url_loader_factory_.SetInterceptor(
      base::BindLambdaForTesting([&](const network::ResourceRequest& request) {
        url_loader_factory_.ClearResponses();
        const auto request_string = GetRpcRequestBody(request);
        const auto request_value =
            base::JSONReader::ReadDict(request_string, base::JSON_PARSE_RFC);
        const auto* method =
            request_value ? request_value->FindString("method") : nullptr;
        if (!method) {
          RejectUnexpectedRpcRequest(url_loader_factory_, request);
          return;
        }
        if (*method == "eth_gasPrice") {
          url_loader_factory_.AddResponse(
              request.url.spec(),
              "{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":"
              "\"0x17fcf18321\"}");
        } else if (*method == "eth_feeHistory") {
          url_loader_factory_.AddResponse(request.url.spec(), R"(
              {
                "jsonrpc":"2.0",
                "id":1,
                "result": {
                  "baseFeePerGas": [
                    "0x24beaded75",
                    "0x80D839776"
                  ],
                  "gasUsedRatio": [
                    0.9054214892490816
                  ],
                  "oldestBlock": "0xd6b1b0",
                  "reward": [
                    [
                      "0x3B9ACA00",
                      "0x77359400",
                      "0xB2D05E00"
                    ]
                  ]
                }
              })");
        } else if (*method == "getTokenAccountsByOwner") {
          // Background token discovery; irrelevant to this test.
          url_loader_factory_.AddResponse(
              request.url.spec(),
              R"({"jsonrpc":"2.0","id":1,"result":{"value":[]}})");
        } else {
          RejectUnexpectedRpcRequest(url_loader_factory_, request);
        }
      }));
  base::test::TestFuture<bool, const std::string&, const std::string&>
      add_tx_future;
  tx_service()->AddUnapprovedEvmTransaction(std::move(params),
                                            add_tx_future.GetCallback());
  auto [added, tx_meta_id, add_error] = add_tx_future.Take();
  ASSERT_FALSE(tx_meta_id.empty());
  auto tx_info =
      tx_service()->GetTransactionInfoSync(mojom::CoinType::ETH, tx_meta_id);
  ASSERT_TRUE(tx_info);
  ASSERT_EQ(tx_info->tx_status, mojom::TransactionStatus::Unapproved);

  ResetEthereumPermission(account_0->account_id);

  tx_info =
      tx_service()->GetTransactionInfoSync(mojom::CoinType::ETH, tx_meta_id);
  ASSERT_TRUE(tx_info);
  EXPECT_EQ(tx_info->tx_status, mojom::TransactionStatus::Unapproved);
}

TEST_F(EthereumProviderImplUnitTest, SignMessageWithTypedDataStructure) {
  CreateWallet();
  GURL url("https://brave.com");
  Navigate(url);
  auto account_0 = GetAccountUtils().EnsureEthAccount(0);
  for (const auto& method : {"personal_sign", "eth_sign"}) {
    std::string request_payload_json = absl::StrFormat(
        R"({"id":1, "jsonrpc:": "2.0", "method": "%s",
          "params": ["%s", "{
            \"types\": {
              \"EIP712Domain\": [
                { \"name\": \"name\", \"type\": \"string\" },
                { \"name\": \"version\", \"type\": \"string\" },
                { \"name\": \"chainId\", \"type\": \"uint256\" },
                { \"name\": \"verifyingContract\", \"type\": \"address\" }
              ],
              \"Person\": [
                { \"name\": \"name\", \"type\": \"string\" },
                { \"name\": \"wallet\", \"type\": \"address\" }
              ],
              \"Mail\": [
                { \"name\": \"from\", \"type\": \"Person\" },
                { \"name\": \"to\", \"type\": \"Person\" },
                { \"name\": \"contents\", \"type\": \"string\" }
              ]
            },
            \"primaryType\": \"Mail\",
            \"domain\": {
              \"name\": \"Ether Mail\",
              \"version\": \"1\",
              \"chainId\": 1,
              \"verifyingContract\":
                \"0xCcCCccccCCCCcCCCCCCcCcCccCcCCCcCcccccccC\"
            },
            \"message\": {
              \"from\": { \"name\": \"Cow\",
                \"wallet\": \"0xCD2a3d9F938E13CD947Ec05AbC7FE734Df8DD826\" },
              \"to\": { \"name\": \"Bob\",
                \"wallet\": \"0xbBbBBBBbbBBBbbbBbbBbbbbBBbBbbbbBbBbbBBbB\" },
              \"contents\": \"Hello, Bob!\"
            }
          }"]})",
        method, account_0->address);
    base::DictValue request_payload =
        base::test::ParseJsonDict(request_payload_json);
    auto response = CommonRequestOrSendAsync(ParseJson(request_payload_json));

    mojom::ProviderError error_code;
    std::string error_message;
    GetErrorCodeMessage(std::move(response.second), &error_code,
                        &error_message);
    EXPECT_EQ(response.first, true);
    EXPECT_EQ(error_code, mojom::ProviderError::kInvalidParams);
    EXPECT_EQ(error_message,
              l10n_util::GetStringUTF8(IDS_WALLET_INVALID_PARAMETERS));
  }
}

TEST_F(EthereumProviderImplUnitTest, SigninWithEthereumError) {
  CreateWallet();
  auto account_0 = GetAccountUtils().EnsureEthAccount(0);
  auto account_1 = GetAccountUtils().EnsureEthAccount(1);
  std::string signature;
  mojom::ProviderError error = mojom::ProviderError::kUnknown;
  std::string error_message;
  CreateBraveWalletTabHelper();
  brave_wallet_tab_helper()->SetSkipDelegateForTesting(true);
  Navigate(GURL("https://brave.com"));
  AddEthereumPermission(account_0->account_id);

  struct {
    std::string domain;
    std::string address;
    std::string uri;
    std::string network;
    mojom::SignMessageErrorType siwe_err_type;
    std::string siwe_err_msg;
    std::optional<std::string> chain_id;
    mojom::ProviderError provider_err;
    std::string provider_err_msg;
    std::string statement_block = "\n\n";
  } cases[]{
      {"https://brave.com", account_0->address, "https://brave.com/login",
       "5566", mojom::SignMessageErrorType::kChainIdMismatched,
       l10n_util::GetStringFUTF8(
           IDS_BRAVE_WALLET_SIGN_MESSAGE_MISMATCH_ERR,
           l10n_util::GetStringUTF16(IDS_BRAVE_WALLET_NETWORK),
           base::StrCat({l10n_util::GetStringUTF16(IDS_BRAVE_WALLET_CHAIN_ID),
                         u": 5566"})),
       std::string("5566"), mojom::ProviderError::kInternalError,
       l10n_util::GetStringFUTF8(
           IDS_BRAVE_WALLET_SIGN_MESSAGE_CHAIN_ID_MISMATCH, u"5566")},
      {"https://brave.com", account_1->address, "https://brave.com/login", "1",
       mojom::SignMessageErrorType::kAccountMismatched,
       l10n_util::GetStringFUTF8(
           IDS_BRAVE_WALLET_SIGN_MESSAGE_MISMATCH_ERR,
           l10n_util::GetStringUTF16(IDS_BRAVE_WALLET_ACCOUNT),
           base::ASCIIToUTF16(account_1->address)),
       std::nullopt, mojom::ProviderError::kInternalError,
       l10n_util::GetStringFUTF8(IDS_BRAVE_WALLET_SIGN_MESSAGE_ACCOUNT_MISMATCH,
                                 base::ASCIIToUTF16(account_1->address))},
      {"https://example.com", BreakAddressChecksum(account_0->address),
       "https://brave.com/login", "1",
       mojom::SignMessageErrorType::kDomainMismatched,
       l10n_util::GetStringFUTF8(
           IDS_BRAVE_WALLET_SIGN_MESSAGE_MISMATCH_ERR,
           l10n_util::GetStringUTF16(IDS_BRAVE_WALLET_DOMAIN),
           u"https://example.com"),
       std::nullopt, mojom::ProviderError::kInternalError,
       l10n_util::GetStringFUTF8(IDS_BRAVE_WALLET_SIGN_MESSAGE_DOMAIN_MISMATCH,
                                 u"https://example.com")},
      {"https://example.com", account_0->address, "https://brave.com/login",
       "1", mojom::SignMessageErrorType::kDomainMismatched,
       l10n_util::GetStringFUTF8(
           IDS_BRAVE_WALLET_SIGN_MESSAGE_MISMATCH_ERR,
           l10n_util::GetStringUTF16(IDS_BRAVE_WALLET_DOMAIN),
           u"https://example.com"),
       std::nullopt, mojom::ProviderError::kInternalError,
       l10n_util::GetStringFUTF8(IDS_BRAVE_WALLET_SIGN_MESSAGE_DOMAIN_MISMATCH,
                                 u"https://example.com")},
      {"\nhttps://example.com", account_0->address, "https://brave.com/login",
       "1", mojom::SignMessageErrorType::kDomainMismatched,
       l10n_util::GetStringFUTF8(
           IDS_BRAVE_WALLET_SIGN_MESSAGE_MISMATCH_ERR,
           l10n_util::GetStringUTF16(IDS_BRAVE_WALLET_DOMAIN),
           u"https://example.com"),
       std::nullopt, mojom::ProviderError::kInternalError,
       l10n_util::GetStringFUTF8(IDS_BRAVE_WALLET_SIGN_MESSAGE_DOMAIN_MISMATCH,
                                 u"https://example.com")},
      // An empty statement line parses, so the domain still has to be checked
      // rather than the message being written off as malformed SIWE.
      {"https://example.com", account_0->address, "https://brave.com/login",
       "1", mojom::SignMessageErrorType::kDomainMismatched,
       l10n_util::GetStringFUTF8(
           IDS_BRAVE_WALLET_SIGN_MESSAGE_MISMATCH_ERR,
           l10n_util::GetStringUTF16(IDS_BRAVE_WALLET_DOMAIN),
           u"https://example.com"),
       std::nullopt, mojom::ProviderError::kInternalError,
       l10n_util::GetStringFUTF8(IDS_BRAVE_WALLET_SIGN_MESSAGE_DOMAIN_MISMATCH,
                                 u"https://example.com"),
       "\n\n\n"},
  };
  for (const auto& invalid_case : cases) {
    const std::string& siwe_message = GetSIWEMessage(
        invalid_case.domain, invalid_case.address, invalid_case.uri,
        invalid_case.network, invalid_case.statement_block);
    SCOPED_TRACE(siwe_message);
    SignMessage(true, account_0->address, ToHex(siwe_message), &signature,
                &error, &error_message);
    EXPECT_TRUE(brave_wallet_tab_helper()->IsShowingBubble());
    auto errors = GetPendingSignMessageErrors();
    ASSERT_FALSE(errors.empty());
    EXPECT_EQ(errors.front()->dapp_origin_info,
              MakeDappOriginInfo(GetOrigin()));
    EXPECT_EQ(errors.front()->type, invalid_case.siwe_err_type);
    EXPECT_EQ(errors.front()->localized_err_msg, invalid_case.siwe_err_msg);
    EXPECT_EQ(errors.front()->chain_id, invalid_case.chain_id);

    EXPECT_TRUE(signature.empty());
    EXPECT_EQ(error, invalid_case.provider_err);
    EXPECT_EQ(error_message, invalid_case.provider_err_msg);

    brave_wallet_service_->NotifySignMessageErrorProcessed(errors.front()->id);
  }
}

TEST_F(EthereumProviderImplUnitTest, SigninWithEthereumMalformedIsRejected) {
  CreateWallet();
  auto account_0 = GetAccountUtils().EnsureEthAccount(0);
  CreateBraveWalletTabHelper();
  brave_wallet_tab_helper()->SetSkipDelegateForTesting(true);
  Navigate(GURL("https://brave.com"));
  AddEthereumPermission(account_0->account_id);

  // `statement_block` is everything between the address line and "URI: ";
  // "\n\n" means no statement.
  auto make_siwe_message = [&](std::string_view statement_block,
                               std::string_view chain_id,
                               std::string_view suffix) {
    return absl::StrFormat(
        "app.example wants you to sign in with your Ethereum account:\n"
        "%s\n"
        "%s"
        "URI: https://app.example\n"
        "Version: 1\n"
        "Chain ID: %s\n"
        "Nonce: abcdefgh12345678\n"
        "Issued At: 2026-11-19T00:00:00.000Z%s",
        account_0->address, statement_block, chain_id, suffix);
  };

  // Each test case uses the foreign domain app.example and is rejected by our
  // parser, but the verifiers that dapps use (viem, as the canonical example)
  // still validate it as SIWE. We must prove that we catch these instead of
  // having them fallback to plain EIP-191 signatures.
  const std::string malformed_cases[] = {
      // Trailing newline after the last field.
      make_siwe_message("\n\n", "1", "\n"),
      // Chain ID overflows uint64.
      make_siwe_message("\n\n", "18446744073709551616", ""),
      // Non-ASCII statement.
      make_siwe_message("\nSign in to app.example \xe2\x80\x94 caf\xc3\xa9\n\n",
                        "1", ""),
      // Two blank lines before URI:, one more than an empty statement allows.
      make_siwe_message("\n\n\n\n", "1", ""),
      // Resources entry missing the "- " prefix.
      make_siwe_message("\n\n", "1", "\nResources:\nhttps://a.com"),
      // Trailing bare "-" after a Resources entry.
      make_siwe_message("\n\n", "1", "\nResources:\n- https://a.com\n-"),
      // Newline before the header, which GURL strips when it reads the domain.
      base::StrCat({"\n", make_siwe_message("\n\n", "1", "\n")}),
  };

  std::string signature;
  mojom::ProviderError error = mojom::ProviderError::kUnknown;
  std::string error_message;
  for (const auto& malformed : malformed_cases) {
    SCOPED_TRACE(malformed);
    SignMessage(true, account_0->address, ToHex(malformed), &signature, &error,
                &error_message);

    EXPECT_TRUE(brave_wallet_tab_helper()->IsShowingBubble());

    auto errors = GetPendingSignMessageErrors();
    ASSERT_EQ(errors.size(), 1u);
    EXPECT_EQ(errors.front()->dapp_origin_info,
              MakeDappOriginInfo(GetOrigin()));
    EXPECT_EQ(errors.front()->type,
              mojom::SignMessageErrorType::kSIWEMessageMalformed);
    EXPECT_EQ(errors.front()->localized_err_msg,
              l10n_util::GetStringUTF8(
                  IDS_BRAVE_WALLET_SIGN_MESSAGE_SIWE_MALFORMED_ERR));
    EXPECT_FALSE(errors.front()->chain_id);

    EXPECT_TRUE(signature.empty());
    EXPECT_EQ(error, mojom::ProviderError::kInternalError);
    EXPECT_EQ(error_message, l10n_util::GetStringUTF8(
                                 IDS_BRAVE_WALLET_SIGN_MESSAGE_SIWE_MALFORMED));

    brave_wallet_service_->NotifySignMessageErrorProcessed(errors.front()->id);
  }
}

TEST_F(EthereumProviderImplUnitTest, RecoverAddress) {
  CreateWallet();
  auto account_0 = GetAccountUtils().EnsureEthAccount(0);

  std::string signature;
  mojom::ProviderError error = mojom::ProviderError::kUnknown;
  std::string error_message;
  const std::vector<std::string> addresses = GetAddresses();
  ASSERT_FALSE(addresses.empty());

  std::string message = "0x68656c6c6f20776f726c64";
  GURL url("https://brave.com");
  Navigate(url);
  AddEthereumPermission(account_0->account_id);
  SignMessage(true, addresses[0], message, &signature, &error, &error_message);
  EXPECT_EQ(error, mojom::ProviderError::kSuccess);
  EXPECT_TRUE(error_message.empty());
  // 132 = 65 * 2 chars per byte + 2 chars for 0x
  EXPECT_EQ(signature.size(), 132UL);

  // Keyring can be locked
  Lock();

  std::string out_address;
  RecoverAddress(message, signature, &out_address, &error, &error_message);
  EXPECT_EQ(out_address, addresses[0]);
  EXPECT_EQ(error, mojom::ProviderError::kSuccess);
  EXPECT_TRUE(error_message.empty());

  // Must have hex input at this point
  // text input is converted in ParsePersonalEcRecoverParams
  RecoverAddress("hello world", signature, &out_address, &error,
                 &error_message);
  EXPECT_EQ(out_address, "");
  EXPECT_EQ(error, mojom::ProviderError::kInvalidParams);
  EXPECT_EQ(error_message,
            l10n_util::GetStringUTF8(IDS_WALLET_INVALID_PARAMETERS));

  // Invalid signature
  RecoverAddress(message, "zzzzz", &out_address, &error, &error_message);
  EXPECT_EQ(out_address, "");
  EXPECT_EQ(error, mojom::ProviderError::kInvalidParams);
  EXPECT_EQ(error_message,
            l10n_util::GetStringUTF8(IDS_WALLET_INVALID_PARAMETERS));

  // Signature too long
  signature += "12";
  RecoverAddress("hello world", signature, &out_address, &error,
                 &error_message);
  EXPECT_EQ(out_address, "");
  EXPECT_EQ(error, mojom::ProviderError::kInvalidParams);
  EXPECT_EQ(error_message,
            l10n_util::GetStringUTF8(IDS_WALLET_INVALID_PARAMETERS));
}

TEST_F(EthereumProviderImplUnitTest, SignTypedMessage) {
  EXPECT_EQ(
      json_rpc_service()->GetChainIdSync(mojom::CoinType::ETH, std::nullopt),
      "0x1");
  CreateWallet();
  GURL url("https://brave.com");
  Navigate(url);

  auto account_0 = GetAccountUtils().EnsureEthAccount(0);
  std::string signature;
  mojom::ProviderError error = mojom::ProviderError::kUnknown;
  std::string error_message;
  std::vector<uint8_t> domain_hash = DecodeHexHash(
      "f2cee375fa42b42143804025fc449deafd50cc031ca257e0b194a650a912090f");
  std::vector<uint8_t> primary_hash = DecodeHexHash(
      "c52c0ee5d84264471806290a3f2c4cecfc5490626bf912d01f240d7a274b371e");
  SignTypedMessage(std::nullopt, "1234", "{...}", domain_hash, primary_hash,
                   "0x1", nullptr, &signature, &error, &error_message);
  EXPECT_TRUE(signature.empty());
  EXPECT_EQ(error, mojom::ProviderError::kInvalidParams);
  EXPECT_EQ(error_message,
            l10n_util::GetStringUTF8(IDS_WALLET_INVALID_PARAMETERS));

  SignTypedMessage(std::nullopt, "0x12345678", "{...}", domain_hash,
                   primary_hash, "0x1", nullptr, &signature, &error,
                   &error_message);
  EXPECT_TRUE(signature.empty());
  EXPECT_EQ(error, mojom::ProviderError::kInvalidParams);
  EXPECT_EQ(error_message,
            l10n_util::GetStringUTF8(IDS_WALLET_INVALID_PARAMETERS));

  const std::string address_0 = account_0->address;

  std::string chain_id = "0xaa36a7";
  // not active network
  SignTypedMessage(std::nullopt, address_0, "{...}", domain_hash, primary_hash,
                   chain_id, nullptr, &signature, &error, &error_message);
  EXPECT_TRUE(signature.empty());
  EXPECT_EQ(error, mojom::ProviderError::kInternalError);
  EXPECT_EQ(error_message, l10n_util::GetStringFUTF8(
                               IDS_BRAVE_WALLET_SIGN_MESSAGE_CHAIN_ID_MISMATCH,
                               base::ASCIIToUTF16(chain_id)));

  SignTypedMessage(std::nullopt, address_0, "{...}", domain_hash, primary_hash,
                   "0x1", nullptr, &signature, &error, &error_message);
  EXPECT_TRUE(signature.empty());
  EXPECT_EQ(error, mojom::ProviderError::kUnauthorized);
  EXPECT_EQ(error_message, l10n_util::GetStringUTF8(IDS_WALLET_NOT_AUTHED));

  // No permission
  ASSERT_FALSE(address_0.empty());
  SignTypedMessage(std::nullopt, address_0, "{...}", domain_hash, primary_hash,
                   "0x1", nullptr, &signature, &error, &error_message);
  EXPECT_TRUE(signature.empty());
  EXPECT_EQ(error, mojom::ProviderError::kUnauthorized);
  EXPECT_EQ(error_message, l10n_util::GetStringUTF8(IDS_WALLET_NOT_AUTHED));
  GURL url2("https://brave2.com");
  Navigate(url2);

  AddEthereumPermission(account_0->account_id);
  SignTypedMessage(true, address_0, "{...}", domain_hash, primary_hash, "0x1",
                   nullptr, &signature, &error, &error_message);

  EXPECT_FALSE(signature.empty());
  EXPECT_EQ(error, mojom::ProviderError::kSuccess);
  EXPECT_TRUE(error_message.empty());

  // User reject request
  SignTypedMessage(false, address_0, "{...}", domain_hash, primary_hash, "0x1",
                   nullptr, &signature, &error, &error_message);
  EXPECT_TRUE(signature.empty());
  EXPECT_EQ(error, mojom::ProviderError::kUserRejectedRequest);
  EXPECT_EQ(error_message,
            l10n_util::GetStringUTF8(IDS_WALLET_USER_REJECTED_REQUEST));
  keyring_service()->Lock();

  // nullopt for the first param here because we don't AddSignMessageRequest
  // when here are no accounts returned.
  SignTypedMessage(std::nullopt, address_0, "{...}", domain_hash, primary_hash,
                   "0x1", nullptr, &signature, &error, &error_message);
  EXPECT_TRUE(signature.empty());
  EXPECT_EQ(error, mojom::ProviderError::kUnauthorized);
  EXPECT_EQ(error_message, l10n_util::GetStringUTF8(IDS_WALLET_NOT_AUTHED));
}

TEST_F(EthereumProviderImplUnitTest, SignTypedMessageChainIdForms) {
  // Prove that our code can handle EIP-712 `chainId`s passed as numbers,
  // strings and hex strings, and that this chain is successfully used to reject
  // network mismatches during signing.

  ASSERT_EQ(
      json_rpc_service()->GetChainIdSync(mojom::CoinType::ETH, std::nullopt),
      "0x1");
  CreateWallet();
  auto account_0 = GetAccountUtils().EnsureEthAccount(0);
  GURL url("https://brave.com");
  Navigate(url);
  AddEthereumPermission(account_0->account_id);

  std::string signature;
  mojom::ProviderError error = mojom::ProviderError::kUnknown;
  std::string error_message;

  // Each of these denotes chain 0x1, which is the active network, so the
  // request has to get past the chain id check and be signed.
  std::array<base::Value, 4> matching = {base::Value(1), base::Value("0x1"),
                                         base::Value("0x01"), base::Value("1")};
  for (auto& chain_id : matching) {
    SCOPED_TRACE(chain_id.DebugString());
    SignTypedMessageV4Request(true, account_0->address, std::move(chain_id),
                              &signature, &error, &error_message);
    EXPECT_FALSE(signature.empty());
    EXPECT_EQ(error, mojom::ProviderError::kSuccess);
    EXPECT_TRUE(error_message.empty());
  }

  // Each of these denotes Sepolia, which is not the active network, so the
  // request has to be rejected. The error carries the normalized chain id
  // regardless of the form it arrived in.
  std::array<base::Value, 4> mismatching = {
      base::Value(11155111), base::Value("0xaa36a7"), base::Value("0x00aa36a7"),
      base::Value("11155111")};
  for (auto& chain_id : mismatching) {
    SCOPED_TRACE(chain_id.DebugString());
    // nullopt: the request is rejected before it is ever queued for approval.
    SignTypedMessageV4Request(std::nullopt, account_0->address,
                              std::move(chain_id), &signature, &error,
                              &error_message);
    EXPECT_TRUE(signature.empty());
    EXPECT_EQ(error, mojom::ProviderError::kInternalError);
    EXPECT_EQ(error_message,
              l10n_util::GetStringFUTF8(
                  IDS_BRAVE_WALLET_SIGN_MESSAGE_CHAIN_ID_MISMATCH,
                  base::ASCIIToUTF16(std::string(mojom::kSepoliaChainId))));
    EXPECT_THAT(GetPendingSignMessageRequests(), IsEmpty());
  }
}

TEST_F(EthereumProviderImplUnitTest, SignMessageRequestQueue) {
  CreateWallet();
  auto account_0 = GetAccountUtils().EnsureEthAccount(0);
  std::string hardware = "0xA99D71De40D67394eBe68e4D0265cA6C9D421029";
  auto account_hw = AddHardwareAccount(hardware);
  ASSERT_TRUE(account_hw);

  GURL url("https://brave.com");
  Navigate(url);

  AddEthereumPermission(account_0->account_id);
  AddEthereumPermission(account_hw->account_id);

  // Select account that is not participating in signing process.
  // If there is allowed account which is also selected then only
  // this account may be used for signin process.
  // another_hd_account is not allowed because it has no permission.
  // Also see EthereumProviderImpl.FilterAccountsByPermissionIdentifier method.
  auto account_1 = GetAccountUtils().EnsureEthAccount(1);
  SetSelectedAccount(account_1->account_id);

  const std::string message1 = "0x68656c6c6f20776f726c64";
  const std::string message2 = "0x4120756e69636f646520c68e20737472696e6720c3b1";
  const std::string message3 = "0xbeef03";
  int id1 = SignMessageRequest(account_0->address, message1);
  int id2 = SignMessageRequest(account_0->address, message2);
  int id3 = SignMessageRequest(account_hw->address, message3);

  std::vector<uint8_t> message_bytes1;
  std::vector<uint8_t> message_bytes2;
  std::vector<uint8_t> message_bytes3;
  ASSERT_TRUE(PrefixedHexStringToBytes(message1, &message_bytes1));
  ASSERT_TRUE(PrefixedHexStringToBytes(message2, &message_bytes2));
  ASSERT_TRUE(PrefixedHexStringToBytes(message3, &message_bytes3));
  const std::string message1_in_queue = "hello world";
  const std::string message2_in_queue = "A unicode Ǝ string ñ";
  const std::string message3_in_queue = "0xbeef03";

  ASSERT_EQ(GetSignMessageQueueSize(), 3u);
  EXPECT_EQ(GetSignMessageQueueFront()->id, id1);
  EXPECT_EQ(GetSignMessageQueueFront()
                ->sign_data->get_eth_standard_sign_data()
                ->message,
            message1_in_queue);
  {
    auto queue = GetPendingSignMessageRequests();
    ASSERT_EQ(queue.size(), 3u);
    EXPECT_EQ(queue[0]->id, id1);
    EXPECT_EQ(queue[0]->sign_data->get_eth_standard_sign_data()->message,
              message1_in_queue);
    EXPECT_EQ(queue[1]->id, id2);
    EXPECT_EQ(queue[1]->sign_data->get_eth_standard_sign_data()->message,
              message2_in_queue);
    EXPECT_EQ(queue[2]->id, id3);
    EXPECT_EQ(queue[2]->sign_data->get_eth_standard_sign_data()->message,
              message3_in_queue);
  }

  // wrong order
  brave_wallet_service_->NotifySignMessageRequestProcessed(true, id2, nullptr,
                                                           std::nullopt);
  ASSERT_EQ(GetSignMessageQueueSize(), 3u);
  EXPECT_EQ(GetSignMessageQueueFront()->id, id1);
  EXPECT_EQ(GetSignMessageQueueFront()
                ->sign_data->get_eth_standard_sign_data()
                ->message,
            message1_in_queue);

  brave_wallet_service_->NotifySignMessageRequestProcessed(true, id3, nullptr,
                                                           std::nullopt);
  ASSERT_EQ(GetSignMessageQueueSize(), 3u);
  EXPECT_EQ(GetSignMessageQueueFront()->id, id1);
  EXPECT_EQ(GetSignMessageQueueFront()
                ->sign_data->get_eth_standard_sign_data()
                ->message,
            message1_in_queue);

  brave_wallet_service_->NotifySignMessageRequestProcessed(true, id1, nullptr,
                                                           std::nullopt);
  ASSERT_EQ(GetSignMessageQueueSize(), 2u);
  EXPECT_EQ(GetSignMessageQueueFront()->id, id2);
  EXPECT_EQ(GetSignMessageQueueFront()
                ->sign_data->get_eth_standard_sign_data()
                ->message,
            message2_in_queue);
  {
    auto queue = GetPendingSignMessageRequests();
    ASSERT_EQ(queue.size(), 2u);
    EXPECT_EQ(queue[0]->id, id2);
    EXPECT_EQ(queue[0]->sign_data->get_eth_standard_sign_data()->message,
              message2_in_queue);
    EXPECT_EQ(queue[1]->id, id3);
    EXPECT_EQ(queue[1]->sign_data->get_eth_standard_sign_data()->message,
              message3_in_queue);
  }

  // old id
  brave_wallet_service_->NotifySignMessageRequestProcessed(true, id1, nullptr,
                                                           std::nullopt);
  ASSERT_EQ(GetSignMessageQueueSize(), 2u);
  EXPECT_EQ(GetSignMessageQueueFront()->id, id2);
  EXPECT_EQ(GetSignMessageQueueFront()
                ->sign_data->get_eth_standard_sign_data()
                ->message,
            message2_in_queue);

  brave_wallet_service_->NotifySignMessageRequestProcessed(true, id2, nullptr,
                                                           std::nullopt);
  ASSERT_EQ(GetSignMessageQueueSize(), 1u);
  EXPECT_EQ(GetSignMessageQueueFront()->id, id3);
  EXPECT_EQ(GetSignMessageQueueFront()
                ->sign_data->get_eth_standard_sign_data()
                ->message,
            message3_in_queue);
  {
    auto queue = GetPendingSignMessageRequests();
    ASSERT_EQ(queue.size(), 1u);
    EXPECT_EQ(queue[0]->id, id3);
    EXPECT_EQ(queue[0]->sign_data->get_eth_standard_sign_data()->message,
              message3_in_queue);
  }

  brave_wallet_service_->NotifySignMessageRequestProcessed(true, id3, nullptr,
                                                           std::nullopt);
  EXPECT_EQ(GetSignMessageQueueSize(), 0u);
  EXPECT_EQ(GetPendingSignMessageRequests().size(), 0u);
}

TEST_F(EthereumProviderImplUnitTest, ChainChangedEvent) {
  GURL url("https://brave.com");
  Navigate(url);

  base::test::TestFuture<void> sepolia_changed;
  EXPECT_CALL(*observer_, ChainChangedEvent(mojom::kSepoliaChainId))
      .WillOnce([&] { sepolia_changed.SetValue(); });
  SetNetwork(mojom::kSepoliaChainId, std::nullopt);
  ASSERT_TRUE(sepolia_changed.Wait());
  EXPECT_TRUE(testing::Mock::VerifyAndClearExpectations(observer_.get()));

  // Works a second time
  base::test::TestFuture<void> mainnet_changed;
  EXPECT_CALL(*observer_, ChainChangedEvent(mojom::kMainnetChainId))
      .WillOnce([&] { mainnet_changed.SetValue(); });
  SetNetwork(mojom::kMainnetChainId, std::nullopt);
  ASSERT_TRUE(mainnet_changed.Wait());
  EXPECT_TRUE(testing::Mock::VerifyAndClearExpectations(observer_.get()));

  base::test::TestFuture<void> origin_sepolia_changed;
  EXPECT_CALL(*observer_, ChainChangedEvent(mojom::kSepoliaChainId))
      .WillOnce([&] { origin_sepolia_changed.SetValue(); });
  SetNetwork(mojom::kSepoliaChainId, GetOrigin());
  ASSERT_TRUE(origin_sepolia_changed.Wait());
  EXPECT_TRUE(testing::Mock::VerifyAndClearExpectations(observer_.get()));

  // SetNetwork for other origin will be ignored.
  EXPECT_CALL(*observer_, ChainChangedEvent(testing::_)).Times(0);
  SetNetwork(mojom::kBnbSmartChainMainnetChainId,
             url::Origin::Create(GURL("https://a.com")));
  // Proves a negative (no event is delivered), so there is no completion
  // signal to wait on; drain the queue.
  browser_task_environment_.RunUntilIdle();
  EXPECT_TRUE(testing::Mock::VerifyAndClearExpectations(observer_.get()));
}

TEST_F(EthereumProviderImplUnitTest, AccountsChangedEvent) {
  CreateWallet();
  auto account_0 = GetAccountUtils().EnsureEthAccount(0);
  auto account_1 = GetAccountUtils().EnsureEthAccount(1);
  auto address_0 = base::ToLowerASCII(account_0->address);

  GURL url("https://brave.com");
  Navigate(url);
  EXPECT_FALSE(observer_->AccountsChangedFired());
  AddEthereumPermission(account_0->account_id);
  ASSERT_TRUE(WaitForAccountsChanged());
  EXPECT_THAT(observer_->GetLowercaseAccounts(), ElementsAre(address_0));
  observer_->Reset();

  // Locking the account fires an event change with no accounts
  Lock();
  ASSERT_TRUE(WaitForAccountsChanged());
  EXPECT_EQ(std::vector<std::string>(), observer_->GetLowercaseAccounts());
  observer_->Reset();

  // Unlocking also fires an event wit the same account list as before
  Unlock();
  ASSERT_TRUE(WaitForAccountsChanged());
  EXPECT_THAT(observer_->GetLowercaseAccounts(), ElementsAre(address_0));
  observer_->Reset();

  // Does not fire for a different origin that has no permissions
  Navigate(GURL("https://bravesoftware.com"));
  AddEthereumPermission(account_1->account_id);
  ASSERT_TRUE(WaitForAccountsChanged());
  observer_->Reset();
  SetSelectedAccount(account_0->account_id);
  // Proves a negative (no event is delivered), so there is no completion
  // signal to wait on; drain the queue.
  browser_task_environment_.RunUntilIdle();
  EXPECT_FALSE(observer_->AccountsChangedFired());
}

TEST_F(EthereumProviderImplUnitTest, EthSubscribe) {
  CreateWallet();
  GURL url("https://brave.com");
  Navigate(url);

  // Unsupported subscription type
  std::string request_payload_json =
      R"({"id":1,"jsonrpc:": "2.0","method":"eth_subscribe",
          "params": ["foo"]})";
  auto response = CommonRequestOrSendAsync(ParseJson(request_payload_json));

  mojom::ProviderError error_code;
  std::string error_message;
  GetErrorCodeMessage(std::move(response.second), &error_code, &error_message);
  EXPECT_EQ(response.first, true);
  EXPECT_EQ(error_code, mojom::ProviderError::kInternalError);
  EXPECT_EQ(error_message,
            l10n_util::GetStringUTF8(IDS_WALLET_UNSUPPORTED_SUBSCRIPTION_TYPE));

  url_loader_factory_.SetInterceptor(
      base::BindLambdaForTesting([&](const network::ResourceRequest& request) {
        url_loader_factory_.ClearResponses();

        auto header_value = request.headers.GetHeader("X-Eth-Method");
        std::string content;
        if (header_value == "eth_blockNumber" ||
            header_value == "getBlockHeight") {
          content = R"({"id":1,"jsonrpc":"2.0","result":"0x131131"})";
        } else if (header_value == "eth_getBlockByNumber") {
          content = R"({"id":1,"jsonrpc":"2.0","result":{"difficulty":"0x1"}})";
        } else if (header_value == "getTokenAccountsByOwner") {
          // Background token discovery; irrelevant to this test.
          content = R"({"jsonrpc":"2.0","id":1,"result":{"value":[]}})";
        } else {
          RejectUnexpectedRpcRequest(url_loader_factory_, request);
          return;
        }
        url_loader_factory_.AddResponse(request.url.spec(), content);
      }));

  // Subscribing to newHeads
  request_payload_json =
      R"({"id":1,"jsonrpc:": "2.0","method":"eth_subscribe",
          "params": ["newHeads"]})";
  response = CommonRequestOrSendAsync(ParseJson(request_payload_json));
  EXPECT_EQ(response.first, false);
  ASSERT_TRUE(response.second.is_string());
  std::string first_subscription = *response.second.GetIfString();
  browser_task_environment_.FastForwardBy(
      base::Seconds(kBlockTrackerDefaultTimeInSeconds));
  ASSERT_TRUE(WaitForMessageEvent());
  base::Value rv = observer_->GetLastMessage();
  ASSERT_TRUE(rv.is_dict());
  auto& dict = rv.GetDict();
  std::string* difficulty = dict.FindString("difficulty");
  ASSERT_TRUE(difficulty);
  EXPECT_EQ(*difficulty, "0x1");

  // Make a second subscription
  request_payload_json =
      R"({"id":1,"jsonrpc:": "2.0","method":"eth_subscribe",
          "params": ["newHeads"]})";
  response = CommonRequestOrSendAsync(ParseJson(request_payload_json));
  EXPECT_EQ(response.first, false);
  ASSERT_TRUE(response.second.is_string());
  std::string second_subscription = *response.second.GetIfString();

  // The first unsubscribe should not stop the block tracker
  request_payload_json = absl::StrFormat(R"({"id":1,"jsonrpc:": "2.0",
                              "method":"eth_unsubscribe",
                              "params": ["%s"]})",
                                         first_subscription);
  response = CommonRequestOrSendAsync(ParseJson(request_payload_json));

  const auto& chain_id =
      json_rpc_service()->GetChainIdSync(mojom::CoinType::ETH, GetOrigin());
  EXPECT_TRUE(provider_->eth_block_tracker_.IsRunning(chain_id));

  // The second unsubscribe should stop the block tracker
  request_payload_json = absl::StrFormat(R"({"id":1,"jsonrpc:": "2.0",
                              "method":"eth_unsubscribe",
                              "params": ["%s"]})",
                                         second_subscription);
  response = CommonRequestOrSendAsync(ParseJson(request_payload_json));
  EXPECT_FALSE(provider_->eth_block_tracker_.IsRunning(chain_id));
}

TEST_F(EthereumProviderImplUnitTest, EthSubscribeLogs) {
  CreateWallet();
  GURL url("https://brave.com");
  Navigate(url);

  // Unsupported subscription type
  std::string request_payload_json =
      R"({"id":1,"jsonrpc:": "2.0","method":"eth_subscribe",
          "params": ["foo"]})";
  auto response = CommonRequestOrSendAsync(ParseJson(request_payload_json));

  mojom::ProviderError error_code;
  std::string error_message;
  GetErrorCodeMessage(std::move(response.second), &error_code, &error_message);
  EXPECT_EQ(response.first, true);
  EXPECT_EQ(error_code, mojom::ProviderError::kInternalError);
  EXPECT_EQ(error_message,
            l10n_util::GetStringUTF8(IDS_WALLET_UNSUPPORTED_SUBSCRIPTION_TYPE));

  url_loader_factory_.SetInterceptor(
      base::BindLambdaForTesting([&](const network::ResourceRequest& request) {
        url_loader_factory_.ClearResponses();

        auto header_value = request.headers.GetHeader("X-Eth-Method");
        std::string content;
        if (header_value == "eth_getLogs") {
          content =
              R"({"id":1,"jsonrpc":"2.0","result":[{"address":"0x91",
              "blockHash":"0xe8","blockNumber":"0x10","data":"0x0067",
              "logIndex":"0x0","removed":false,
              "topics":["0x4b","0x06e","0x085"],
              "transactionHash":"0x22f7","transactionIndex":"0x0"}]})";
        } else if (header_value == "getTokenAccountsByOwner") {
          // Background token discovery; irrelevant to this test.
          content = R"({"jsonrpc":"2.0","id":1,"result":{"value":[]}})";
        } else {
          RejectUnexpectedRpcRequest(url_loader_factory_, request);
          return;
        }
        url_loader_factory_.AddResponse(request.url.spec(), content);
      }));

  // Logs subscription with parameters
  request_payload_json =
      R"({"id":1,"jsonrpc:": "2.0","method":"eth_subscribe",
          "params": ["logs"]})";
  response = CommonRequestOrSendAsync(ParseJson(request_payload_json));

  EXPECT_EQ(response.first, false);
  ASSERT_TRUE(response.second.is_string());
  std::string first_subscription = *response.second.GetIfString();
  browser_task_environment_.FastForwardBy(
      base::Seconds(kLogTrackerDefaultTimeInSeconds));
  ASSERT_TRUE(WaitForMessageEvent());
  base::Value rv = observer_->GetLastMessage();
  ASSERT_TRUE(rv.is_dict());

  std::string* address = rv.GetDict().FindString("address");
  ASSERT_TRUE(address);
  EXPECT_EQ(*address, "0x91");

  // Make a second subscription
  request_payload_json =
      R"({"id":1,"jsonrpc:": "2.0","method":"eth_subscribe",
          "params": ["logs"]})";
  response = CommonRequestOrSendAsync(ParseJson(request_payload_json));
  EXPECT_EQ(response.first, false);
  ASSERT_TRUE(response.second.is_string());
  std::string second_subscription = *response.second.GetIfString();

  // The first unsubscribe should not stop the block tracker
  request_payload_json = absl::StrFormat(R"({"id":1,"jsonrpc:": "2.0",
                              "method":"eth_unsubscribe",
                              "params": ["%s"]})",
                                         first_subscription);
  response = CommonRequestOrSendAsync(ParseJson(request_payload_json));
  EXPECT_TRUE(provider_->eth_logs_tracker_.IsRunning());

  // The second unsubscribe should stop the block tracker
  request_payload_json = absl::StrFormat(R"({"id":1,"jsonrpc:": "2.0",
                              "method":"eth_unsubscribe",
                              "params": ["%s"]})",
                                         second_subscription);
  response = CommonRequestOrSendAsync(ParseJson(request_payload_json));
  EXPECT_FALSE(provider_->eth_logs_tracker_.IsRunning());
}

TEST_F(EthereumProviderImplUnitTest, EthSubscribeLogsFiltered) {
  CreateWallet();
  GURL url("https://brave.com");
  Navigate(url);
  url_loader_factory_.SetInterceptor(
      base::BindLambdaForTesting([&](const network::ResourceRequest& request) {
        url_loader_factory_.ClearResponses();

        auto header_value = request.headers.GetHeader("X-Eth-Method");
        ASSERT_TRUE(header_value);

        if (*header_value == "eth_getLogs") {
          const base::DictValue req_body_payload = ParseJsonDict(
              R"({"id":1,"jsonrpc":"2.0","method":"eth_getLogs","params":
[{"address":["0x1111", "0x1112"],"fromBlock":"0x2211","toBlock":"0xab65",
"topics":["0x2edc","0xb832","0x8dc8"]}]})");

          const auto payload =
              ParseJsonDict(request.request_body->elements()
                                ->at(0)
                                .As<network::DataElementBytes>()
                                .AsStringPiece());
          EXPECT_EQ(payload, req_body_payload);
        }
        url_loader_factory_.AddResponse(
            request.url.spec(),
            R"({"id":1,"jsonrpc":"2.0","result":[{"address":"0x91",
                      "blockHash":"0xe8","blockNumber":"0x10","data":"0x0067",
                      "logIndex":"0x0","removed":false,
                      "topics":["0x4b","0x06e","0x085"],
                      "transactionHash":"0x22f7","transactionIndex":"0x0"}]})");
      }));

  // Logs subscription with parameters
  std::string request_payload_json =
      R"({"id":1,"jsonrpc:": "2.0","method":"eth_subscribe",
  "params": ["logs", {"address": ["0x1111", "0x1112"], "fromBlock": "0x2211",
  "toBlock": "0xab65",  "topics":  ["0x2edc", "0xb832", "0x8dc8"]}]})";
  base::DictValue request_payload =
      base::test::ParseJsonDict(request_payload_json);
  std::string error_message;
  auto response = CommonRequestOrSendAsync(ParseJson(request_payload_json));
  EXPECT_EQ(response.first, false);
  ASSERT_TRUE(response.second.is_string());
  std::string subscription = *response.second.GetIfString();
  browser_task_environment_.FastForwardBy(
      base::Seconds(kLogTrackerDefaultTimeInSeconds));
  ASSERT_TRUE(WaitForMessageEvent());
  base::Value rv = observer_->GetLastMessage();
  ASSERT_TRUE(rv.is_dict());

  std::string* address = rv.GetDict().FindString("address");
  ASSERT_TRUE(address);
  EXPECT_EQ(*address, "0x91");

  // The first unsubscribe should not stop the block tracker
  request_payload_json = absl::StrFormat(R"({"id":1,"jsonrpc:": "2.0",
                              "method":"eth_unsubscribe",
                              "params": ["%s"]})",
                                         subscription);
  response = CommonRequestOrSendAsync(ParseJson(request_payload_json));
  EXPECT_FALSE(provider_->eth_logs_tracker_.IsRunning());
}

TEST_F(EthereumProviderImplUnitTest, Web3ClientVersion) {
  std::string expected_version = absl::StrFormat(
      "BraveWallet/v%s", version_info::GetBraveChromiumVersionNumber());
  std::string version;
  mojom::ProviderError error = mojom::ProviderError::kUnknown;
  std::string error_message;
  GURL url("https://brave.com");
  Navigate(url);
  Web3ClientVersion(&version, &error, &error_message);
  EXPECT_EQ(version, expected_version);
  EXPECT_EQ(error, mojom::ProviderError::kSuccess);
  EXPECT_TRUE(error_message.empty());
}

TEST_F(EthereumProviderImplUnitTest, AccountsChangedEventSelectedAccount) {
  CreateWallet();
  auto account_0 = GetAccountUtils().EnsureEthAccount(0);
  auto account_1 = GetAccountUtils().EnsureEthAccount(1);
  auto account_2 = GetAccountUtils().EnsureEthAccount(2);

  auto address_0 = base::ToLowerASCII(account_0->address);
  auto address_1 = base::ToLowerASCII(account_1->address);

  GURL url("https://brave.com");
  Navigate(url);

  // Multiple accounts can be returned
  AddEthereumPermission(account_0->account_id);
  AddEthereumPermission(account_1->account_id);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return observer_->AccountsChangedFired() &&
           observer_->GetLowercaseAccounts().size() == 2u;
  }));
  EXPECT_THAT(observer_->GetLowercaseAccounts(),
              ElementsAre(address_0, address_1));
  observer_->Reset();

  // Changing the selected account only returns that account
  SetSelectedAccount(account_0->account_id);
  ASSERT_TRUE(WaitForAccountsChanged());
  EXPECT_THAT(observer_->GetLowercaseAccounts(), ElementsAre(address_0));
  observer_->Reset();

  // Changing to a different allowed account only returns that account
  SetSelectedAccount(account_1->account_id);
  ASSERT_TRUE(WaitForAccountsChanged());
  EXPECT_THAT(observer_->GetLowercaseAccounts(), ElementsAre(address_1));
  observer_->Reset();

  // Changing gto a not allowed account returns all allowed accounts
  SetSelectedAccount(account_2->account_id);
  ASSERT_TRUE(WaitForAccountsChanged());
  EXPECT_THAT(observer_->GetLowercaseAccounts(),
              ElementsAre(address_0, address_1));
  observer_->Reset();

  // Resetting with multiple accounts works
  ResetEthereumPermission(account_1->account_id);
  ASSERT_TRUE(WaitForAccountsChanged());
  EXPECT_THAT(observer_->GetLowercaseAccounts(), ElementsAre(address_0));
  observer_->Reset();
}

TEST_F(EthereumProviderImplUnitTest, GetAllowedAccounts) {
  CreateWallet();
  auto account_0 = GetAccountUtils().EnsureEthAccount(0);
  auto account_1 = GetAccountUtils().EnsureEthAccount(1);
  auto account_2 = GetAccountUtils().EnsureEthAccount(2);

  GURL url("https://brave.com");
  Navigate(url);

  auto address_0 = base::ToLowerASCII(account_0->address);
  auto address_1 = base::ToLowerASCII(account_1->address);

  // When nothing is allowed, empty array should be returned
  EXPECT_THAT(GetAllowedAccounts(false), IsEmpty());
  EXPECT_THAT(GetAllowedAccounts(true), IsEmpty());

  // Allowing 1 account should return that account for allowed accounts
  AddEthereumPermission(account_0->account_id);
  EXPECT_THAT(GetAllowedAccounts(false), ElementsAre(address_0));
  EXPECT_THAT(GetAllowedAccounts(true), ElementsAre(address_0));

  // Multiple accounts can be returned
  AddEthereumPermission(account_1->account_id);
  EXPECT_THAT(GetAllowedAccounts(false), ElementsAre(address_0, address_1));
  EXPECT_THAT(GetAllowedAccounts(true), ElementsAre(address_0, address_1));

  // Resetting permissions should return the remaining allowed account
  ResetEthereumPermission(account_1->account_id);
  EXPECT_THAT(GetAllowedAccounts(false), ElementsAre(address_0));
  EXPECT_THAT(GetAllowedAccounts(true), ElementsAre(address_0));

  // Locking the keyring does not return any accounts
  Lock();
  EXPECT_THAT(GetAllowedAccounts(false), IsEmpty());
  EXPECT_THAT(GetAllowedAccounts(true), ElementsAre(address_0));

  // Unlocking restores the accounts that were previously allowed
  Unlock();
  EXPECT_THAT(GetAllowedAccounts(false), ElementsAre(address_0));
  EXPECT_THAT(GetAllowedAccounts(true), ElementsAre(address_0));

  // Selected account should filter the accounts returned
  AddEthereumPermission(account_1->account_id);
  SetSelectedAccount(account_0->account_id);
  EXPECT_THAT(GetAllowedAccounts(false), ElementsAre(address_0));
  EXPECT_THAT(GetAllowedAccounts(true), ElementsAre(address_0));
  SetSelectedAccount(account_1->account_id);
  EXPECT_THAT(GetAllowedAccounts(false), ElementsAre(address_1));
  EXPECT_THAT(GetAllowedAccounts(true), ElementsAre(address_1));
  SetSelectedAccount(account_2->account_id);
  EXPECT_THAT(GetAllowedAccounts(false), ElementsAre(address_0, address_1));
  EXPECT_THAT(GetAllowedAccounts(true), ElementsAre(address_0, address_1));

  // Resetting all accounts should return an empty array again
  ResetEthereumPermission(account_0->account_id);
  ResetEthereumPermission(account_1->account_id);
  EXPECT_THAT(GetAllowedAccounts(false), IsEmpty());
  EXPECT_THAT(GetAllowedAccounts(true), IsEmpty());
}

TEST_F(EthereumProviderImplUnitTest, SignMessageHardware) {
  CreateWallet();
  std::string address = "0xA99D71De40D67394eBe68e4D0265cA6C9D421029";
  auto added_hw_account = AddHardwareAccount(address);
  ASSERT_TRUE(added_hw_account);
  mojom::EthereumSignatureBytesPtr signature;
  const mojom::EthereumSignatureBytesPtr expected_signature =
      mojom::EthereumSignatureBytes::New(
          std::vector<uint8_t>{1, 2, 3, 4, 5, 6});
  mojom::ProviderError error = mojom::ProviderError::kUnknown;
  std::string error_message;
  GURL url("https://brave.com");
  Navigate(url);

  AddEthereumPermission(added_hw_account->account_id);

  // success
  SignMessageHardware(true, address, "0x1234", expected_signature, "",
                      &signature, &error, &error_message);
  EXPECT_EQ(signature, expected_signature);
  EXPECT_EQ(error, mojom::ProviderError::kSuccess);
  EXPECT_TRUE(error_message.empty());

  // forwarding errors from javascript
  std::string expected_error = "error text";
  SignMessageHardware(false, address, "0x1234", expected_signature,
                      expected_error, &signature, &error, &error_message);
  EXPECT_EQ(error, mojom::ProviderError::kInternalError);
  EXPECT_EQ(error_message, expected_error);

  // user rejected request
  SignMessageHardware(false, address, "0x1234", expected_signature, "",
                      &signature, &error, &error_message);
  EXPECT_EQ(error, mojom::ProviderError::kUserRejectedRequest);
  EXPECT_EQ(error_message,
            l10n_util::GetStringUTF8(IDS_WALLET_USER_REJECTED_REQUEST));
}

// A hardware account can share its address with a derived account. The request
// must resolve to the allowed (selected) one, not the first match by address.
TEST_F(EthereumProviderImplUnitTest, SignMessageHardwareSharedAddress) {
  CreateWallet();
  auto derived_account = GetAccountUtils().EnsureEthAccount(0);
  auto hw_account = AddHardwareAccount(derived_account->address);
  ASSERT_TRUE(hw_account);
  ASSERT_NE(derived_account->account_id, hw_account->account_id);
  SetSelectedAccount(hw_account->account_id);
  Navigate(GURL("https://brave.com"));
  AddEthereumPermission(hw_account->account_id);

  mojom::EthereumSignatureBytesPtr signature;
  const mojom::EthereumSignatureBytesPtr expected_signature =
      mojom::EthereumSignatureBytes::New(
          std::vector<uint8_t>{1, 2, 3, 4, 5, 6});
  mojom::ProviderError error = mojom::ProviderError::kUnknown;
  std::string error_message;
  SignMessageHardware(true, derived_account->address, "0x1234",
                      expected_signature, "", &signature, &error,
                      &error_message);
  EXPECT_EQ(signature, expected_signature);
  EXPECT_EQ(error, mojom::ProviderError::kSuccess);
  EXPECT_TRUE(error_message.empty());
}

TEST_F(EthereumProviderImplUnitTest, SwitchEthereumChain) {
  // CreateWallet();
  CreateBraveWalletTabHelper();
  Navigate(GURL("https://bravesoftware.com"));
  brave_wallet_tab_helper()->SetSkipDelegateForTesting(true);
  mojom::ProviderError error = mojom::ProviderError::kUnknown;
  std::string error_message;

  // chain doesn't exist yet
  std::string chain_id = "0x111";
  SwitchEthereumChain(chain_id, std::nullopt, &error, &error_message);
  EXPECT_EQ(error, mojom::ProviderError::kUnknownChain);
  EXPECT_EQ(error_message,
            l10n_util::GetStringFUTF8(IDS_WALLET_UNKNOWN_CHAIN,
                                      base::ASCIIToUTF16(chain_id)));
  EXPECT_FALSE(brave_wallet_tab_helper()->IsShowingBubble());

  // already on this chain
  SwitchEthereumChain("0x1", std::nullopt, &error, &error_message);
  EXPECT_EQ(error, mojom::ProviderError::kSuccess);
  EXPECT_TRUE(error_message.empty());
  EXPECT_FALSE(brave_wallet_tab_helper()->IsShowingBubble());

  // user rejected
  ASSERT_NO_FATAL_FAILURE(
      SwitchEthereumChain("0xaa36a7", false, &error, &error_message));
  EXPECT_EQ(error, mojom::ProviderError::kUserRejectedRequest);
  EXPECT_EQ(error_message,
            l10n_util::GetStringUTF8(IDS_WALLET_USER_REJECTED_REQUEST));
  EXPECT_TRUE(brave_wallet_tab_helper()->IsShowingBubble());
  brave_wallet_tab_helper()->CloseBubble();
  EXPECT_FALSE(brave_wallet_tab_helper()->IsShowingBubble());

  // user approved
  ASSERT_NO_FATAL_FAILURE(
      SwitchEthereumChain("0xaa36a7", true, &error, &error_message));
  EXPECT_EQ(error, mojom::ProviderError::kSuccess);
  EXPECT_TRUE(error_message.empty());
  EXPECT_TRUE(brave_wallet_tab_helper()->IsShowingBubble());
  brave_wallet_tab_helper()->CloseBubble();
  EXPECT_FALSE(brave_wallet_tab_helper()->IsShowingBubble());
  EXPECT_EQ(
      json_rpc_service()->GetChainIdSync(mojom::CoinType::ETH, GetOrigin()),
      "0xaa36a7");

  // one request per origin
  base::test::TestFuture<mojom::EthereumProviderResponsePtr> switch_future;
  provider()->SwitchEthereumChain("0x1", switch_future.GetCallback(),
                                  base::Value());
  SwitchEthereumChain("0x1", std::nullopt, &error, &error_message);
  EXPECT_EQ(error, mojom::ProviderError::kUserRejectedRequest);
  EXPECT_EQ(error_message,
            l10n_util::GetStringUTF8(IDS_WALLET_ALREADY_IN_PROGRESS_ERROR));
  const auto request_id = GetPendingSwitchChainRequestId();
  ASSERT_TRUE(request_id);
  json_rpc_service()->NotifySwitchChainRequestProcessed(*request_id, true);
  auto switch_response = switch_future.Take();
  GetErrorCodeMessage(std::move(switch_response->formed_response), &error,
                      &error_message);
  EXPECT_EQ(
      json_rpc_service()->GetChainIdSync(mojom::CoinType::ETH, GetOrigin()),
      "0x1");
}

TEST_F(EthereumProviderImplUnitTest,
       SwitchEthereumChainCustomNetworkRemovedWhilePending) {
  CreateBraveWalletTabHelper();
  Navigate(GURL("https://bravesoftware.com"));
  brave_wallet_tab_helper()->SetSkipDelegateForTesting(true);

  std::string chain_id = "0x123";
  brave_wallet_service()->network_manager()->AddCustomNetwork(
      GetTestNetworkInfo1(chain_id));

  base::test::TestFuture<mojom::EthereumProviderResponsePtr> switch_future;
  provider()->SwitchEthereumChain(chain_id, switch_future.GetCallback(),
                                  base::Value());
  ASSERT_TRUE(brave_wallet_tab_helper()->IsShowingBubble());

  // The custom network is removed while the switch request is still
  // pending, so SetNetwork fails when the switch is later approved.
  const auto request_id = GetPendingSwitchChainRequestId();
  ASSERT_TRUE(request_id);
  base::test::TestFuture<bool> remove_future;
  json_rpc_service()->RemoveChain(chain_id, mojom::CoinType::ETH,
                                  remove_future.GetCallback());
  ASSERT_TRUE(remove_future.Get());

  json_rpc_service()->NotifySwitchChainRequestProcessed(*request_id, true);
  auto switch_response = switch_future.Take();
  mojom::ProviderError error = mojom::ProviderError::kUnknown;
  std::string error_message;
  GetErrorCodeMessage(std::move(switch_response->formed_response), &error,
                      &error_message);

  EXPECT_EQ(error, mojom::ProviderError::kUserRejectedRequest);
  EXPECT_EQ(error_message,
            l10n_util::GetStringUTF8(IDS_WALLET_USER_REJECTED_REQUEST));
  EXPECT_EQ(
      json_rpc_service()->GetChainIdSync(mojom::CoinType::ETH, GetOrigin()),
      mojom::kMainnetChainId);
}

TEST_F(EthereumProviderImplUnitTest, AddEthereumChainSwitchesForInactive) {
  CreateBraveWalletTabHelper();
  Navigate(GURL("https://bravesoftware.com"));
  brave_wallet_tab_helper()->SetSkipDelegateForTesting(true);

  // AddEthereumChain switches for already added networks
  std::string params = R"({"params": [{
        "chainId": "0xaa36a7",
        "chainName": "Sepolia",
        "rpcUrls": ["https://ethereum-sepolia.wallet.brave.com"]
      }]})";
  base::test::TestFuture<mojom::EthereumProviderResponsePtr> future;
  provider()->AddEthereumChain(ParamsListFromJson(params), future.GetCallback(),
                               base::Value());
  EXPECT_TRUE(brave_wallet_tab_helper()->IsShowingBubble());
  const auto request_id = GetPendingSwitchChainRequestId();
  ASSERT_TRUE(request_id);
  json_rpc_service()->NotifySwitchChainRequestProcessed(*request_id, true);
  auto response = future.Take();
  mojom::ProviderError error_code;
  std::string error_message;
  GetErrorCodeMessage(std::move(response->formed_response), &error_code,
                      &error_message);
  EXPECT_EQ(error_code, mojom::ProviderError::kSuccess);
  EXPECT_TRUE(error_message.empty());
  brave_wallet_tab_helper()->CloseBubble();
  EXPECT_FALSE(brave_wallet_tab_helper()->IsShowingBubble());
  EXPECT_EQ(
      json_rpc_service()->GetChainIdSync(mojom::CoinType::ETH, GetOrigin()),
      "0xaa36a7");
}

TEST_F(EthereumProviderImplUnitTest, AddSuggestToken) {
  CreateBraveWalletTabHelper();
  Navigate(GURL("https://brave.com"));
  brave_wallet_tab_helper()->SetSkipDelegateForTesting(true);

  mojom::BlockchainTokenPtr token = mojom::BlockchainToken::New(
      "0x0D8775F648430679A709E98d2b0Cb6250d2887EF", "BAT", "", false, true,
      false, false, mojom::SPLTokenProgram::kUnsupported, false, false, "BAT",
      18, true, "", "", "0x1", mojom::CoinType::ETH,
      mojom::ZCashTokenType::kNone);
  bool approved = false;
  mojom::ProviderError error = mojom::ProviderError::kUnknown;
  std::string error_message;
  AddSuggestToken(token.Clone(), true, &approved, &error, &error_message);
  EXPECT_TRUE(approved);
  EXPECT_EQ(mojom::ProviderError::kSuccess, error);
  EXPECT_TRUE(error_message.empty());

  AddSuggestToken(token.Clone(), false, &approved, &error, &error_message);
  EXPECT_FALSE(approved);
  EXPECT_EQ(mojom::ProviderError::kSuccess, error);
  EXPECT_TRUE(error_message.empty());

  AddSuggestToken(nullptr, true, &approved, &error, &error_message);
  EXPECT_FALSE(approved);
  EXPECT_EQ(mojom::ProviderError::kInvalidParams, error);
  EXPECT_FALSE(error_message.empty());
}

TEST_F(EthereumProviderImplUnitTest, RequestEthCoinbase) {
  GURL initial_url("https://brave1.com");
  Navigate(initial_url);

  // Wallet that is not created should return empty base::Value for eth_coinbase
  std::string request_payload_json =
      R"({"id":1,"jsonrpc:": "2.0","method":"eth_coinbase"})";
  base::DictValue request_payload =
      base::test::ParseJsonDict(request_payload_json);
  auto response = CommonRequestOrSendAsync(ParseJson(request_payload_json));
  EXPECT_EQ(response.first, false);
  EXPECT_EQ(response.second, base::Value());

  CreateWallet();
  auto account_0 = GetAccountUtils().EnsureEthAccount(0);
  auto address_0 = base::ToLowerASCII(account_0->address);

  GURL url("https://brave.com");
  Navigate(url);

  // Fresh wallet should return empty base::Value for eth_coinbase
  response = CommonRequestOrSendAsync(ParseJson(request_payload_json));
  EXPECT_EQ(response.first, false);
  EXPECT_EQ(response.second, base::Value());

  // Allow 1 account
  AddEthereumPermission(account_0->account_id);
  Lock();

  // eth_coinbase account is empty when locked
  response = CommonRequestOrSendAsync(ParseJson(request_payload_json));
  EXPECT_EQ(response.first, false);
  EXPECT_EQ(response.second, base::Value());

  base::test::TestFuture<mojom::EthereumProviderResponsePtr> permission_future;
  provider()->RequestEthereumPermissions(permission_future.GetCallback(),
                                         base::Value(), "");
  ASSERT_TRUE(keyring_service()->HasPendingUnlockRequest());
  // eth_coinbase account is still empty when locked
  response = CommonRequestOrSendAsync(ParseJson(request_payload_json));
  EXPECT_EQ(response.first, false);
  EXPECT_EQ(response.second, base::Value());

  Unlock();
  auto permission_response = permission_future.Take();
  ASSERT_TRUE(permission_response);

  // eth_coinbase should now return the account since the account is
  // allowed and the wallet is unlocked
  response = CommonRequestOrSendAsync(ParseJson(request_payload_json));
  EXPECT_FALSE(keyring_service()->HasPendingUnlockRequest());
  EXPECT_EQ(response.first, false);
  EXPECT_EQ(response.second, base::Value(address_0));
}

TEST_F(EthereumProviderImplUnitTest, ProviderResponseFormat) {
  GURL initial_url("https://brave1.com");
  Navigate(initial_url);

  base::Value input =
      ParseJson(R"({"id":"1","jsonrpc":"2.0","method":"eth_chainId"})");
  const std::string success_rpc_response =
      R"({"jsonrpc":"2.0","id":1,"result":"0x1"})";
  const std::string error_rpc_response =
      R"({"jsonrpc":"2.0","id":1,"error":{"code":-32005,"message":"err"}})";

  // Test provider responses for send, sendAsync are in JsonRpcResponse format.
  // And responses for request are not in JsonRpcResponse format.
  // Success case:
  SetInterceptor(success_rpc_response);
  base::DictValue expected_dict =
      base::test::ParseJsonDict(success_rpc_response);
  // Type of id is string in JsonRpcResponse interface.
  // https://docs.metamask.io/guide/ethereum-provider.html#legacy-methods
  expected_dict.Set("id", "1");
  base::Value expected_value = base::Value(std::move(expected_dict));

  auto response = Send("eth_chainId", base::ListValue());
  EXPECT_FALSE(response.first);
  EXPECT_EQ(response.second, expected_value);

  response = SendAsync(input.Clone());
  EXPECT_FALSE(response.first);
  EXPECT_EQ(response.second, expected_value);

  response = Request(input.Clone());
  EXPECT_FALSE(response.first);
  EXPECT_EQ(response.second, base::Value("0x1"));

  // Error case:
  SetInterceptor(error_rpc_response);
  expected_dict = ParseJsonDict(error_rpc_response);
  expected_dict.Set("id", "1");
  expected_value = base::Value(std::move(expected_dict));

  response = Send("eth_chainId", base::ListValue());
  EXPECT_TRUE(response.first);
  EXPECT_EQ(response.second, expected_value);

  response = SendAsync(input.Clone());
  EXPECT_TRUE(response.first);
  EXPECT_EQ(response.second, expected_value);

  response = Request(input.Clone());
  EXPECT_TRUE(response.first);
  EXPECT_EQ(response.second,
            base::test::ParseJson(R"({"code":-32005,"message":"err"})"));

  // Test provider responses for enable are not in JsonRpcResponse format.
  // Error case:
  response = Enable();
  EXPECT_TRUE(response.first);
  EXPECT_EQ(
      response.second,
      base::test::ParseJson(
          R"({"code": -32603,"message": "An internal error has occurred"})"));

  CreateWallet();
  auto account_0 = GetAccountUtils().EnsureEthAccount(0);
  auto address_0 = base::ToLowerASCII(account_0->address);

  GURL url("https://brave.com");
  Navigate(url);

  // Success case:
  AddEthereumPermission(account_0->account_id);
  response = Enable();
  EXPECT_FALSE(response.first);
  base::ListValue expected_list;
  expected_list.Append(base::Value(address_0));
  EXPECT_EQ(response.second, base::Value(std::move(expected_list)));
}

TEST_F(EthereumProviderImplUnitTest, DeprecatedEncryptionMethods) {
  // Unhandled methods are forwarded to JsonRpcService, which would answer with
  // this result. Seeing it in a response means the method was proxied to the
  // network instead of being rejected locally.
  SetInterceptor(R"({"jsonrpc":"2.0","id":1,"result":"0xdeadbeef"})");

  GURL url("https://brave.com");
  Navigate(url);

  auto expect_rejected = [&](const std::string& request_payload_json) {
    SCOPED_TRACE(request_payload_json);
    auto response = Request(ParseJson(request_payload_json));
    EXPECT_TRUE(response.first);

    mojom::ProviderError error = mojom::ProviderError::kUnknown;
    std::string error_message;
    GetErrorCodeMessage(std::move(response.second), &error, &error_message);
    EXPECT_EQ(error, mojom::ProviderError::kUnsupportedMethod);
    EXPECT_EQ(error_message,
              l10n_util::GetStringUTF8(IDS_WALLET_REQUEST_PROCESSING_ERROR));
  };

  // Rejected with no wallet set up.
  expect_rejected(
      R"({"id":"1","jsonrpc":"2.0","method":"eth_getEncryptionPublicKey",
          "params":["0x6b1Bd828cF8CE051B6282dCFEf6863746E2E1909"]})");
  expect_rejected(
      R"({"id":"1","jsonrpc":"2.0","method":"eth_decrypt",
          "params":["0xdeadbeef","0x6b1Bd828cF8CE051B6282dCFEf6863746E2E1909"]})");

  CreateWallet();
  auto account_0 = GetAccountUtils().EnsureEthAccount(0);
  AddEthereumPermission(account_0->account_id);

  // Still rejected with an unlocked wallet and a permitted account, i.e. the
  // rejection is unconditional and never prompts the user.
  expect_rejected(absl::StrFormat(R"({"id":"1","jsonrpc":"2.0",
                          "method":"eth_getEncryptionPublicKey",
                          "params":["%s"]})",
                                  account_0->address));
  expect_rejected(absl::StrFormat(R"({"id":"1","jsonrpc":"2.0",
                                      "method":"eth_decrypt",
                                      "params":["0xdeadbeef","%s"]})",
                                  account_0->address));
}

}  // namespace brave_wallet
