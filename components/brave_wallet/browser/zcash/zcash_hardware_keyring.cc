/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_wallet/browser/zcash/zcash_hardware_keyring.h"

#include <algorithm>
#include <vector>

#include "base/check.h"
#include "base/containers/span.h"
#include "base/strings/string_number_conversions.h"
#include "brave/components/brave_wallet/common/common_utils.h"

namespace brave_wallet {

ZCashHardwareKeyring::ZCashHardwareKeyring(mojom::KeyringId keyring_id)
    : keyring_id_(keyring_id) {
  CHECK(IsZCashHardwareKeyring(keyring_id_));
}

ZCashHardwareKeyring::~ZCashHardwareKeyring() = default;

// static
std::optional<OrchardFullViewKey> ZCashHardwareKeyring::DecodeFullViewKeyHex(
    std::string_view orchard_fvk_hex) {
  // PR 1: length/encoding/non-zero checks only. Structural FVK validation is
  // deferred to the Rust `FullViewingKey::from_bytes` FFI in PR 2.
  std::vector<uint8_t> decoded;
  if (!base::HexStringToBytes(orchard_fvk_hex, &decoded) ||
      decoded.size() != kOrchardFullViewKeySize) {
    return std::nullopt;
  }
  if (std::ranges::all_of(decoded, [](uint8_t b) { return b == 0; })) {
    return std::nullopt;
  }

  OrchardFullViewKey fvk{};
  base::span(fvk).copy_from(decoded);
  return fvk;
}

bool ZCashHardwareKeyring::HasFullViewKey(
    const OrchardFullViewKey& fvk) const {
  return std::ranges::any_of(
      accounts_, [&](const auto& entry) { return entry.second == fvk; });
}

bool ZCashHardwareKeyring::AddAccount(uint32_t account,
                                      const OrchardFullViewKey& fvk) {
  if (accounts_.contains(account) || HasFullViewKey(fvk)) {
    return false;
  }

  accounts_[account] = fvk;
  return true;
}

bool ZCashHardwareKeyring::RemoveAccount(uint32_t account) {
  return accounts_.erase(account) > 0;
}

std::optional<OrchardFullViewKey> ZCashHardwareKeyring::GetOrchardFullViewKey(
    uint32_t account) const {
  auto it = accounts_.find(account);
  if (it == accounts_.end()) {
    return std::nullopt;
  }
  return it->second;
}

std::optional<OrchardSpendingKey> ZCashHardwareKeyring::GetOrchardSpendingKey(
    uint32_t account) const {
  return std::nullopt;
}

}  // namespace brave_wallet
