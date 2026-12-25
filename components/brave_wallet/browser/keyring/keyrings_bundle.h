/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_KEYRING_KEYRINGS_BUNDLE_H_
#define BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_KEYRING_KEYRINGS_BUNDLE_H_

#include <array>
#include <memory>
#include <vector>

#include "brave/components/brave_wallet/browser/bip39.h"

namespace brave_wallet {

class BitcoinHDKeyring;
class BitcoinHardwareKeyring;
class BitcoinImportKeyring;
class CardanoHDKeyring;
class EthereumKeyring;
class FilecoinKeyring;
class PolkadotImportKeyring;
class PolkadotKeyring;
class SolanaKeyring;
class ZCashKeyring;

struct KeyringSeed {
  std::vector<uint8_t> eth_seed;
  std::vector<uint8_t> seed;
  std::vector<uint8_t> entropy;
  std::array<uint8_t, bip39::kSeedSize> polkadot_seed = {};
};

// Owns the created keyrings for one unlocked wallet session.
struct KeyringsBundle {
  KeyringsBundle();
  ~KeyringsBundle();
  KeyringsBundle(const KeyringsBundle&) = delete;
  KeyringsBundle& operator=(const KeyringsBundle&) = delete;

  // Takes over the asynchronously created keyrings present in `other`.
  void Merge(std::unique_ptr<KeyringsBundle> other);

  std::unique_ptr<EthereumKeyring> ethereum_keyring;
  std::unique_ptr<SolanaKeyring> solana_keyring;
  std::unique_ptr<FilecoinKeyring> filecoin_mainnet_keyring;
  std::unique_ptr<FilecoinKeyring> filecoin_testnet_keyring;
  std::unique_ptr<BitcoinHDKeyring> bitcoin_hd_mainnet_keyring;
  std::unique_ptr<BitcoinHDKeyring> bitcoin_hd_testnet_keyring;
  std::unique_ptr<BitcoinImportKeyring> bitcoin_import_mainnet_keyring;
  std::unique_ptr<BitcoinImportKeyring> bitcoin_import_testnet_keyring;
  std::unique_ptr<BitcoinHardwareKeyring> bitcoin_hardware_mainnet_keyring;
  std::unique_ptr<BitcoinHardwareKeyring> bitcoin_hardware_testnet_keyring;
  std::unique_ptr<ZCashKeyring> zcash_hd_mainnet_keyring;
  std::unique_ptr<ZCashKeyring> zcash_hd_testnet_keyring;
  std::unique_ptr<CardanoHDKeyring> cardano_hd_mainnet_keyring;
  std::unique_ptr<CardanoHDKeyring> cardano_hd_testnet_keyring;
  std::unique_ptr<PolkadotKeyring> polkadot_mainnet_keyring;
  std::unique_ptr<PolkadotKeyring> polkadot_testnet_keyring;
  std::unique_ptr<PolkadotImportKeyring> polkadot_import_mainnet_keyring;
  std::unique_ptr<PolkadotImportKeyring> polkadot_import_testnet_keyring;
};

}  // namespace brave_wallet

#endif  // BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_KEYRING_KEYRINGS_BUNDLE_H_
