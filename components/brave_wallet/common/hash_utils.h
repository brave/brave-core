/* Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_WALLET_COMMON_HASH_UTILS_H_
#define BRAVE_COMPONENTS_BRAVE_WALLET_COMMON_HASH_UTILS_H_

#include <stddef.h>
#include <stdint.h>

#include <array>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>

#include "base/containers/span.h"
#include "brave/components/brave_wallet/common/eth_abi_utils.h"
#include "crypto/hash.h"

namespace brave_wallet {

inline constexpr size_t kKeccakHashLength = 32;
inline constexpr size_t kRipemd160HashLength = 20;
inline constexpr size_t kBlake2bPersonalizerLength = 16;
inline constexpr size_t kBlake2bMaxLength = 64;
inline constexpr size_t kBlake2sPersonalizerLength = 8;
inline constexpr size_t kBlake2s256Length = 32;

using KeccakHashArray = std::array<uint8_t, kKeccakHashLength>;
using SHA256HashArray = std::array<uint8_t, crypto::hash::kSha256Size>;
using Ripemd160HashArray = std::array<uint8_t, kRipemd160HashLength>;

KeccakHashArray KeccakHash(base::span<const uint8_t> input);

// Returns the hex encoding of the first 4 bytes of the hash.
// For example: keccak('balanceOf(address)')
std::string GetFunctionHash(std::string_view input);
eth_abi::Bytes4 GetFunctionHashBytes4(std::string_view input);

// Implement namehash algorithm based on EIP-137 spec.
// Used for converting domain names in the classic format (ex: brave.crypto) to
// an ERC-721 token for ENS and Unstoppable Domains.
eth_abi::Bytes32 Namehash(std::string_view name);

// sha256(sha256(input))
SHA256HashArray DoubleSHA256Hash(base::span<const uint8_t> input);

// ripemd160(sha256(input))
Ripemd160HashArray Hash160(base::span<const uint8_t> input);

void Blake2bHash(
    std::initializer_list<base::span<const uint8_t>> payloads,
    base::span<uint8_t> hash_out,
    std::optional<base::span<const uint8_t, kBlake2bPersonalizerLength>>
        personalizer = std::nullopt);

template <size_t T>
  requires(T > 0 && T <= kBlake2bMaxLength)
std::array<uint8_t, T> Blake2bHash(
    std::initializer_list<base::span<const uint8_t>> payloads,
    std::optional<base::span<const uint8_t, kBlake2bPersonalizerLength>>
        personalizer = std::nullopt) {
  std::array<uint8_t, T> result;
  Blake2bHash(payloads, result, personalizer);
  return result;
}

std::array<uint8_t, kBlake2s256Length> Blake2s256Hash(
    base::span<const uint8_t> payload,
    base::span<const uint8_t, kBlake2sPersonalizerLength> personalizer);

}  // namespace brave_wallet

#endif  // BRAVE_COMPONENTS_BRAVE_WALLET_COMMON_HASH_UTILS_H_
