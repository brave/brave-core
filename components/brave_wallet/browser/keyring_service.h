/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_KEYRING_SERVICE_H_
#define BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_KEYRING_SERVICE_H_

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/containers/span.h"
#include "base/functional/callback.h"
#include "base/gtest_prod_util.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/types/expected.h"
#include "brave/components/brave_wallet/browser/cardano/cardano_hd_keyring.h"
#include "brave/components/brave_wallet/browser/polkadot/polkadot_utils.h"
#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"
#include "brave/components/brave_wallet/common/brave_wallet_constants.h"
#include "brave/components/brave_wallet/common/brave_wallet_types.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"
#include "brave/components/brave_wallet/common/zcash_utils.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/receiver_set.h"
#include "mojo/public/cpp/bindings/remote_set.h"

static_assert(BUILDFLAG(ENABLE_BRAVE_WALLET));
class PrefChangeRegistrar;
class PrefService;

namespace base {
class OneShotTimer;
}

namespace brave_wallet {

class AccountDiscoveryManager;
class AssetDiscoveryManagerUnitTest;
class BitcoinHDKeyring;
class BitcoinHardwareKeyring;
class BitcoinImportKeyring;
class BraveWalletServiceDelegate;
class CardanoHDKeyring;
class EthTransaction;
class EthereumKeyring;
class EthereumProviderImplUnitTest;
class FilTransaction;
class FilecoinKeyring;
class JsonRpcService;
class KeyringServiceUnitTest;
class PasswordEncryptor;
class PolkadotImportKeyring;
class PolkadotKeyring;
class SolanaKeyring;
class SolanaProviderImplUnitTest;
class ZCashKeyring;
struct ZCashOrchardAccountKeys;
struct KeyringSeed;

// Allows tests to set a custom nonce generation callback. Caller is expected to
// keep the callback alive.
void SetCreateNonceCallbackForTesting(
    base::RepeatingCallback<std::array<uint8_t, 12u>()>* callback);

// Allows tests to set a custom salt generation callback. Caller is expected to
// keep the callback alive.
void SetCreateSaltCallbackForTesting(
    base::RepeatingCallback<std::array<uint8_t, 32u>()>* callback);

// This class is not thread-safe and should have single owner
class KeyringService : public mojom::KeyringService {
 public:
  KeyringService(JsonRpcService* json_rpc_service,
                 PrefService* profile_prefs,
                 PrefService* local_state);
  ~KeyringService() override;

  KeyringService(const KeyringService&) = delete;
  KeyringService& operator=(const KeyringService&) = delete;

  void SetDelegate(BraveWalletServiceDelegate* delegate);

  void Bind(mojo::PendingReceiver<mojom::KeyringService> receiver);

  // mojom::KeyringService
  void GenerateMnemonic(int32_t word_count,
                        GenerateMnemonicCallback callback) override;
  void GetWalletMnemonic(const std::string& password,
                         GetWalletMnemonicCallback callback) override;
  void IsWalletCreated(IsWalletCreatedCallback callback) override;
  bool IsWalletCreatedSync();
  void CreateWallet(const std::string& password,
                    CreateWalletCallback callback) override;
  void CreateWalletWithMnemonic(
      const std::string& mnemonic,
      const std::string& password,
      CreateWalletWithMnemonicCallback callback) override;
  void RestoreWallet(const std::string& mnemonic,
                     const std::string& password,
                     bool is_legacy_eth_seed_format,
                     RestoreWalletCallback callback) override;
  bool RestoreWalletSync(const std::string& mnemonic,
                         const std::string& password,
                         bool is_legacy_eth_seed_format);
  void VerifyMnemonicForRecovery(
      const std::string& mnemonic,
      bool is_legacy_eth_seed_format,
      VerifyMnemonicForRecoveryCallback callback) override;
  void RecoverWallet(const std::string& mnemonic,
                     const std::string& new_password,
                     bool is_legacy_eth_seed_format,
                     bool allow_imported_account_removal,
                     RecoverWalletCallback callback) override;
  void Unlock(const std::string& password, UnlockCallback callback) override;
  bool UnlockSync(const std::string& password);
  void Lock() override;
  void IsLocked(IsLockedCallback callback) override;
  void AddAccount(mojom::CoinType coin,
                  mojom::KeyringId keyring_id,
                  const std::string& account_name,
                  AddAccountCallback callback) override;
  mojom::AccountInfoPtr AddAccountSync(mojom::CoinType coin,
                                       mojom::KeyringId keyring_id,
                                       const std::string& account_name);

  void CreateDefaultAccountsForSelectedNetworks(
      std::vector<mojom::AddAccountArgsPtr> account_args,
      CreateDefaultAccountsForSelectedNetworksCallback callback) override;

  void EncodePrivateKeyForExport(
      mojom::AccountIdPtr account_id,
      const std::string& password,
      EncodePrivateKeyForExportCallback callback) override;
  void EncodePolkadotKeyForExport(
      mojom::AccountIdPtr account_id,
      const std::string& password,
      const std::string& encryption_password,
      EncodePrivateKeyForExportCallback callback) override;
  void ImportEthereumAccount(const std::string& account_name,
                             const std::string& private_key,
                             ImportEthereumAccountCallback callback) override;
  void ImportSolanaAccount(const std::string& account_name,
                           const std::string& private_key,
                           ImportSolanaAccountCallback callback) override;
  void ImportEthereumAccountFromJson(
      const std::string& account_name,
      const std::string& password,
      const std::string& json,
      ImportEthereumAccountFromJsonCallback callback) override;
  void ImportFilecoinAccount(const std::string& account_name,
                             const std::string& private_key,
                             const std::string& network,
                             ImportFilecoinAccountCallback callback) override;
  void ImportBitcoinAccount(const std::string& account_name,
                            const std::string& payload,
                            const std::string& network,
                            ImportBitcoinAccountCallback callback) override;
  mojom::AccountInfoPtr ImportBitcoinAccountSync(
      const std::string& account_name,
      const std::string& payload,
      const std::string& network);
  void ImportPolkadotAccount(const std::string& account_name,
                             const std::string& json_export,
                             const std::string& password,
                             const std::string& network,
                             ImportPolkadotAccountCallback callback) override;
  mojom::AccountInfoPtr ImportPolkadotAccountSync(
      const std::string& account_name,
      const std::string& json_export,
      const std::string& password,
      const std::string& network);
  void AddHardwareAccounts(std::vector<mojom::HardwareWalletAccountPtr> info,
                           AddHardwareAccountsCallback callback) override;
  std::vector<mojom::AccountInfoPtr> AddHardwareAccountsSync(
      std::vector<mojom::HardwareWalletAccountPtr> info);
  void AddBitcoinHardwareAccount(
      mojom::HardwareWalletAccountPtr info,
      AddBitcoinHardwareAccountCallback callback) override;
  mojom::AccountInfoPtr AddBitcoinHardwareAccountSync(
      mojom::HardwareWalletAccountPtr info);
  void RemoveAccount(mojom::AccountIdPtr account_id,
                     const std::string& password,
                     RemoveAccountCallback callback) override;
  void IsWalletBackedUp(IsWalletBackedUpCallback callback) override;
  bool IsWalletBackedUpSync();
  void NotifyWalletBackupComplete() override;
  void SetAccountName(mojom::AccountIdPtr account_id,
                      const std::string& name,
                      SetAccountNameCallback callback) override;
  void GetHiddenAccounts(GetHiddenAccountsCallback callback) override;
  virtual std::vector<mojom::AccountInfoPtr> GetHiddenAccountsSync();
  bool CanHideAccount(const mojom::AccountId& account_id) const;
  void CanHideAccount(mojom::AccountIdPtr account_id,
                      CanHideAccountCallback callback) override;
  void AddHiddenAccount(mojom::AccountIdPtr account_id,
                        AddHiddenAccountCallback callback) override;
  void RemoveHiddenAccounts(std::vector<mojom::AccountIdPtr> account_ids,
                            RemoveHiddenAccountsCallback callback) override;
  void Reset(bool notify_observer = true);
  void SignTransactionByDefaultKeyring(const mojom::AccountIdPtr& account_id,
                                       EthTransaction* tx);
  std::optional<std::string> SignTransactionByFilecoinKeyring(
      const mojom::AccountIdPtr& account_id,
      const FilTransaction& tx);
  std::optional<std::string> GetDiscoveryAddress(mojom::KeyringId keyring_id,
                                                 int index);

  base::expected<std::vector<uint8_t>, std::string> SignMessageByDefaultKeyring(
      const mojom::AccountIdPtr& account_id,
      base::span<const uint8_t> message,
      bool is_eip712);

  std::vector<uint8_t> SignMessageBySolanaKeyring(
      const mojom::AccountIdPtr& account_id,
      base::span<const uint8_t> message);
  std::optional<std::string> RecoverAddressByDefaultKeyring(
      base::span<const uint8_t> message,
      base::span<const uint8_t> eth_signature);

  void AddAccountsWithDefaultName(const mojom::CoinType& coin_type,
                                  mojom::KeyringId keyring_id,
                                  size_t number);

  bool IsLockedSync();
  bool HasPendingUnlockRequest() const;
  void RequestUnlock();

  void AddObserver(
      ::mojo::PendingRemote<mojom::KeyringServiceObserver> observer) override;
  void NotifyUserInteraction() override;
  void GetAllAccounts(GetAllAccountsCallback callback) override;
  mojom::AllAccountsInfoPtr GetAllAccountsSync();
  void SetSelectedAccount(mojom::AccountIdPtr account_id,
                          SetSelectedAccountCallback callback) override;
  bool SetSelectedAccountSync(mojom::AccountIdPtr account_id);
  void GetAutoLockMinutes(GetAutoLockMinutesCallback callback) override;
  void SetAutoLockMinutes(int32_t minutes,
                          SetAutoLockMinutesCallback callback) override;
  void IsStrongPassword(const std::string& password,
                        IsStrongPasswordCallback callback) override;
  void ValidatePassword(const std::string& password,
                        ValidatePasswordCallback callback) override;
  void GetChecksumEthAddress(const std::string& address,
                             GetChecksumEthAddressCallback callback) override;
  void HasPendingUnlockRequest(
      HasPendingUnlockRequestCallback callback) override;

  void UpdateNextUnusedAddressForBitcoinAccount(
      const mojom::AccountIdPtr& account_id,
      std::optional<uint32_t> next_receive_index,
      std::optional<uint32_t> next_change_index);
  mojom::BitcoinAccountInfoPtr GetBitcoinAccountInfo(
      const mojom::AccountIdPtr& account_id);
  std::optional<std::vector<mojom::BitcoinAddressPtr>> GetBitcoinAddresses(
      const mojom::AccountIdPtr& account_id);
  mojom::BitcoinAddressPtr GetBitcoinAddress(
      const mojom::AccountIdPtr& account_id,
      const mojom::BitcoinKeyIdPtr& key_id);
  mojom::BitcoinAddressPtr GetBitcoinAccountDiscoveryAddress(
      const mojom::KeyringId keyring_id,
      uint32_t account_index,
      const mojom::BitcoinKeyIdPtr& key_id);
  std::optional<std::vector<uint8_t>> GetBitcoinPubkey(
      const mojom::AccountIdPtr& account_id,
      const mojom::BitcoinKeyIdPtr& key_id);
  std::optional<std::vector<uint8_t>> SignMessageByBitcoinKeyring(
      const mojom::AccountIdPtr& account_id,
      const mojom::BitcoinKeyIdPtr& key_id,
      base::span<const uint8_t, 32> message);

  /* ZCash */
  // ZCash account birthday represents block in the blockchain where
  // account was used at first time. It is used as a start index when
  // zcash blockchain is being scanned.
  bool SetZCashAccountBirthday(
      const mojom::AccountIdPtr& account_id,
      mojom::ZCashAccountShieldBirthdayPtr account_birthday);
  bool GetZCashIronwoodSyncStateReset(const mojom::AccountIdPtr& account_id);
  bool SetZCashIronwoodSyncStateReset(const mojom::AccountIdPtr& account_id,
                                      bool value);
  void UpdateNextUnusedAddressForZCashAccount(
      const mojom::AccountIdPtr& account_id,
      std::optional<uint32_t> next_receive_index,
      std::optional<uint32_t> next_change_index);
  mojom::ZCashAccountInfoPtr GetZCashAccountInfo(
      const mojom::AccountIdPtr& account_id);
  std::optional<std::vector<uint8_t>> SignMessageByZCashKeyring(
      const mojom::AccountIdPtr& account_id,
      const mojom::ZCashKeyIdPtr& key_id,
      const base::span<const uint8_t, 32> message);
  mojom::ZCashAddressPtr GetZCashAddress(const mojom::AccountIdPtr& account_id,
                                         const mojom::ZCashKeyId& key_id);
  std::optional<std::vector<mojom::ZCashAddressPtr>> GetZCashAddresses(
      const mojom::AccountIdPtr& account_id);
  std::optional<std::vector<uint8_t>> GetZCashPubKey(
      const mojom::AccountIdPtr& account_id,
      const mojom::ZCashKeyIdPtr& key_id);
  std::optional<OrchardAddrRawPart> GetOrchardRawBytes(
      const mojom::AccountIdPtr& account_id,
      const mojom::ZCashKeyIdPtr& key_id);
  std::optional<OrchardFullViewKey> GetOrchardFullViewKey(
      const mojom::AccountIdPtr& account_id);
  std::optional<OrchardSpendingKey> GetOrchardSpendingKey(
      const mojom::AccountIdPtr& account_id);

  // Derives the Orchard keys of a ZCash account from `seed` out of process
  // (the wasm ZCash core); replies with nothing on failure.
  using ZCashOrchardKeysDeriver = base::RepeatingCallback<void(
      base::span<const uint8_t> seed,
      bool testnet,
      uint32_t account,
      base::OnceCallback<void(std::optional<ZCashOrchardAccountKeys>)>)>;
  // ZCash keyrings created after this get their Orchard keys from `deriver`
  // instead of deriving them in the browser. Until the keys of an account
  // arrive its Orchard getters return nothing; observers get AccountsChanged
  // when they do.
  void SetZCashOrchardKeysDeriver(ZCashOrchardKeysDeriver deriver);

  void UpdateNextUnusedAddressForCardanoAccount(
      const mojom::AccountIdPtr& account_id,
      std::optional<uint32_t> next_external_index,
      std::optional<uint32_t> next_internal_index);
  mojom::CardanoAccountInfoPtr GetCardanoAccountInfo(
      const mojom::AccountIdPtr& account_id);
  std::optional<std::vector<mojom::CardanoAddressPtr>> GetCardanoAddresses(
      const mojom::AccountIdPtr& account_id);
  mojom::CardanoAddressPtr GetCardanoAddress(
      const mojom::AccountIdPtr& account_id,
      const mojom::CardanoKeyIdPtr& payment_key_id);
  std::optional<CardanoSignMessageResult> SignMessageByCardanoKeyring(
      const mojom::AccountIdPtr& account_id,
      const mojom::CardanoKeyIdPtr& key_id,
      base::span<const uint8_t> message);
  std::optional<base::DictValue> SignCip30MessageByCardanoKeyring(
      const mojom::AccountIdPtr& account_id,
      const mojom::CardanoKeyIdPtr& key_id,
      base::span<const uint8_t> message);

  // Polkadot
  std::optional<std::array<uint8_t, kPolkadotSubstrateAccountIdSize>>
  GetPolkadotPubKey(const mojom::AccountIdPtr& account_id);

  std::optional<std::array<uint8_t, kSr25519SignatureSize>>
  SignMessageByPolkadotKeyring(const mojom::AccountIdPtr& account_id,
                               base::span<const uint8_t> message);

  // Sets if autolock timer is enabled.
  // Typically is set to false or left unset in tests to prevent auto-locking
  // during tests.
  // Must not be called more than once.
  void SetAutolockEnabled(bool enabled);

  void set_wallet_reset_cb(base::RepeatingClosure cb) {
    wallet_reset_cb_ = std::move(cb);
  }

  const std::vector<mojom::AccountInfoPtr>& GetAllAccountInfos();
  mojom::AccountInfoPtr FindAccount(const mojom::AccountIdPtr& account_id);
  // Returns null when no account has `unique_key`.
  mojom::AccountInfoPtr FindAccountByUniqueKey(std::string_view unique_key);
  mojom::AccountInfoPtr GetSelectedWalletAccount();
  mojom::AccountInfoPtr GetSelectedEthereumDappAccount();
  mojom::AccountInfoPtr GetSelectedSolanaDappAccount();
  mojom::AccountInfoPtr GetSelectedCardanoDappAccount();
  mojom::AccountInfoPtr GetSelectedPolkadotDappAccount();
  void MaybeFixAccountSelection();

 private:
  FRIEND_TEST_ALL_PREFIXES(KeyringServiceUnitTest, GetOrCreateNonceForKeyring);
  FRIEND_TEST_ALL_PREFIXES(KeyringServiceUnitTest, GetOrCreateSaltForKeyring);
  FRIEND_TEST_ALL_PREFIXES(KeyringServiceUnitTest, CreateEncryptorForKeyring);
  FRIEND_TEST_ALL_PREFIXES(KeyringServiceUnitTest, CreateDefaultKeyring);
  FRIEND_TEST_ALL_PREFIXES(KeyringServiceUnitTest,
                           LazyCreateFilecoinKeyringFromImport);
  FRIEND_TEST_ALL_PREFIXES(KeyringServiceUnitTest,
                           CreateDefaultKeyringInternal);
  FRIEND_TEST_ALL_PREFIXES(KeyringServiceUnitTest, RestoreDefaultKeyring);
  FRIEND_TEST_ALL_PREFIXES(KeyringServiceUnitTest, UnlockResumesDefaultKeyring);
  FRIEND_TEST_ALL_PREFIXES(KeyringServiceUnitTest, GetWalletMnemonic);
  FRIEND_TEST_ALL_PREFIXES(KeyringServiceUnitTest, LockAndUnlock);
  FRIEND_TEST_ALL_PREFIXES(KeyringServiceUnitTest, Reset);
  FRIEND_TEST_ALL_PREFIXES(KeyringServiceUnitTest, AccountMetasForKeyring);
  FRIEND_TEST_ALL_PREFIXES(KeyringServiceUnitTest, CreateAndRestoreWallet);
  FRIEND_TEST_ALL_PREFIXES(KeyringServiceUnitTest, AddAccount);
  FRIEND_TEST_ALL_PREFIXES(KeyringServiceUnitTest, ImportedAccounts);
  FRIEND_TEST_ALL_PREFIXES(KeyringServiceUnitTest,
                           SetDefaultKeyringDerivedAccountMeta);
  FRIEND_TEST_ALL_PREFIXES(KeyringServiceUnitTest, RestoreLegacyBraveWallet);
  FRIEND_TEST_ALL_PREFIXES(KeyringServiceUnitTest, AutoLock);
  FRIEND_TEST_ALL_PREFIXES(KeyringServiceUnitTest, SetSelectedAccount);
  FRIEND_TEST_ALL_PREFIXES(KeyringServiceUnitTest, ImportFilecoinAccounts);
  FRIEND_TEST_ALL_PREFIXES(KeyringServiceUnitTest, PreCreateEncryptors);
  FRIEND_TEST_ALL_PREFIXES(KeyringServiceUnitTest, HardwareAccounts);
  FRIEND_TEST_ALL_PREFIXES(KeyringServiceUnitTest, DefaultSolanaAccountCreated);
  FRIEND_TEST_ALL_PREFIXES(KeyringServiceUnitTest,
                           DefaultSolanaAccountRestored);
  FRIEND_TEST_ALL_PREFIXES(KeyringServiceUnitTest, AccountsAdded);
  FRIEND_TEST_ALL_PREFIXES(KeyringServiceUnitTest, EncodePrivateKeyForExport);
  FRIEND_TEST_ALL_PREFIXES(KeyringServiceUnitTest,
                           EncodePolkadotPrivateKeyForExport);
  FRIEND_TEST_ALL_PREFIXES(KeyringServiceUnitTest,
                           ImportPolkadotAccount_RestrictedAddress);
  FRIEND_TEST_ALL_PREFIXES(KeyringServiceAccountDiscoveryUnitTest,
                           AccountDiscovery);
  FRIEND_TEST_ALL_PREFIXES(KeyringServiceAccountDiscoveryUnitTest,
                           SolAccountDiscovery);
  FRIEND_TEST_ALL_PREFIXES(KeyringServiceAccountDiscoveryUnitTest,
                           FilAccountDiscovery);
  FRIEND_TEST_ALL_PREFIXES(KeyringServiceAccountDiscoveryUnitTest,
                           StopsOnError);
  FRIEND_TEST_ALL_PREFIXES(KeyringServiceAccountDiscoveryUnitTest,
                           ManuallyAddAccount);
  FRIEND_TEST_ALL_PREFIXES(KeyringServiceAccountDiscoveryUnitTest,
                           RestoreWalletTwice);
  FRIEND_TEST_ALL_PREFIXES(AssetDiscoveryManagerUnitTest,
                           KeyringServiceObserver);
  FRIEND_TEST_ALL_PREFIXES(SolanaProviderImplUnitTest,
                           ConnectWithNoSolanaAccount);

  friend class AccountUtils;
  friend class BraveWalletServiceUnitTest;
  friend class EthereumProviderImplUnitTest;
  friend class SolanaProviderImplUnitTest;
  friend class KeyringServiceAccountDiscoveryUnitTest;
  friend class EthTxManagerUnitTest;
  friend class FilTxManagerUnitTest;
  friend class KeyringServiceUnitTest;
  friend class AssetDiscoveryManagerUnitTest;
  friend class SolanaTransactionUnitTest;
  friend class PolkadotWalletServiceUnitTest;
  friend class PolkadotTxManagerUnitTest;
  friend class PolkadotApiImplUnitTest;

  void ResetAllAccountInfosCache();
  mojom::AccountInfoPtr AddHDAccountForKeyring(mojom::KeyringId keyring_id,
                                               const std::string& account_name);
  std::optional<std::string> AddHDAccountForKeyringInternal(
      mojom::KeyringId keyring_id,
      uint32_t index);
  // Asks the deriver for the Orchard keys of `account` unless the keyring has
  // them or a request is in flight.
  void RequestZCashOrchardKeys(ZCashKeyring& keyring, uint32_t account);
  void OnZCashOrchardKeys(base::WeakPtr<ZCashKeyring> keyring,
                          uint32_t account,
                          std::optional<ZCashOrchardAccountKeys> keys);
  // The account's ZCash keyring, with its Orchard keys requested if missing.
  ZCashKeyring* GetZCashKeyringForOrchard(
      const mojom::AccountIdPtr& account_id);
  bool RemoveImportedAccountInternal(const mojom::AccountIdPtr& account_id);
  bool RemoveHardwareAccountInternal(const mojom::AccountId& account_id);
  bool SetKeyringDerivedAccountNameInternal(const mojom::AccountId& account_id,
                                            const std::string& name);
  bool SetKeyringImportedAccountNameInternal(const mojom::AccountId& account_id,
                                             const std::string& name);
  bool SetHardwareAccountNameInternal(const mojom::AccountId& account_id,
                                      const std::string& name);

  void OnAutoLockFired();

  void ReportUsageMetrics();

  template <typename T>
  T* GetKeyring(mojom::KeyringId keyring_id) const;
  template <typename T>
  T* GetKeyring(const mojom::AccountIdPtr& account_id) const;

  std::vector<mojom::AccountInfoPtr> GetHardwareAccountsSync(
      mojom::KeyringId keyring_id) const;
  mojom::AccountInfoPtr ImportAccountForKeyring(
      mojom::KeyringId keyring_id,
      const std::string& account_name,
      base::span<const uint8_t> private_key);

  std::vector<mojom::AccountInfoPtr> GetAccountInfosForKeyring(
      mojom::KeyringId keyring_id) const;

  bool CanResumeWallet(const std::string& mnemonic,
                       const std::string& password,
                       bool is_legacy_eth_seed_format);
  bool CreateWalletInternal(const std::string& mnemonic,
                            const std::string& password,
                            bool is_legacy_eth_seed_format,
                            bool from_restore);
  std::optional<std::string> GetDefaultEthAccountFromSeed(
      const KeyringSeed& keyring_seed) const;
  mojom::RecoverWalletResult VerifyMnemonicForRecoverySync(
      std::string_view mnemonic,
      bool is_legacy_eth_seed_format);
  mojom::RecoverWalletResult RecoverWalletSync(
      const std::string& mnemonic,
      const std::string& new_password,
      bool is_legacy_eth_seed_format,
      bool allow_imported_account_removal);
  bool ReEncryptWallet(const std::string& mnemonic,
                       const std::string& new_password,
                       bool is_legacy_eth_seed_format);
  void CreateKeyringInternal(mojom::KeyringId keyring_id,
                             const KeyringSeed& keyring_seed);
  bool IsKeyringEnabled(mojom::KeyringId keyring_id) const;
  void CreateKeyrings(const KeyringSeed& keyring_seed);
  void ClearKeyrings();
  bool CreateDefaultAccounts();
  void LoadAllAccountsFromPrefs();
  void LoadAccountsFromPrefs(mojom::KeyringId keyring_id);

  void NotifyAccountsChanged();
  void NotifyAccountsAdded(const mojom::AccountInfo& added_account);
  void NotifyAccountsAdded(
      const std::vector<mojom::AccountInfoPtr>& added_accounts);
  void StopAutoLockTimer();
  void ResetAutoLockTimer();
  void OnAutoLockPreferenceChanged();
  mojom::AccountInfoPtr GetSelectedDappAccount(mojom::CoinType coin);
  void NotifySelectedWalletAccountChanged(const mojom::AccountInfo& account);
  void NotifySelectedDappAccountChanged(mojom::CoinType coin,
                                        const mojom::AccountInfoPtr& account);
  void SetSelectedAccountInternal(const mojom::AccountInfo& account_info);
  void SetSelectedWalletAccountInternal(const mojom::AccountInfo& account_info);
  void SetSelectedDappAccountInternal(
      mojom::CoinType coin,
      const mojom::AccountInfoPtr& account_info);
  void AddHardwareAccounts(std::vector<mojom::HardwareWalletAccountPtr> info,
                           mojom::KeyringId keyring_id);

  bool ValidatePasswordInternal(const std::string& password);
  std::optional<std::string> GetWalletMnemonicInternal(
      const std::string& password);
  bool CreateEncryptorAndValidatePasswordInternal(const std::string& password);
  void MaybeUnlockWithCommandLine();
  void OnCreateWalletRegisterComponentUpdater(const std::string& mnemonic,
                                              const std::string& password,
                                              CreateWalletCallback callback);
  void OnRestoreWalletRegisterComponentUpdater(const std::string& mnemonic,
                                               const std::string& password,
                                               bool is_legacy_eth_seed_format,
                                               RestoreWalletCallback callback);

  std::unique_ptr<std::vector<mojom::AccountInfoPtr>> account_info_cache_;
  std::unique_ptr<base::OneShotTimer> auto_lock_timer_;
  std::unique_ptr<PrefChangeRegistrar> pref_change_registrar_;

  std::vector<mojom::KeyringId> enabled_keyrings_;

  std::unique_ptr<EthereumKeyring> ethereum_keyring_;

  std::unique_ptr<SolanaKeyring> solana_keyring_;

  std::unique_ptr<FilecoinKeyring> filecoin_mainnet_keyring_;
  std::unique_ptr<FilecoinKeyring> filecoin_testnet_keyring_;

  std::unique_ptr<BitcoinHDKeyring> bitcoin_hd_mainnet_keyring_;
  std::unique_ptr<BitcoinHDKeyring> bitcoin_hd_testnet_keyring_;
  std::unique_ptr<BitcoinImportKeyring> bitcoin_import_mainnet_keyring_;
  std::unique_ptr<BitcoinImportKeyring> bitcoin_import_testnet_keyring_;
  std::unique_ptr<BitcoinHardwareKeyring> bitcoin_hardware_mainnet_keyring_;
  std::unique_ptr<BitcoinHardwareKeyring> bitcoin_hardware_testnet_keyring_;

  std::unique_ptr<ZCashKeyring> zcash_hd_mainnet_keyring_;
  std::unique_ptr<ZCashKeyring> zcash_hd_testnet_keyring_;

  std::unique_ptr<CardanoHDKeyring> cardano_hd_mainnet_keyring_;
  std::unique_ptr<CardanoHDKeyring> cardano_hd_testnet_keyring_;

  std::unique_ptr<PolkadotKeyring> polkadot_mainnet_keyring_;
  std::unique_ptr<PolkadotKeyring> polkadot_testnet_keyring_;
  std::unique_ptr<PolkadotImportKeyring> polkadot_import_mainnet_keyring_;
  std::unique_ptr<PolkadotImportKeyring> polkadot_import_testnet_keyring_;

  std::unique_ptr<PasswordEncryptor> encryptor_;

  raw_ptr<JsonRpcService> json_rpc_service_;
  raw_ptr<PrefService> profile_prefs_ = nullptr;
  raw_ptr<PrefService> local_state_ = nullptr;
  raw_ptr<BraveWalletServiceDelegate> delegate_ = nullptr;
  bool request_unlock_pending_ = false;

  bool is_autolock_enabled_ = false;

  base::RepeatingClosure wallet_reset_cb_;
  ZCashOrchardKeysDeriver zcash_orchard_keys_deriver_;
  mojo::RemoteSet<mojom::KeyringServiceObserver> observers_;
  mojo::ReceiverSet<mojom::KeyringService> receivers_;

  base::WeakPtrFactory<KeyringService> weak_ptr_factory_{this};
};

}  // namespace brave_wallet

#endif  // BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_KEYRING_SERVICE_H_
