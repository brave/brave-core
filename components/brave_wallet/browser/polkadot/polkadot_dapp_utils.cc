/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_wallet/browser/polkadot/polkadot_dapp_utils.h"

#include <algorithm>
#include <string>

#include "base/containers/span.h"
#include "base/json/json_reader.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/values.h"
#include "brave/components/brave_wallet/browser/blockchain_registry.h"
#include "brave/components/brave_wallet/browser/keyring_service.h"
#include "brave/components/brave_wallet/common/encoding_utils.h"
#include "brave/components/brave_wallet/common/hex_utils.h"

namespace brave_wallet {

namespace {

// `MultiSignature::Sr25519`'s variant index. Our Polkadot keyrings only hold
// sr25519 keypairs.
// https://github.com/polkadot-js/api/blob/master/packages/types/src/interfaces/extrinsics/definitions.ts
inline constexpr uint8_t kSr25519MultiSignatureIndex = 1;
constexpr std::string_view kMethodKey = "method";

bool IsPolkadotDappAccount(const mojom::AccountIdPtr& account_id) {
  return account_id->keyring_id == mojom::KeyringId::kPolkadotMainnet ||
         account_id->keyring_id == mojom::KeyringId::kPolkadotImport;
}

// Determine if the given string maps to a restricted address.
bool IsRestrictedHumanValue(const std::string& value) {
  auto* registry = BlockchainRegistry::GetInstance();

  // Do a rote lookup as some transactions contain ETH addresses.
  if (registry->IsRestrictedAddress(value)) {
    return true;
  }

  // A raw `[u8; 32]`, which is an account's public key.
  if (auto bytes = PrefixedHexStringToBytes(value);
      bytes && bytes->size() == kSs58PublicKeySize) {
    return registry->IsRestrictedSubstratePublicKey(
        base::span(*bytes).first<kSs58PublicKeySize>());
  }

  // An ss58 address, which the list may hold under a different prefix.
  auto ss58_address = Ss58Address::Decode(value);
  return ss58_address.has_value() &&
         registry->IsRestrictedSubstratePublicKey(ss58_address->public_key);
}

bool HasRestrictedHumanValue(const base::Value& json_value) {
  // Recursively probe the provided JSON value, taking all string-based values
  // and running them through our restricted address checking. Recursion is safe
  // because our JSON parsing routines cap depth at 200 so we can never exceed
  // 200 stack frames.

  // Avoid the banned pattern of GetIfString() and skip GetIfStr() as all the
  // functions we call require `const std::string&`.
  if (json_value.is_string()) {
    return IsRestrictedHumanValue(json_value.GetString());
  }

  if (const auto* dict = json_value.GetIfDict()) {
    return std::ranges::any_of(*dict, [](const auto& key_val_pair) {
      const auto [key, value] = key_val_pair;
      return HasRestrictedHumanValue(value);
    });
  }

  if (const auto* list = json_value.GetIfList()) {
    return std::ranges::any_of(*list, HasRestrictedHumanValue);
  }

  return false;
}

}  // namespace

std::vector<mojom::AccountIdPtr> GetPolkadotDappAccountIds(
    KeyringService* keyring_service) {
  std::vector<mojom::AccountIdPtr> ids;
  for (const auto& account : keyring_service->GetAllAccountInfos()) {
    if (account && account->account_id &&
        IsPolkadotDappAccount(account->account_id)) {
      ids.push_back(account->account_id.Clone());
    }
  }
  return ids;
}

mojom::AccountIdPtr GetPolkadotPreferredDappAccount(
    KeyringService* keyring_service,
    const std::vector<mojom::AccountIdPtr>& allowed_accounts) {
  if (allowed_accounts.empty()) {
    return nullptr;
  }

  auto selected_account = keyring_service->GetSelectedPolkadotDappAccount();
  if (selected_account &&
      std::ranges::contains(allowed_accounts, selected_account->account_id)) {
    return selected_account->account_id.Clone();
  }

  for (const auto& account : keyring_service->GetAllAccountInfos()) {
    if (!IsPolkadotDappAccount(account->account_id)) {
      continue;
    }

    if (std::ranges::contains(allowed_accounts, account->account_id)) {
      return account->account_id.Clone();
    }
  }
  return nullptr;
}

mojom::PolkadotInjectedAccountPtr MakePolkadotInjectedAccount(
    const mojom::AccountInfo& account) {
  return mojom::PolkadotInjectedAccount::New(
      account.address, /*genesis_hash=*/std::nullopt,
      kPolkadotObfuscatedAccountName, kPolkadotSr25519KeypairType);
}

bool PolkadotSignaturePayloadMatchesCall(
    base::span<const uint8_t> signature_payload,
    std::string_view payload_json) {
  auto payload = base::JSONReader::ReadDict(
      payload_json, base::JSONParserOptions::JSON_PARSE_RFC);
  if (!payload) {
    return false;
  }

  const auto* method_hex = payload->FindString(kMethodKey);
  if (!method_hex) {
    return false;
  }

  auto call = PrefixedHexStringToBytes(*method_hex);
  if (!call || call->empty()) {
    return false;
  }

  // The transaction extensions always follow the Call, so it must be longer.
  return signature_payload.size() > call->size() &&
         std::ranges::equal(signature_payload.first(call->size()), *call);
}

bool PolkadotHumanCallIsRestricted(std::string_view as_human_json) {
  auto as_human = base::JSONReader::Read(
      as_human_json, base::JSONParserOptions::JSON_PARSE_RFC);
  if (!as_human) {
    return true;
  }
  return HasRestrictedHumanValue(*as_human);
}

std::string MakePolkadotSignerSignatureHex(
    base::span<const uint8_t, kSr25519SignatureSize> signature) {
  return base::StrCat(
      {"0x",
       base::HexEncodeLower(base::span_from_ref(kSr25519MultiSignatureIndex)),
       base::HexEncodeLower(signature)});
}

}  // namespace brave_wallet
