/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_wallet/browser/keyring/keyrings_bundle.h"

#include <utility>

#include "base/check.h"
#include "brave/components/brave_wallet/browser/bitcoin/bitcoin_hardware_keyring.h"
#include "brave/components/brave_wallet/browser/bitcoin/bitcoin_hd_keyring.h"
#include "brave/components/brave_wallet/browser/bitcoin/bitcoin_import_keyring.h"
#include "brave/components/brave_wallet/browser/cardano/cardano_hd_keyring.h"
#include "brave/components/brave_wallet/browser/ethereum_keyring.h"
#include "brave/components/brave_wallet/browser/filecoin_keyring.h"
#include "brave/components/brave_wallet/browser/polkadot/polkadot_import_keyring.h"
#include "brave/components/brave_wallet/browser/polkadot/polkadot_keyring.h"
#include "brave/components/brave_wallet/browser/solana_keyring.h"
#include "brave/components/brave_wallet/browser/zcash/zcash_keyring.h"

namespace brave_wallet {

KeyringsBundle::KeyringsBundle() = default;
KeyringsBundle::~KeyringsBundle() = default;

void KeyringsBundle::Merge(std::unique_ptr<KeyringsBundle> other) {
  CHECK(other);
  if (other->zcash_hd_mainnet_keyring) {
    zcash_hd_mainnet_keyring = std::move(other->zcash_hd_mainnet_keyring);
  }
  if (other->zcash_hd_testnet_keyring) {
    zcash_hd_testnet_keyring = std::move(other->zcash_hd_testnet_keyring);
  }
}

}  // namespace brave_wallet
