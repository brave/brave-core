/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_POLKADOT_POLKADOT_DAPP_UTILS_H_
#define BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_POLKADOT_POLKADOT_DAPP_UTILS_H_

#include <string>
#include <string_view>
#include <vector>

#include "base/containers/span.h"
#include "brave/components/brave_wallet/common/brave_wallet.mojom.h"
#include "brave/components/brave_wallet/common/brave_wallet_constants.h"

namespace brave_wallet {

inline constexpr char kPolkadotSr25519KeypairType[] = "sr25519";
inline constexpr char kPolkadotObfuscatedAccountName[] = "Brave Wallet Account";

class KeyringService;

// Ids of every Polkadot account a dapp can be granted access to.
std::vector<mojom::AccountIdPtr> GetPolkadotDappAccountIds(
    KeyringService* keyring_service);

// The Polkadot account a dapp should be talking to, out of `allowed_accounts`.
// `allowed_accounts` is passed in rather than queried from the delegate so
// callers can use the list a permission request just resolved with, before the
// iOS front-end database has necessarily finished writing it.
mojom::AccountIdPtr GetPolkadotPreferredDappAccount(
    KeyringService* keyring_service,
    const std::vector<mojom::AccountIdPtr>& allowed_accounts);

// Converts an account into the `InjectedAccount` shape dapps expect.
mojom::PolkadotInjectedAccountPtr MakePolkadotInjectedAccount(
    const mojom::AccountInfo& account);

// Sanity check to make sure our untrusted frame gave us a proper
// SignaturePayload. Payloads are defined to begin with the Call being used
// while extension data trails behind. This function verifies the Call prefix.
bool PolkadotSignaturePayloadMatchesCall(
    base::span<const uint8_t> signature_payload,
    std::string_view payload_json);

// Return whether or not the JSON returned from asHuman() contains a restricted
// address. Non-JSON input returns true by default. Checks every string value in
// the provided JSON. Strings are checked verbatim against the restricted list,
// and if applicable ss58-decoded and the raw public key is checked against the
// list. Public keys as hex-prefixed strings are also checked against the list.
bool PolkadotHumanCallIsRestricted(std::string_view as_human_json);

// A `SignerResult.signature`: the signature behind its `MultiSignature` variant
// index, hex-encoded. polkadot-js hands what a signer returns straight to
// `MultiSignature`, so a bare 64-byte signature would be read as the wrong
// variant.
std::string MakePolkadotSignerSignatureHex(
    base::span<const uint8_t, kSr25519SignatureSize> signature);

}  // namespace brave_wallet

#endif  // BRAVE_COMPONENTS_BRAVE_WALLET_BROWSER_POLKADOT_POLKADOT_DAPP_UTILS_H_
