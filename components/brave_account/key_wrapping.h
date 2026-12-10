/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_ACCOUNT_KEY_WRAPPING_H_
#define BRAVE_COMPONENTS_BRAVE_ACCOUNT_KEY_WRAPPING_H_

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

#include "base/containers/span.h"

namespace brave_account {

inline constexpr std::size_t kExportKeySize = 64;
inline constexpr std::size_t kKeySize = 32;
inline constexpr std::size_t kWrappedKeySize = 60;

using Key = std::array<uint8_t, kKeySize>;
using WrappedKey = std::array<uint8_t, kWrappedKeySize>;

// Derives the key encryption key from OPAQUE's `export_key` with HKDF-SHA512.
Key DeriveKeyFromExportKey(
    base::span<const uint8_t, kExportKeySize> export_key);

// Encrypts `key` under `key_encryption_key` with AES-256-GCM and a random
// nonce, binding `additional_data`. Returns the nonce followed by the
// ciphertext and its tag.
WrappedKey WrapKey(const Key& key_encryption_key,
                   const Key& key,
                   std::string_view additional_data);

// Reverses `WrapKey()`. Returns `std::nullopt` if `wrapped_key` wasn't
// produced with `key_encryption_key` and `additional_data`, or was tampered
// with.
std::optional<Key> UnwrapKey(
    const Key& key_encryption_key,
    base::span<const uint8_t, kWrappedKeySize> wrapped_key,
    std::string_view additional_data);

}  // namespace brave_account

#endif  // BRAVE_COMPONENTS_BRAVE_ACCOUNT_KEY_WRAPPING_H_
