/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_ZCASH_HARDWARE_KEYRING_H_
#define BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_ZCASH_HARDWARE_KEYRING_H_

#include <stdint.h>

#include <map>
#include <optional>
#include <string>
#include <string_view>

#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"
#include "brave/components/brave_wallet/common/zcash_utils.h"

namespace brave_wallet {

// Watch-only / air-gapped Zcash keyring (e.g. Keystone hardware signer or
// imported viewing key). Stores only the 96-byte Orchard Full Viewing Key per
// account index so ZCashShieldSyncService can sync shielded balances without
// ever holding or deriving a spending key in the browser process.
class ZCashHardwareKeyring {
 public:
  explicit ZCashHardwareKeyring(mojom::KeyringId keyring_id);
  ~ZCashHardwareKeyring();

  ZCashHardwareKeyring(const ZCashHardwareKeyring&) = delete;
  ZCashHardwareKeyring& operator=(const ZCashHardwareKeyring&) = delete;

  // Decodes a hex-encoded Orchard Full Viewing Key.
  //
  // PR 1 scope: checks that `orchard_fvk_hex` is valid hex (upper- or
  // lower-case) decoding to exactly `kOrchardFullViewKeySize` (96) bytes and
  // that the bytes are not all zero. It does NOT check that the bytes form a
  // structurally valid Orchard FVK (`ak` a valid non-identity Pallas point,
  // canonical `nk`/`rivk`, non-zero ivks). That structural validation via
  // `orchard::keys::FullViewingKey::from_bytes` is delegated to the Rust FFI
  // boundary added in PR 2. Returns std::nullopt if the input is rejected.
  static std::optional<OrchardFullViewKey> DecodeFullViewKeyHex(
      std::string_view orchard_fvk_hex);

  // Adds an already decoded Orchard Full Viewing Key for `account`. Decoding
  // happens once at the boundary (`DecodeFullViewKeyHex`). Fails, without
  // changing any state, if `account` already exists or if the same FVK is
  // already stored under another account in this keyring.
  bool AddAccount(uint32_t account, const OrchardFullViewKey& fvk);

  // Returns true if `fvk` is already stored for any account in this keyring.
  bool HasFullViewKey(const OrchardFullViewKey& fvk) const;
  bool RemoveAccount(uint32_t account);

  std::optional<OrchardFullViewKey> GetOrchardFullViewKey(
      uint32_t account) const;

  // Air-gapped / watch-only invariant: hardware & viewing-key accounts never
  // expose a spending key to the browser process.
  std::optional<OrchardSpendingKey> GetOrchardSpendingKey(
      uint32_t account) const;

  mojom::KeyringId keyring_id() const { return keyring_id_; }

 private:
  mojom::KeyringId keyring_id_;
  std::map<uint32_t, OrchardFullViewKey> accounts_;
};

}  // namespace brave_wallet

#endif  // BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_ZCASH_ZCASH_HARDWARE_KEYRING_H_
