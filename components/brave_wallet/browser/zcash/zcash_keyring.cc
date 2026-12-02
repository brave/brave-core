/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_wallet/browser/zcash/zcash_keyring.h"

#include <array>
#include <memory>
#include <optional>

#include "base/check.h"
#include "base/containers/to_vector.h"
#include "brave/components/brave_wallet/common/common_utils.h"
#include "brave/components/brave_wallet/common/hash_utils.h"
#include "brave/components/brave_wallet/common/zcash_utils.h"
#include "crypto/secure_util.h"

namespace brave_wallet {

namespace {

std::unique_ptr<HDKey> ConstructAccountsRootKey(base::span<const uint8_t> seed,
                                                bool testnet) {
  auto result = HDKey::GenerateFromSeed(seed);
  if (!result) {
    return nullptr;
  }

  if (testnet) {
    // Testnet: m/44'/1'
    return result->DeriveChildFromPath({DerivationIndex::Hardened(44),  //
                                        DerivationIndex::Hardened(1)});
  } else {
    // Mainnet: m/44'/133'
    return result->DeriveChildFromPath({DerivationIndex::Hardened(44),  //
                                        DerivationIndex::Hardened(133)});
  }
}

std::unique_ptr<HDKeyZip32> ConstructOrchardAccountsRootKey(
    base::span<const uint8_t> seed,
    bool testnet) {
  auto orchard_key = HDKeyZip32::GenerateFromSeed(seed);
  if (!orchard_key) {
    return nullptr;
  }
  orchard_key = orchard_key->DeriveHardenedChild(kZip32Purpose);
  if (!orchard_key) {
    return nullptr;
  }
  return orchard_key->DeriveHardenedChild(
      testnet ? kTestnetCoinType : static_cast<uint32_t>(mojom::CoinType::ZEC));
}

}  // namespace

ZCashOrchardAccountKeys::ZCashOrchardAccountKeys() = default;
ZCashOrchardAccountKeys::~ZCashOrchardAccountKeys() {
  crypto::SecureZeroBuffer(spending_key);
}
ZCashOrchardAccountKeys::ZCashOrchardAccountKeys(ZCashOrchardAccountKeys&&) =
    default;
ZCashOrchardAccountKeys& ZCashOrchardAccountKeys::operator=(
    ZCashOrchardAccountKeys&&) = default;

ZCashKeyring::ZCashKeyring(
    base::span<const uint8_t> seed,
    mojom::KeyringId keyring_id,
    base::RepeatingCallback<bool(const std::string&)> is_address_allowed,
    bool orchard_keys_from_core)
    : Secp256k1HDKeyring(std::move(is_address_allowed)),
      keyring_id_(keyring_id),
      orchard_keys_from_core_(orchard_keys_from_core) {
  CHECK(IsZCashKeyring(keyring_id));
  accounts_root_ = ConstructAccountsRootKey(seed, IsTestnet());

  if (!seed.empty() && IsZCashShieldedTransactionsEnabled()) {
    if (orchard_keys_from_core_) {
      seed_ = base::ToVector(seed);
    } else {
      orchard_accounts_root_ =
          ConstructOrchardAccountsRootKey(seed, IsTestnet());
    }
  }
}

ZCashKeyring::~ZCashKeyring() {
  crypto::SecureZeroBuffer(seed_);
}

bool ZCashKeyring::HasOrchardAccountKeys(uint32_t account) const {
  return orchard_account_keys_.contains(account);
}

void ZCashKeyring::SetOrchardAccountKeys(uint32_t account,
                                         ZCashOrchardAccountKeys keys) {
  CHECK(orchard_keys_from_core_);
  orchard_account_keys_.insert_or_assign(account, std::move(keys));
}

bool ZCashKeyring::IsOrchardAccountKeysPending(uint32_t account) const {
  return pending_orchard_accounts_.contains(account);
}

void ZCashKeyring::SetOrchardAccountKeysPending(uint32_t account,
                                                bool pending) {
  if (pending) {
    pending_orchard_accounts_.insert(account);
  } else {
    pending_orchard_accounts_.erase(account);
  }
}

std::optional<OrchardAddrRawPart> ZCashKeyring::GetOrchardAddress(
    const mojom::ZCashKeyId& key_id) {
  if (orchard_keys_from_core_) {
    auto it = orchard_account_keys_.find(key_id.account);
    if (it == orchard_account_keys_.end() || key_id.index != 0) {
      return std::nullopt;
    }
    return key_id.change ? it->second.internal_address
                         : it->second.external_address;
  }

  auto esk = DeriveOrchardAccount(key_id.account);
  if (!esk) {
    return std::nullopt;
  }
  return esk->GetDiversifiedAddress(
      key_id.index, key_id.change ? OrchardAddressKind::Internal
                                  : OrchardAddressKind::External);
}

mojom::ZCashAddressPtr ZCashKeyring::GetTransparentAddress(
    const mojom::ZCashKeyId& key_id) {
  auto hd_key = DeriveKey(key_id);
  if (!hd_key) {
    return nullptr;
  }

  return mojom::ZCashAddress::New(
      hd_key->GetZCashTransparentAddress(IsTestnet()), key_id.Clone());
}

std::optional<std::vector<uint8_t>> ZCashKeyring::GetPubkey(
    const mojom::ZCashKeyId& key_id) {
  auto hd_key = DeriveKey(key_id);
  if (!hd_key) {
    return std::nullopt;
  }

  return hd_key->GetPublicKeyBytes();
}

std::string ZCashKeyring::GetAddressInternal(const HDKey& hd_key) const {
  return hd_key.GetZCashTransparentAddress(IsTestnet());
}

std::optional<std::vector<uint8_t>> ZCashKeyring::GetPubkeyHash(
    const mojom::ZCashKeyId& key_id) {
  auto hd_key_base = DeriveKey(key_id);
  if (!hd_key_base) {
    return std::nullopt;
  }

  return base::ToVector(Hash160(hd_key_base->GetPublicKeyBytes()));
}

std::unique_ptr<HDKeyZip32> ZCashKeyring::DeriveOrchardAccount(
    uint32_t index) const {
  if (!orchard_accounts_root_) {
    return nullptr;
  }

  return orchard_accounts_root_->DeriveHardenedChild(index);
}

std::optional<std::string> ZCashKeyring::GetUnifiedAddress(
    const mojom::ZCashKeyId& transparent_key_id,
    const mojom::ZCashKeyId& orchard_key_id) {
  auto orchard_addr_bytes = GetOrchardAddress(orchard_key_id);
  if (!orchard_addr_bytes) {
    return std::nullopt;
  }

  auto transparent_pubkey_hash = GetPubkeyHash(transparent_key_id);
  if (!transparent_pubkey_hash) {
    return std::nullopt;
  }

  return GetMergedUnifiedAddress(
      std::vector<ParsedAddress>{
          ParsedAddress(ZCashAddrType::kP2PKH, transparent_pubkey_hash.value()),
          ParsedAddress(ZCashAddrType::kOrchard,
                        std::vector<uint8_t>(orchard_addr_bytes->begin(),
                                             orchard_addr_bytes->end()))},
      IsTestnet());
}

mojom::ZCashAddressPtr ZCashKeyring::GetShieldedAddress(
    const mojom::ZCashKeyId& key_id) {
  auto addr_bytes = GetOrchardAddress(key_id);
  if (!addr_bytes) {
    return nullptr;
  }

  auto addr_str = GetOrchardUnifiedAddress(addr_bytes.value(), IsTestnet());
  if (!addr_str) {
    return nullptr;
  }
  return mojom::ZCashAddress::New(addr_str.value(), key_id.Clone());
}

std::optional<OrchardAddrRawPart> ZCashKeyring::GetOrchardRawBytes(
    const mojom::ZCashKeyId& key_id) {
  return GetOrchardAddress(key_id);
}

std::optional<OrchardFullViewKey> ZCashKeyring::GetOrchardFullViewKey(
    const uint32_t& account_id) {
  if (orchard_keys_from_core_) {
    auto it = orchard_account_keys_.find(account_id);
    if (it == orchard_account_keys_.end()) {
      return std::nullopt;
    }
    return it->second.fvk;
  }

  auto esk = DeriveOrchardAccount(account_id);
  if (!esk) {
    return std::nullopt;
  }

  return esk->GetFullViewKey();
}

std::optional<OrchardSpendingKey> ZCashKeyring::GetOrchardSpendingKey(
    const uint32_t& account_id) {
  if (orchard_keys_from_core_) {
    auto it = orchard_account_keys_.find(account_id);
    if (it == orchard_account_keys_.end()) {
      return std::nullopt;
    }
    return it->second.spending_key;
  }

  auto esk = DeriveOrchardAccount(account_id);
  if (!esk) {
    return std::nullopt;
  }

  return esk->GetSpendingKey();
}

std::unique_ptr<HDKey> ZCashKeyring::DeriveAccount(uint32_t index) const {
  // Mainnet - m/44'/133'/{index}'
  // Testnet - m/44'/1'/{index}'
  return accounts_root_->DeriveChild(DerivationIndex::Hardened(index));
}

std::unique_ptr<HDKey> ZCashKeyring::DeriveKey(
    const mojom::ZCashKeyId& key_id) {
  auto account_key = DeriveAccount(key_id.account);
  if (!account_key) {
    return nullptr;
  }

  DCHECK(key_id.change == 0 || key_id.change == 1);

  // Mainnet - m/44'/133'/{address.account}'/{address.change}/{address.index}
  // Testnet - m/44'/1'/{address.account}'/{address.change}/{address.index}
  return account_key->DeriveChildFromPath(
      std::array{DerivationIndex::Normal(key_id.change),
                 DerivationIndex::Normal(key_id.index)});
}

std::optional<std::vector<uint8_t>> ZCashKeyring::SignMessage(
    const mojom::ZCashKeyId& key_id,
    base::span<const uint8_t, 32> message) {
  auto hd_key = DeriveKey(key_id);
  if (!hd_key) {
    return std::nullopt;
  }

  return hd_key->SignDer(message);
}

bool ZCashKeyring::IsTestnet() const {
  return IsZCashTestnetKeyring(keyring_id_);
}

}  // namespace brave_wallet
