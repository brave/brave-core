/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_ZCASH_KEYRING_H_
#define BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_ZCASH_KEYRING_H_

#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "base/memory/weak_ptr.h"
#include "brave/components/brave_wallet/browser/internal/hd_key_zip32.h"
#include "brave/components/brave_wallet/browser/secp256k1_hd_keyring.h"
#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"
#include "brave/components/brave_wallet/common/buildflags/buildflags.h"

namespace brave_wallet {

// Orchard keys of an account, derived by the wasm ZCash core.
struct ZCashOrchardAccountKeys {
  ZCashOrchardAccountKeys();
  ~ZCashOrchardAccountKeys();
  ZCashOrchardAccountKeys(ZCashOrchardAccountKeys&&);
  ZCashOrchardAccountKeys& operator=(ZCashOrchardAccountKeys&&);

  OrchardFullViewKey fvk = {};
  // Zeroed on destruction.
  OrchardSpendingKey spending_key = {};
  // Receivers at diversifier index 0.
  OrchardAddrRawPart external_address = {};
  OrchardAddrRawPart internal_address = {};
};

class ZCashKeyring : public Secp256k1HDKeyring {
 public:
  // With `orchard_keys_from_core` Orchard keys are not derived here: the
  // keyring keeps the seed for the core (seed()) and serves the keys set with
  // SetOrchardAccountKeys(); until then, and for diversifier indices other
  // than 0, Orchard getters return nothing.
  ZCashKeyring(
      base::span<const uint8_t> seed,
      mojom::KeyringId keyring_id,
      base::RepeatingCallback<bool(const std::string&)> is_address_allowed,
      bool orchard_keys_from_core = false);
  ~ZCashKeyring() override;

  ZCashKeyring(const ZCashKeyring&) = delete;
  ZCashKeyring& operator=(const ZCashKeyring&) = delete;

  mojom::ZCashAddressPtr GetTransparentAddress(const mojom::ZCashKeyId& key_id);
  std::optional<std::vector<uint8_t>> GetPubkey(
      const mojom::ZCashKeyId& key_id);
  std::optional<std::vector<uint8_t>> GetPubkeyHash(
      const mojom::ZCashKeyId& key_id);

  // TODO(cypt4): move Orchard to the separate keyring
  std::unique_ptr<HDKeyZip32> DeriveOrchardAccount(uint32_t index) const;
  std::optional<std::string> GetUnifiedAddress(
      const mojom::ZCashKeyId& transparent_key_id,
      const mojom::ZCashKeyId& orchard_key_id);
  mojom::ZCashAddressPtr GetShieldedAddress(const mojom::ZCashKeyId& key_id);
  std::optional<OrchardAddrRawPart> GetOrchardRawBytes(
      const mojom::ZCashKeyId& key_id);
  std::optional<OrchardFullViewKey> GetOrchardFullViewKey(
      const uint32_t& account_id);
  std::optional<OrchardSpendingKey> GetOrchardSpendingKey(
      const uint32_t& account_id);

  std::optional<std::vector<uint8_t>> SignMessage(
      const mojom::ZCashKeyId& key_id,
      base::span<const uint8_t, 32> message);

  mojom::KeyringId keyring_id() const { return keyring_id_; }
  bool IsTestnet() const;

  bool orchard_keys_from_core() const { return orchard_keys_from_core_; }
  // The wallet seed, for the core to derive Orchard keys from. Empty unless
  // `orchard_keys_from_core`.
  base::span<const uint8_t> seed() const { return seed_; }
  bool HasOrchardAccountKeys(uint32_t account) const;
  void SetOrchardAccountKeys(uint32_t account, ZCashOrchardAccountKeys keys);
  // Whether KeyringService is waiting for the keys of `account`.
  bool IsOrchardAccountKeysPending(uint32_t account) const;
  void SetOrchardAccountKeysPending(uint32_t account, bool pending);

  base::WeakPtr<ZCashKeyring> GetWeakPtr() {
    return weak_ptr_factory_.GetWeakPtr();
  }

 private:
  // Raw Orchard receiver of `key_id`.
  std::optional<OrchardAddrRawPart> GetOrchardAddress(
      const mojom::ZCashKeyId& key_id);

  std::string GetAddressInternal(const HDKey& hd_key) const override;
  std::unique_ptr<HDKey> DeriveAccount(uint32_t index) const override;
  std::unique_ptr<HDKey> DeriveKey(const mojom::ZCashKeyId& key_id);
  std::unique_ptr<HDKeyZip32> orchard_accounts_root_;

  mojom::KeyringId keyring_id_;
  const bool orchard_keys_from_core_;
  // Zeroed on destruction.
  std::vector<uint8_t> seed_;
  std::map<uint32_t, ZCashOrchardAccountKeys> orchard_account_keys_;
  std::set<uint32_t> pending_orchard_accounts_;

  base::WeakPtrFactory<ZCashKeyring> weak_ptr_factory_{this};
};

}  // namespace brave_wallet

#endif  // BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_ZCASH_KEYRING_H_
