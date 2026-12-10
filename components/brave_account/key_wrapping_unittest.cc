/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_account/key_wrapping.h"

#include <array>
#include <cstdint>
#include <numeric>
#include <optional>
#include <vector>

#include "base/strings/string_number_conversions.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace brave_account {

namespace {

std::array<uint8_t, kExportKeySize> MakeExportKey() {
  std::array<uint8_t, kExportKeySize> export_key;
  std::iota(export_key.begin(), export_key.end(), 0);
  return export_key;
}

Key MakeKey(uint8_t value) {
  Key key;
  key.fill(value);
  return key;
}

}  // namespace

TEST(KeyWrappingTest, DeriveKeyFromExportKey) {
  EXPECT_EQ(base::HexEncodeLower(DeriveKeyFromExportKey(MakeExportKey())),
            "38fb4b768832b83858146956d33cb6be56871d044b99691590cd12676aeabd7f");
}

TEST(KeyWrappingTest, UnwrapKeyReturnsWrappedKey) {
  const Key key_encryption_key = MakeKey(1);
  const Key key = MakeKey(2);

  EXPECT_EQ(UnwrapKey(key_encryption_key,
                      WrapKey(key_encryption_key, key, "accounts/wrapping"),
                      "accounts/wrapping"),
            key);
}

TEST(KeyWrappingTest, WrapKeyUsesFreshNonce) {
  const Key key_encryption_key = MakeKey(1);
  const Key key = MakeKey(2);

  EXPECT_NE(WrapKey(key_encryption_key, key, "accounts/wrapping"),
            WrapKey(key_encryption_key, key, "accounts/wrapping"));
}

TEST(KeyWrappingTest, UnwrapKeyFailsWithWrongKeyEncryptionKey) {
  const auto wrapped_key = WrapKey(MakeKey(1), MakeKey(2), "accounts/wrapping");

  EXPECT_EQ(UnwrapKey(MakeKey(3), wrapped_key, "accounts/wrapping"),
            std::nullopt);
}

TEST(KeyWrappingTest, UnwrapKeyFailsWithWrongAdditionalData) {
  const Key key_encryption_key = MakeKey(1);
  const auto wrapped_key =
      WrapKey(key_encryption_key, MakeKey(2), "accounts/wrapping");

  EXPECT_EQ(UnwrapKey(key_encryption_key, wrapped_key, "sync/sync-enc"),
            std::nullopt);
}

TEST(KeyWrappingTest, UnwrapKeyFailsWithTamperedWrappedKey) {
  const Key key_encryption_key = MakeKey(1);
  auto wrapped_key =
      WrapKey(key_encryption_key, MakeKey(2), "accounts/wrapping");
  wrapped_key.back() ^= 1;

  EXPECT_EQ(UnwrapKey(key_encryption_key, wrapped_key, "accounts/wrapping"),
            std::nullopt);
}

TEST(KeyWrappingTest, UnwrapKeyFailsWithWrongSize) {
  const Key key_encryption_key = MakeKey(1);
  auto wrapped_key =
      WrapKey(key_encryption_key, MakeKey(2), "accounts/wrapping");

  wrapped_key.pop_back();
  EXPECT_EQ(UnwrapKey(key_encryption_key, wrapped_key, "accounts/wrapping"),
            std::nullopt);

  EXPECT_EQ(UnwrapKey(key_encryption_key, std::vector<uint8_t>(),
                      "accounts/wrapping"),
            std::nullopt);
}

}  // namespace brave_account
