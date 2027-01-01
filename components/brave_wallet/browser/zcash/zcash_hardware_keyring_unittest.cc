/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_wallet/browser/zcash/zcash_hardware_keyring.h"

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/strings/string_number_conversions.h"
#include "base/test/task_environment.h"
#include "base/test/test_future.h"
#include "brave/components/brave_wallet/browser/keyring_service.h"
#include "brave/components/brave_wallet/browser/keyring_service_prefs.h"
#include "brave/components/brave_wallet/browser/pref_names.h"
#include "brave/components/brave_wallet/browser/test_utils.h"
#include "brave/components/brave_wallet/common/common_utils.h"
#include "brave/components/brave_wallet/common/test_utils.h"
#include "components/sync_preferences/testing_pref_service_syncable.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace brave_wallet {

namespace {

// Returns dummy 96-byte filler encoded as hex. These are NOT structurally
// valid Orchard FVKs (no curve-point checks in PR 1); they only exercise the
// PR 1 length/hex/non-zero checks.
std::string MakeTestFvkHex(uint8_t fill_byte) {
  OrchardFullViewKey fvk{};
  fvk.fill(fill_byte);
  return base::HexEncode(fvk);
}

// Decodes a test FVK that must pass the PR 1 length/hex/non-zero checks.
OrchardFullViewKey DecodeTestFvk(const std::string& fvk_hex) {
  auto fvk = ZCashHardwareKeyring::DecodeFullViewKeyHex(fvk_hex);
  CHECK(fvk);
  return *fvk;
}

}  // namespace

TEST(ZCashHardwareKeyringUnitTest, AddAndRetrieveFullViewKey) {
  ZCashHardwareKeyring mainnet_keyring(mojom::KeyringId::kZCashHardware);
  EXPECT_EQ(mainnet_keyring.keyring_id(), mojom::KeyringId::kZCashHardware);

  const std::string fvk_hex_0 = MakeTestFvkHex(0x11);
  const std::string fvk_hex_1 = MakeTestFvkHex(0x22);

  ASSERT_TRUE(mainnet_keyring.AddAccount(0, DecodeTestFvk(fvk_hex_0)));
  ASSERT_TRUE(mainnet_keyring.AddAccount(1, DecodeTestFvk(fvk_hex_1)));

  auto fvk_0 = mainnet_keyring.GetOrchardFullViewKey(0);
  ASSERT_TRUE(fvk_0.has_value());
  EXPECT_EQ(base::HexEncode(*fvk_0), fvk_hex_0);

  auto fvk_1 = mainnet_keyring.GetOrchardFullViewKey(1);
  ASSERT_TRUE(fvk_1.has_value());
  EXPECT_EQ(base::HexEncode(*fvk_1), fvk_hex_1);

  EXPECT_FALSE(mainnet_keyring.GetOrchardFullViewKey(2).has_value());

  // Air-gapped / watch-only invariant: spending key must always be nullopt.
  EXPECT_FALSE(mainnet_keyring.GetOrchardSpendingKey(0).has_value());
  EXPECT_FALSE(mainnet_keyring.GetOrchardSpendingKey(1).has_value());
  EXPECT_FALSE(mainnet_keyring.GetOrchardSpendingKey(2).has_value());
}

TEST(ZCashHardwareKeyringUnitTest, RejectsInvalidOrDuplicateInputs) {
  ZCashHardwareKeyring testnet_keyring(mojom::KeyringId::kZCashHardwareTestnet);
  EXPECT_EQ(testnet_keyring.keyring_id(),
            mojom::KeyringId::kZCashHardwareTestnet);

  // Empty, wrong length (95 bytes / 97 bytes), and non-hex strings rejected.
  EXPECT_FALSE(ZCashHardwareKeyring::DecodeFullViewKeyHex(""));
  EXPECT_FALSE(
      ZCashHardwareKeyring::DecodeFullViewKeyHex(std::string(190, 'a')));
  EXPECT_FALSE(
      ZCashHardwareKeyring::DecodeFullViewKeyHex(std::string(194, 'a')));
  EXPECT_FALSE(
      ZCashHardwareKeyring::DecodeFullViewKeyHex(std::string(192, 'z')));
  EXPECT_FALSE(testnet_keyring.GetOrchardFullViewKey(0).has_value());

  // All-zero 96 bytes rejected.
  EXPECT_FALSE(
      ZCashHardwareKeyring::DecodeFullViewKeyHex(MakeTestFvkHex(0x00)));

  // Length-checked import succeeds, duplicate index fails without overwriting.
  const std::string fvk_hex_0 = MakeTestFvkHex(0x33);
  const std::string fvk_hex_dup = MakeTestFvkHex(0x44);
  ASSERT_TRUE(testnet_keyring.AddAccount(0, DecodeTestFvk(fvk_hex_0)));
  EXPECT_FALSE(testnet_keyring.AddAccount(0, DecodeTestFvk(fvk_hex_dup)));

  auto stored = testnet_keyring.GetOrchardFullViewKey(0);
  ASSERT_TRUE(stored.has_value());
  EXPECT_EQ(base::HexEncode(*stored), fvk_hex_0);

  // The same FVK under another index is rejected, including a case variant
  // of the stored key (duplicates are compared on decoded bytes).
  EXPECT_FALSE(testnet_keyring.AddAccount(1, DecodeTestFvk(fvk_hex_0)));
  EXPECT_FALSE(testnet_keyring.AddAccount(
      1, DecodeTestFvk(base::ToLowerASCII(fvk_hex_0))));
  EXPECT_TRUE(testnet_keyring.HasFullViewKey(DecodeTestFvk(fvk_hex_0)));
  EXPECT_FALSE(testnet_keyring.HasFullViewKey(DecodeTestFvk(fvk_hex_dup)));
  EXPECT_FALSE(testnet_keyring.GetOrchardFullViewKey(1).has_value());

  // Removal clears FVK and allows re-import at that index.
  EXPECT_TRUE(testnet_keyring.RemoveAccount(0));
  EXPECT_FALSE(testnet_keyring.RemoveAccount(0));
  EXPECT_FALSE(testnet_keyring.GetOrchardFullViewKey(0).has_value());
  EXPECT_FALSE(testnet_keyring.HasFullViewKey(DecodeTestFvk(fvk_hex_0)));
}

TEST(ZCashHardwareKeyringUnitTest, KeyringServiceViewingKeySyncInvariant) {
  base::test::TaskEnvironment task_environment;
  sync_preferences::TestingPrefServiceSyncable profile_prefs;
  sync_preferences::TestingPrefServiceSyncable local_state;
  RegisterProfilePrefs(profile_prefs.registry());
  RegisterLocalStatePrefs(local_state.registry());

  KeyringService keyring_service(nullptr, &profile_prefs, &local_state);

  base::test::TestFuture<const std::optional<std::string>&> create_future;
  keyring_service.CreateWallet(kTestWalletPassword,
                               create_future.GetCallback());
  ASSERT_TRUE(create_future.Get().has_value());

  const std::string fvk_hex = MakeTestFvkHex(0xab);
  auto hw_info = mojom::HardwareWalletAccount::New(
      fvk_hex, "m/32'/133'/0'", "Keystone Zcash",
      mojom::HardwareVendor::kKeystone, "keystone_01",
      mojom::KeyringId::kZCashHardware);

  // PR 1: the Zcash hardware import is browser-process only (no Mojo method).
  ASSERT_TRUE(keyring_service.AddZCashHardwareAccountSync(std::move(hw_info)));

  auto account_id = MakeIndexBasedAccountId(
      mojom::CoinType::ZEC, mojom::KeyringId::kZCashHardware,
      mojom::AccountKind::kHardware, 0);
  ASSERT_TRUE(IsZCashAccount(account_id));

  // ZCashShieldSyncService requires only GetOrchardFullViewKey.
  auto fvk = keyring_service.GetOrchardFullViewKey(account_id);
  ASSERT_TRUE(fvk.has_value());
  EXPECT_EQ(base::HexEncode(*fvk), fvk_hex);

  // Spending key must strictly remain unavailable for Keystone / viewing-key
  // accounts.
  EXPECT_FALSE(keyring_service.GetOrchardSpendingKey(account_id).has_value());
}

class KeyringServiceZCashHardwareUnitTest : public testing::Test {
 public:
  KeyringServiceZCashHardwareUnitTest() = default;

 protected:
  void SetUp() override {
    RegisterProfilePrefs(profile_prefs_.registry());
    RegisterLocalStatePrefs(local_state_.registry());
    keyring_service_ =
        std::make_unique<KeyringService>(nullptr, &profile_prefs_, &local_state_);
    base::test::TestFuture<const std::optional<std::string>&> create_future;
    keyring_service_->CreateWallet(kTestWalletPassword,
                                   create_future.GetCallback());
    ASSERT_TRUE(create_future.Get().has_value());
  }

  mojom::AccountInfoPtr AddZCashHardware(const std::string& fvk_hex,
                                         mojom::HardwareVendor vendor =
                                             mojom::HardwareVendor::kKeystone) {
    return keyring_service_->AddZCashHardwareAccountSync(
        mojom::HardwareWalletAccount::New(
            fvk_hex, "m/32'/133'/0'", "Keystone Zcash", vendor, "keystone_01",
            mojom::KeyringId::kZCashHardware));
  }

  std::optional<int> NextAccountIndex() {
    return profile_prefs_.GetDict(kBraveWalletKeyrings)
        .FindIntByDottedPath("zcash_hardware.next_account_index");
  }

  base::test::TaskEnvironment task_environment_;
  sync_preferences::TestingPrefServiceSyncable profile_prefs_;
  sync_preferences::TestingPrefServiceSyncable local_state_;
  std::unique_ptr<KeyringService> keyring_service_;
};

// Regression test for the index-based prefs helpers: listing accounts with
// Zcash enabled (default) and no hardware accounts must not CHECK-crash.
TEST_F(KeyringServiceZCashHardwareUnitTest, GetAllAccountInfosWithoutHardware) {
  const auto& accounts = keyring_service_->GetAllAccountInfos();
  for (const auto& account : accounts) {
    EXPECT_FALSE(IsZCashHardwareKeyring(account->account_id->keyring_id));
  }
  EXPECT_TRUE(
      GetHardwareAccountsForKeyring(&profile_prefs_,
                                    mojom::KeyringId::kZCashHardware)
          .empty());
}

TEST_F(KeyringServiceZCashHardwareUnitTest, AddListLockUnlockRemove) {
  auto added = AddZCashHardware(MakeTestFvkHex(0xab));
  ASSERT_TRUE(added);
  EXPECT_EQ(added->account_id->keyring_id, mojom::KeyringId::kZCashHardware);
  EXPECT_EQ(NextAccountIndex(), 1);

  bool listed = false;
  for (const auto& account : keyring_service_->GetAllAccountInfos()) {
    listed |= account->account_id == added->account_id;
  }
  EXPECT_TRUE(listed);

  // Mojo-valid account info: non-nullable transparent fields are never null.
  auto zcash_info = keyring_service_->GetZCashAccountInfo(added->account_id);
  ASSERT_TRUE(zcash_info);
  ASSERT_TRUE(zcash_info->next_transparent_receive_address);
  ASSERT_TRUE(zcash_info->next_transparent_change_address);

  // Lock clears in-memory keyrings; unlock reloads the FVK from prefs.
  keyring_service_->Lock();
  ASSERT_TRUE(keyring_service_->UnlockSync(kTestWalletPassword));
  auto fvk = keyring_service_->GetOrchardFullViewKey(added->account_id);
  ASSERT_TRUE(fvk.has_value());
  EXPECT_EQ(base::HexEncode(*fvk), MakeTestFvkHex(0xab));

  base::test::TestFuture<bool> remove_future;
  keyring_service_->RemoveAccount(added->account_id.Clone(),
                                  kTestWalletPassword,
                                  remove_future.GetCallback());
  EXPECT_TRUE(remove_future.Get());
  EXPECT_TRUE(GetHardwareAccountsForKeyring(&profile_prefs_,
                                            mojom::KeyringId::kZCashHardware)
                  .empty());
}

TEST_F(KeyringServiceZCashHardwareUnitTest,
       RejectedImportLeavesPrefsAndIndexUnchanged) {
  // Malformed FVK.
  EXPECT_FALSE(AddZCashHardware(std::string(192, 'z')));
  EXPECT_FALSE(AddZCashHardware(MakeTestFvkHex(0x00)));
  // Unsupported vendor.
  EXPECT_FALSE(
      AddZCashHardware(MakeTestFvkHex(0x11), mojom::HardwareVendor::kLedger));
  EXPECT_EQ(NextAccountIndex(), std::nullopt);
  EXPECT_TRUE(GetHardwareAccountsForKeyring(&profile_prefs_,
                                            mojom::KeyringId::kZCashHardware)
                  .empty());

  ASSERT_TRUE(AddZCashHardware(MakeTestFvkHex(0x11)));
  EXPECT_EQ(NextAccountIndex(), 1);
  EXPECT_FALSE(AddZCashHardware("bad"));
  EXPECT_EQ(NextAccountIndex(), 1);
}

TEST_F(KeyringServiceZCashHardwareUnitTest,
       GenericAddHardwareAccountsRejectsZCashHardware) {
  std::vector<mojom::HardwareWalletAccountPtr> infos;
  infos.push_back(mojom::HardwareWalletAccount::New(
      MakeTestFvkHex(0xcd), "m/32'/133'/0'", "Keystone Zcash",
      mojom::HardwareVendor::kKeystone, "keystone_01",
      mojom::KeyringId::kZCashHardware));
  EXPECT_TRUE(keyring_service_->AddHardwareAccountsSync(std::move(infos)).empty());

  for (const auto& account : keyring_service_->GetAllAccountInfos()) {
    EXPECT_NE(account->address, MakeTestFvkHex(0xcd));
    EXPECT_FALSE(IsZCashHardwareKeyring(account->account_id->keyring_id));
  }
}

TEST_F(KeyringServiceZCashHardwareUnitTest,
       MalformedPrefsEntriesAreSkippedOnUnlock) {
  ASSERT_TRUE(AddZCashHardware(MakeTestFvkHex(0xab)));

  // Corrupt prefs: append entries missing the FVK, and with a malformed FVK.
  {
    ScopedDictPrefUpdate update(&profile_prefs_, kBraveWalletKeyrings);
    base::ListValue* metas =
        update->EnsureDict("zcash_hardware")->EnsureList(kAccountMetas);
    base::DictValue missing_fvk;
    missing_fvk.Set(kAccountIndex, 1);
    missing_fvk.Set(kAccountName, "missing fvk");
    missing_fvk.SetByDottedPath("hardware.vendor", "Keystone");
    missing_fvk.SetByDottedPath("hardware.derivation_path", "m/32'/133'/1'");
    missing_fvk.SetByDottedPath("hardware.device_id", "keystone_01");
    metas->Append(std::move(missing_fvk));
    base::DictValue bad_fvk = metas->front().GetDict().Clone();
    bad_fvk.Set(kAccountIndex, 2);
    bad_fvk.SetByDottedPath(kZCashOrchardFvk, "not-hex");
    metas->Append(std::move(bad_fvk));
  }

  keyring_service_->Lock();
  ASSERT_TRUE(keyring_service_->UnlockSync(kTestWalletPassword));

  auto accounts = GetHardwareAccountsForKeyring(
      &profile_prefs_, mojom::KeyringId::kZCashHardware);
  ASSERT_EQ(accounts.size(), 1u);
  EXPECT_EQ(accounts[0].account_index, 0u);
}

TEST_F(KeyringServiceZCashHardwareUnitTest,
       RejectsDuplicateFvkWithoutAdvancingIndex) {
  auto first = AddZCashHardware(MakeTestFvkHex(0x11));
  ASSERT_TRUE(first);
  EXPECT_EQ(NextAccountIndex(), 1);

  // Same key, same case and lower case: both rejected, index unchanged.
  EXPECT_FALSE(AddZCashHardware(MakeTestFvkHex(0x11)));
  EXPECT_FALSE(AddZCashHardware(base::ToLowerASCII(MakeTestFvkHex(0x11))));
  EXPECT_EQ(NextAccountIndex(), 1);
  EXPECT_EQ(GetHardwareAccountsForKeyring(&profile_prefs_,
                                          mojom::KeyringId::kZCashHardware)
                .size(),
            1u);

  // A different key is still accepted.
  auto second = AddZCashHardware(MakeTestFvkHex(0x22));
  ASSERT_TRUE(second);
  EXPECT_EQ(second->account_id->account_index, 1u);
  EXPECT_EQ(NextAccountIndex(), 2);

  // After removal the key can be imported again.
  base::test::TestFuture<bool> remove_future;
  keyring_service_->RemoveAccount(
      first->account_id.Clone(), kTestWalletPassword,
      remove_future.GetCallback());
  EXPECT_TRUE(remove_future.Get());
  EXPECT_TRUE(AddZCashHardware(MakeTestFvkHex(0x11)));
}

TEST_F(KeyringServiceZCashHardwareUnitTest,
       DuplicateAndNonKeystonePrefsEntriesAreDroppedOnUnlock) {
  ASSERT_TRUE(AddZCashHardware(MakeTestFvkHex(0xab)));

  {
    ScopedDictPrefUpdate update(&profile_prefs_, kBraveWalletKeyrings);
    base::ListValue* metas =
        update->EnsureDict("zcash_hardware")->EnsureList(kAccountMetas);
    const base::DictValue base_entry = metas->front().GetDict().Clone();
    // Duplicate account_index with a different FVK.
    base::DictValue dup_index = base_entry.Clone();
    dup_index.SetByDottedPath(kZCashOrchardFvk, MakeTestFvkHex(0xcd));
    metas->Append(std::move(dup_index));
    // Duplicate FVK (lower-case) under a new index.
    base::DictValue dup_fvk = base_entry.Clone();
    dup_fvk.Set(kAccountIndex, 5);
    dup_fvk.SetByDottedPath(kZCashOrchardFvk,
                            base::ToLowerASCII(MakeTestFvkHex(0xab)));
    metas->Append(std::move(dup_fvk));
    // Non-Keystone vendor.
    base::DictValue ledger = base_entry.Clone();
    ledger.Set(kAccountIndex, 6);
    ledger.SetByDottedPath(kZCashOrchardFvk, MakeTestFvkHex(0xee));
    ledger.SetByDottedPath("hardware.vendor", "Ledger");
    metas->Append(std::move(ledger));
  }

  keyring_service_->Lock();
  ASSERT_TRUE(keyring_service_->UnlockSync(kTestWalletPassword));

  // Only the first persisted entry survives, in prefs view and in memory.
  auto accounts = GetHardwareAccountsForKeyring(
      &profile_prefs_, mojom::KeyringId::kZCashHardware);
  ASSERT_EQ(accounts.size(), 1u);
  EXPECT_EQ(accounts[0].account_index, 0u);
  ASSERT_TRUE(accounts[0].zcash_orchard_fvk);
  EXPECT_EQ(*accounts[0].zcash_orchard_fvk, MakeTestFvkHex(0xab));

  size_t listed = 0;
  for (const auto& account : keyring_service_->GetAllAccountInfos()) {
    listed += IsZCashHardwareKeyring(account->account_id->keyring_id) ? 1 : 0;
  }
  EXPECT_EQ(listed, 1u);

  auto id0 = MakeIndexBasedAccountId(
      mojom::CoinType::ZEC, mojom::KeyringId::kZCashHardware,
      mojom::AccountKind::kHardware, 0);
  auto fvk = keyring_service_->GetOrchardFullViewKey(id0);
  ASSERT_TRUE(fvk.has_value());
  EXPECT_EQ(base::HexEncode(*fvk), MakeTestFvkHex(0xab));
  auto id5 = id0.Clone();
  id5->account_index = 5;
  EXPECT_FALSE(keyring_service_->GetZCashAccountInfo(id5));
}

TEST_F(KeyringServiceZCashHardwareUnitTest,
       LowerCaseFvkInPrefsIsCanonicalizedOnLoad) {
  ASSERT_TRUE(AddZCashHardware(MakeTestFvkHex(0xab)));
  {
    ScopedDictPrefUpdate update(&profile_prefs_, kBraveWalletKeyrings);
    base::ListValue* metas =
        update->EnsureDict("zcash_hardware")->EnsureList(kAccountMetas);
    metas->front().GetDict().SetByDottedPath(
        kZCashOrchardFvk, base::ToLowerASCII(MakeTestFvkHex(0xab)));
  }
  auto accounts = GetHardwareAccountsForKeyring(
      &profile_prefs_, mojom::KeyringId::kZCashHardware);
  ASSERT_EQ(accounts.size(), 1u);
  ASSERT_TRUE(accounts[0].zcash_orchard_fvk);
  EXPECT_EQ(*accounts[0].zcash_orchard_fvk, MakeTestFvkHex(0xab));
}

TEST_F(KeyringServiceZCashHardwareUnitTest,
       HardwareAccountReportsNoTransparentAddress) {
  auto added = AddZCashHardware(MakeTestFvkHex(0xab));
  ASSERT_TRUE(added);
  auto zcash_info = keyring_service_->GetZCashAccountInfo(added->account_id);
  ASSERT_TRUE(zcash_info);
  EXPECT_FALSE(
      HasTransparentAddress(zcash_info->next_transparent_receive_address));
  EXPECT_FALSE(
      HasTransparentAddress(zcash_info->next_transparent_change_address));
  EXPECT_FALSE(HasTransparentAddress(nullptr));
}

}  // namespace brave_wallet
