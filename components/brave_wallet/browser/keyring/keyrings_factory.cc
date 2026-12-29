/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_wallet/browser/keyring/keyrings_factory.h"

#include <algorithm>
#include <string>
#include <utility>

#include "base/functional/bind.h"
#include "base/task/sequenced_task_runner.h"
#include "brave/components/brave_wallet/browser/bitcoin/bitcoin_hardware_keyring.h"
#include "brave/components/brave_wallet/browser/bitcoin/bitcoin_hd_keyring.h"
#include "brave/components/brave_wallet/browser/bitcoin/bitcoin_import_keyring.h"
#include "brave/components/brave_wallet/browser/blockchain_registry.h"
#include "brave/components/brave_wallet/browser/cardano/cardano_hd_keyring.h"
#include "brave/components/brave_wallet/browser/ethereum_keyring.h"
#include "brave/components/brave_wallet/browser/filecoin_keyring.h"
#include "brave/components/brave_wallet/browser/keyring/async_keyrings_factory.h"
#include "brave/components/brave_wallet/browser/polkadot/polkadot_import_keyring.h"
#include "brave/components/brave_wallet/browser/polkadot/polkadot_keyring.h"
#include "brave/components/brave_wallet/browser/solana_keyring.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_keyring.h"
#include "brave/components/brave_wallet/common/common_utils.h"

namespace brave_wallet {

namespace {

using mojom::KeyringId;

bool IsKeyringEnabled(base::span<const mojom::KeyringId> enabled_keyrings,
                      mojom::KeyringId keyring_id) {
  return std::ranges::contains(enabled_keyrings, keyring_id);
}

}  // namespace

KeyringsFactory::KeyringsFactory()
    : async_keyrings_factory_(std::make_unique<AsyncKeyringsFactory>()) {}

KeyringsFactory::~KeyringsFactory() {
  Cancel();
}

bool KeyringsFactory::Create(
    KeyringSeed keyring_seed,
    base::span<const mojom::KeyringId> enabled_keyrings,
    FinishCallback callback) {
  if (IsCreating()) {
    return false;
  }

  bundle_ = std::make_unique<KeyringsBundle>();
  finish_callback_ = std::move(callback);

  auto is_address_allowed = base::BindRepeating([](const std::string& address) {
    return !BlockchainRegistry::GetInstance()->IsRestrictedAddress(address);
  });
  CreateSyncKeyrings(keyring_seed, enabled_keyrings, is_address_allowed,
                     *bundle_);

  auto async_keyring_ids = GetEnabledAsyncKeyringIds(enabled_keyrings);
  if (async_keyring_ids.empty()) {
    // Keep `callback` async whether or not async keyrings are enabled.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&KeyringsFactory::Finish,
                                  weak_ptr_factory_.GetWeakPtr()));
    return true;
  }

  async_keyrings_factory_->Start(
      keyring_seed.seed, is_address_allowed, std::move(async_keyring_ids),
      base::BindOnce(&KeyringsFactory::OnAsyncKeyringsCreated,
                     weak_ptr_factory_.GetWeakPtr()));
  return true;
}

void KeyringsFactory::Cancel() {
  weak_ptr_factory_.InvalidateWeakPtrs();
  async_keyrings_factory_->Cancel();
  finish_callback_.Reset();
  bundle_.reset();
}

bool KeyringsFactory::IsCreating() const {
  return !!bundle_;
}

void KeyringsFactory::CreateSyncKeyrings(
    const KeyringSeed& keyring_seed,
    base::span<const mojom::KeyringId> enabled_keyrings,
    base::RepeatingCallback<bool(const std::string&)> is_address_allowed,
    KeyringsBundle& bundle) {
  bundle.ethereum_keyring = std::make_unique<EthereumKeyring>(
      keyring_seed.eth_seed, is_address_allowed);

  bundle.solana_keyring =
      std::make_unique<SolanaKeyring>(keyring_seed.seed, is_address_allowed);

  bundle.filecoin_mainnet_keyring = std::make_unique<FilecoinKeyring>(
      keyring_seed.seed, KeyringId::kFilecoin, is_address_allowed);
  bundle.filecoin_testnet_keyring = std::make_unique<FilecoinKeyring>(
      keyring_seed.seed, KeyringId::kFilecoinTestnet, is_address_allowed);

  if (IsKeyringEnabled(enabled_keyrings, KeyringId::kBitcoin84)) {
    bundle.bitcoin_hd_mainnet_keyring = std::make_unique<BitcoinHDKeyring>(
        keyring_seed.seed, KeyringId::kBitcoin84, is_address_allowed);
  }
  if (IsKeyringEnabled(enabled_keyrings, KeyringId::kBitcoin84Testnet)) {
    bundle.bitcoin_hd_testnet_keyring = std::make_unique<BitcoinHDKeyring>(
        keyring_seed.seed, KeyringId::kBitcoin84Testnet, is_address_allowed);
  }
  if (IsKeyringEnabled(enabled_keyrings, KeyringId::kBitcoinImport)) {
    bundle.bitcoin_import_mainnet_keyring =
        std::make_unique<BitcoinImportKeyring>(KeyringId::kBitcoinImport);
  }
  if (IsKeyringEnabled(enabled_keyrings, KeyringId::kBitcoinImportTestnet)) {
    bundle.bitcoin_import_testnet_keyring =
        std::make_unique<BitcoinImportKeyring>(
            KeyringId::kBitcoinImportTestnet);
  }
  if (IsKeyringEnabled(enabled_keyrings, KeyringId::kBitcoinHardware)) {
    bundle.bitcoin_hardware_mainnet_keyring =
        std::make_unique<BitcoinHardwareKeyring>(KeyringId::kBitcoinHardware);
  }
  if (IsKeyringEnabled(enabled_keyrings, KeyringId::kBitcoinHardwareTestnet)) {
    bundle.bitcoin_hardware_testnet_keyring =
        std::make_unique<BitcoinHardwareKeyring>(
            KeyringId::kBitcoinHardwareTestnet);
  }

  if (IsKeyringEnabled(enabled_keyrings, KeyringId::kCardanoMainnet)) {
    bundle.cardano_hd_mainnet_keyring = std::make_unique<CardanoHDKeyring>(
        keyring_seed.entropy, KeyringId::kCardanoMainnet);
  }
  if (IsKeyringEnabled(enabled_keyrings, KeyringId::kCardanoTestnet)) {
    bundle.cardano_hd_testnet_keyring = std::make_unique<CardanoHDKeyring>(
        keyring_seed.entropy, KeyringId::kCardanoTestnet);
  }
  if (IsKeyringEnabled(enabled_keyrings, KeyringId::kPolkadotMainnet)) {
    auto polkadot_seed =
        base::span(keyring_seed.polkadot_seed).first<kPolkadotSeedSize>();
    bundle.polkadot_mainnet_keyring = std::make_unique<PolkadotKeyring>(
        polkadot_seed, KeyringId::kPolkadotMainnet, is_address_allowed);
  }
  if (IsKeyringEnabled(enabled_keyrings, KeyringId::kPolkadotTestnet)) {
    auto polkadot_seed =
        base::span(keyring_seed.polkadot_seed).first<kPolkadotSeedSize>();
    bundle.polkadot_testnet_keyring = std::make_unique<PolkadotKeyring>(
        polkadot_seed, KeyringId::kPolkadotTestnet, is_address_allowed);
  }
  if (IsKeyringEnabled(enabled_keyrings, KeyringId::kPolkadotImport)) {
    bundle.polkadot_import_mainnet_keyring =
        std::make_unique<PolkadotImportKeyring>(KeyringId::kPolkadotImport,
                                                is_address_allowed);
  }
  if (IsKeyringEnabled(enabled_keyrings, KeyringId::kPolkadotImportTestnet)) {
    bundle.polkadot_import_testnet_keyring =
        std::make_unique<PolkadotImportKeyring>(
            KeyringId::kPolkadotImportTestnet, is_address_allowed);
  }
}

std::vector<mojom::KeyringId> KeyringsFactory::GetEnabledAsyncKeyringIds(
    base::span<const mojom::KeyringId> enabled_keyrings) const {
  std::vector<mojom::KeyringId> keyring_ids;
  if (IsKeyringEnabled(enabled_keyrings, KeyringId::kZCashMainnet)) {
    keyring_ids.push_back(KeyringId::kZCashMainnet);
  }
  if (IsKeyringEnabled(enabled_keyrings, KeyringId::kZCashTestnet)) {
    keyring_ids.push_back(KeyringId::kZCashTestnet);
  }
  return keyring_ids;
}

void KeyringsFactory::OnAsyncKeyringsCreated(
    std::unique_ptr<KeyringsBundle> async_bundle) {
  if (async_bundle) {
    bundle_->Merge(std::move(async_bundle));
  } else {
    bundle_.reset();
  }
  Finish();
}

void KeyringsFactory::Finish() {
  auto bundle = std::move(bundle_);
  // May destroy `this`.
  std::move(finish_callback_).Run(std::move(bundle));
}

}  // namespace brave_wallet
