/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_account/key_wrapping.h"

#include "crypto/aead.h"
#include "crypto/hash.h"
#include "crypto/kdf.h"
#include "crypto/random.h"

namespace brave_account {

namespace {

constexpr crypto::aead::Algorithm kAlgorithm = crypto::aead::AES_256_GCM;
constexpr std::size_t kNonceSize = 12;
constexpr std::size_t kTagSize = 16;
constexpr std::string_view kExportKeyInfo = "brave-account-export-key";

static_assert(kWrappedKeySize == kNonceSize + kKeySize + kTagSize);

}  // namespace

Key DeriveKeyFromExportKey(
    base::span<const uint8_t, kExportKeySize> export_key) {
  return crypto::kdf::Hkdf<kKeySize>(crypto::hash::kSha512, export_key,
                                     /*salt=*/{},
                                     base::as_byte_span(kExportKeyInfo));
}

WrappedKey WrapKey(const Key& key_encryption_key,
                   const Key& key,
                   std::string_view additional_data) {
  WrappedKey wrapped_key;
  auto [nonce, ciphertext] = base::span(wrapped_key).split_at<kNonceSize>();
  crypto::RandBytes(nonce);
  ciphertext.copy_from(crypto::aead::Seal(kAlgorithm, key_encryption_key, key,
                                          nonce,
                                          base::as_byte_span(additional_data)));
  return wrapped_key;
}

std::optional<Key> UnwrapKey(
    const Key& key_encryption_key,
    base::span<const uint8_t, kWrappedKeySize> wrapped_key,
    std::string_view additional_data) {
  const auto [nonce, ciphertext] = wrapped_key.split_at<kNonceSize>();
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
