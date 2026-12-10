/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_account/prefs.h"

#include <optional>
#include <string>

#include "base/check_deref.h"
#include "base/no_destructor.h"
#include "base/values.h"
#include "brave/components/brave_account/mojom/brave_account.mojom.h"
#include "brave/components/brave_account/pref_names.h"
#include "components/prefs/testing_pref_service.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace brave_account::prefs {

namespace {

struct MigrateObsoleteProfilePrefsTestCase {
  std::string test_name;
  // The dict to seed before migrating, or std::nullopt to leave the registered
  // default ({ "kind": "logged-out" }) in place.
  std::optional<base::DictValue> seed;
  // The dict expected after migrating.
  base::DictValue expected_state;
};

base::DictValue LoggedOut() {
  return base::DictValue().Set(keys::kKind, state_kinds::kLoggedOut);
}

base::DictValue LoggedIn() {
  return base::DictValue()
      .Set(keys::kKind, state_kinds::kLoggedIn)
      .Set(keys::kEmail, "email@address.com")
      .Set(keys::kAuthenticationToken, "authentication_token");
}

base::DictValue Verification(int intent) {
  return base::DictValue()
      .Set(keys::kVerificationIntent, intent)
      .Set(keys::kVerificationToken, "verification_token");
}

// A profile that wrote the pref before the default existed has an empty dict
// (no `kind`). The migration stamps { "kind": "logged-out" } onto it.
const MigrateObsoleteProfilePrefsTestCase* StampsKindOntoLegacyEmptyDict() {
  static base::NoDestructor<MigrateObsoleteProfilePrefsTestCase> test_case({
      .test_name = "stamps_kind_onto_legacy_empty_dict",
      .seed = base::DictValue(),
      .expected_state = LoggedOut(),
  });
  return test_case.get();
}

// A freshly-registered pref already carries the default `kind`; the migration
// is a no-op.
const MigrateObsoleteProfilePrefsTestCase* NoOpOnDefaultDict() {
  static base::NoDestructor<MigrateObsoleteProfilePrefsTestCase> test_case({
      .test_name = "no_op_on_default_dict",
      .seed = std::nullopt,
      .expected_state = LoggedOut(),
  });
  return test_case.get();
}

const MigrateObsoleteProfilePrefsTestCase*
LeavesLoggedInWithWrappingKeyUntouched() {
  static base::NoDestructor<MigrateObsoleteProfilePrefsTestCase> test_case({
      .test_name = "leaves_logged_in_with_wrapping_key_untouched",
      .seed = LoggedIn().Set(keys::kWrappingKey, "wrapping_key"),
      .expected_state = LoggedIn().Set(keys::kWrappingKey, "wrapping_key"),
  });
  return test_case.get();
}

const MigrateObsoleteProfilePrefsTestCase* LogsOutLoggedInWithoutWrappingKey() {
  static base::NoDestructor<MigrateObsoleteProfilePrefsTestCase> test_case({
      .test_name = "logs_out_logged_in_without_wrapping_key",
      .seed = LoggedIn().Set(
          keys::kVerification,
          Verification(static_cast<int>(
              mojom::LoggedInVerificationIntent::kChangePassword))),
      .expected_state = LoggedOut(),
  });
  return test_case.get();
}

using BraveAccountPrefsMigrationTest =
    testing::TestWithParam<const MigrateObsoleteProfilePrefsTestCase*>;

}  // namespace

TEST_P(BraveAccountPrefsMigrationTest, MigrateObsoleteProfilePrefs) {
  const auto& test_case = CHECK_DEREF(GetParam());

  TestingPrefServiceSimple pref_service;
  RegisterPrefs(pref_service.registry());

  if (test_case.seed) {
    pref_service.SetDict(kBraveAccountState, test_case.seed->Clone());
  }

  MigrateObsoleteProfilePrefs(&pref_service);

  EXPECT_EQ(pref_service.GetDict(kBraveAccountState), test_case.expected_state);
}

INSTANTIATE_TEST_SUITE_P(
    BraveAccountPrefsTests,
    BraveAccountPrefsMigrationTest,
    testing::Values(StampsKindOntoLegacyEmptyDict(),
                    NoOpOnDefaultDict(),
                    LeavesLoggedInWithWrappingKeyUntouched(),
                    LogsOutLoggedInWithoutWrappingKey()),
    [](const auto& info) { return info.param->test_name; });

}  // namespace brave_account::prefs
