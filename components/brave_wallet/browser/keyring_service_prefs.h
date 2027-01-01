/* Copyright (c) 2024 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_KEYRING_SERVICE_PREFS_H_
#define BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_KEYRING_SERVICE_PREFS_H_

#include <optional>
#include <string>
#include <vector>

#include "base/functional/function_ref.h"

#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"  // IWYU pragma: keep
#include "brave/components/brave_wallet/common/common_utils.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"

namespace brave_wallet {

inline constexpr char kAccountMetas[] = "account_metas";
inline constexpr char kAccountName[] = "account_name";
inline constexpr char kAccountIndex[] = "account_index";
inline constexpr char kImportedAccounts[] = "imported_accounts";
inline constexpr char kAccountAddress[] = "account_address";
inline constexpr char kEncryptedPrivateKey[] = "encrypted_private_key";
inline constexpr char kCoinType[] = "coin_type";
inline constexpr char kBitcoinNextReceiveIndex[] = "bitcoin.next_receive";
inline constexpr char kBitcoinNextChangeIndex[] = "bitcoin.next_change";
inline constexpr char kCardanoNextExternalIndex[] = "cardano.next_external";
inline constexpr char kCardanoNextInternalIndex[] = "cardano.next_internal";
inline constexpr char kBitcoinXpub[] = "bitcoin.xpub";
inline constexpr char kNextAccountIndex[] = "next_account_index";
inline constexpr char kLedgerPrefValue[] = "Ledger";
inline constexpr char kTrezorPrefValue[] = "Trezor";
inline constexpr char kKeystonePrefValue[] = "Keystone";
inline constexpr char kZCashOrchardFvk[] = "zcash.orchard_fvk";
inline constexpr char kZcashAccountBirthdayBlockId[] =
    "zcash.account_birthday.block_id";
inline constexpr char kZcashAccountBirthdayBlockHash[] =
    "zcash.account_birthday.block_hash";
inline constexpr char kZcashIronwoodSyncStateReset[] =
    "zcash.account_birthday.ironwood_sync_state_reset";

std::string KeyringIdPrefString(mojom::KeyringId keyring_id);
std::string HardwareVendorToPrefString(mojom::HardwareVendor vendor);
std::optional<mojom::HardwareVendor> HardwareVendorFromPrefString(
    std::string_view vendor);

// Gets a `key`ed value for a given keyring from prefs.
const base::Value* GetPrefForKeyring(PrefService* profile_prefs,
                                     std::string_view key,
                                     mojom::KeyringId keyring_id);
// Sets a `key`ed `value` for a given keyring to prefs. Clears `key` if
// `value` is none.
void SetPrefForKeyring(PrefService* profile_prefs,
                       std::string_view key,
                       base::Value value,
                       mojom::KeyringId keyring_id);

const base::ListValue* GetPrefForKeyringList(PrefService* profile_prefs,
                                             std::string_view key,
                                             mojom::KeyringId keyring_id);
const base::DictValue* GetPrefForKeyringDict(PrefService* profile_prefs,
                                             std::string_view key,
                                             mojom::KeyringId keyring_id);
base::ListValue& GetListPrefForKeyringUpdate(ScopedDictPrefUpdate& dict_update,
                                             std::string_view key,
                                             mojom::KeyringId keyring_id);
base::DictValue& GetDictPrefForKeyringUpdate(ScopedDictPrefUpdate& dict_update,
                                             std::string_view key,
                                             mojom::KeyringId keyring_id);

uint32_t GenerateNextAccountIndex(PrefService* profile_prefs,
                                  mojom::KeyringId keyring_id);

std::string GetSelectedDappAccountFromPrefs(PrefService* profile_prefs,
                                            mojom::CoinType dapp_coin);
bool SetSelectedWalletAccountInPrefs(PrefService* profile_prefs,
                                     std::string_view unique_key);
bool SetSelectedDappAccountInPrefs(PrefService* profile_prefs,
                                   mojom::CoinType dapp_coin,
                                   std::string_view unique_key);

struct HardwareAccountInfo {
  HardwareAccountInfo();
  HardwareAccountInfo(mojom::KeyringId keyring_id,
                      uint32_t account_index,
                      const std::string& account_name,
                      mojom::HardwareVendor hardware_vendor,
                      const std::string& derivation_path,
                      const std::string& device_id);

  ~HardwareAccountInfo();
  HardwareAccountInfo(const HardwareAccountInfo& other);
  HardwareAccountInfo& operator=(const HardwareAccountInfo& other);
  HardwareAccountInfo(HardwareAccountInfo&& other);
  HardwareAccountInfo& operator=(HardwareAccountInfo&& other);

  bool operator==(const HardwareAccountInfo& other) const;

  mojom::AccountIdPtr GetAccountId() const;
  mojom::AccountInfoPtr MakeAccountInfo() const;
  base::Value ToValue() const;

  static std::optional<HardwareAccountInfo> FromValue(
      mojom::KeyringId keyring_id,
      const base::Value& value);

  mojom::KeyringId keyring_id;
  uint32_t account_index = 0;
  std::string account_name;
  mojom::HardwareVendor hardware_vendor;
  std::string derivation_path;
  std::string device_id;
  std::optional<std::string> bitcoin_xpub;
  std::optional<uint32_t> bitcoin_next_receive_address_index;
  std::optional<uint32_t> bitcoin_next_change_address_index;
  std::optional<std::string> zcash_orchard_fvk;
  std::optional<std::pair<uint64_t, std::string>> zcash_account_birthday;
  bool zcash_ironwood_sync_state_reset = false;
};

std::vector<HardwareAccountInfo> GetHardwareAccountsForKeyring(
    PrefService* profile_prefs,
    mojom::KeyringId keyring_id);
void SetHardwareAccountsForKeyring(
    PrefService* profile_prefs,
    mojom::KeyringId keyring_id,
    const std::vector<HardwareAccountInfo>& accounts);
void AddHardwareAccountToPrefs(PrefService* profile_prefs,
                               const HardwareAccountInfo& info);
void RemoveHardwareAccountFromPrefs(PrefService* profile_prefs,
                                    const mojom::AccountId& account_id);

// Applies `update` to the index-based hardware account matching `account_id`
// and writes the list back. Returns false if no such account is stored.
bool UpdateHardwareAccountInPrefs(
    PrefService* profile_prefs,
    const mojom::AccountId& account_id,
    base::FunctionRef<void(HardwareAccountInfo&)> update);

// Returns the index-based hardware account matching |account_id|, if stored.
std::optional<HardwareAccountInfo> FindHardwareAccountInPrefs(
    PrefService* profile_prefs,
    const mojom::AccountId& account_id);

}  // namespace brave_wallet

#endif  // BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_KEYRING_SERVICE_PREFS_H_
