/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_account/key_wrapping.h"

#include "base/check_op.h"
#include "base/containers/extend.h"
#include "crypto/aead.h"
#include "crypto/hash.h"
#include "crypto/kdf.h"
#include "crypto/random.h"

namespace brave_account {

namespace {

constexpr crypto::aead::Algorithm kAlgorithm = crypto::aead::AES_256_GCM;
constexpr std::size_t kNonceSize = 12;
constexpr std::size_t kTagSize = 16;
constexpr std::size_t kWrappedKeySize = kNonceSize + kKeySize + kTagSize;
constexpr std::string_view kExportKeyInfo = "brave-account-export-key";

}  // namespace

Key DeriveKeyFromExportKey(
    base::span<const uint8_t, kExportKeySize> export_key) {
  return crypto::kdf::Hkdf<kKeySize>(crypto::hash::kSha512, export_key,
                                     /*salt=*/{},
                                     base::as_byte_span(kExportKeyInfo));
}

std::vector<uint8_t> WrapKey(const Key& key_encryption_key,
                             const Key& key,
                             std::string_view additional_data) {
  const auto nonce = crypto::RandBytesAsArray<kNonceSize>();
  std::vector<uint8_t> wrapped_key(nonce.begin(), nonce.end());
  base::Extend(wrapped_key,
               crypto::aead::Seal(kAlgorithm, key_encryption_key, key, nonce,
                                  base::as_byte_span(additional_data)));
  CHECK_EQ(wrapped_key.size(), kWrappedKeySize);
  return wrapped_key;
}

std::optional<Key> UnwrapKey(const Key& key_encryption_key,
                             base::span<const uint8_t> wrapped_key,
                             std::string_view additional_data) {
  if (wrapped_key.size() != kWrappedKeySize) {
    return std::nullopt;
  }

  const auto [nonce, ciphertext] = wrapped_key.split_at(kNonceSize);
  auto plaintext =
      crypto::aead::Open(kAlgorithm, key_encryption_key, ciphertext, nonce,
                         base::as_byte_span(additional_data));
  if (!plaintext) {
    return std::nullopt;
  }

  Key key;
  base::span(key).copy_from(*plaintext);
  return key;
}

}  // namespace brave_account
