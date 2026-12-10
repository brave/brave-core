/* Copyright (c) 2025 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#ifndef BRAVE_COMPONENTS_BRAVE_ACCOUNT_BRAVE_ACCOUNT_SERVICE_TEST_H_
#define BRAVE_COMPONENTS_BRAVE_ACCOUNT_BRAVE_ACCOUNT_SERVICE_TEST_H_

#include <array>
#include <cstdint>
#include <memory>
#include <numeric>
#include <string>

#include "base/base64.h"
#include "base/check_deref.h"
#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/functional/callback_helpers.h"
#include "base/json/json_writer.h"
#include "base/no_destructor.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/task_environment.h"
#include "base/test/test_future.h"
#include "base/values.h"
#include "brave/components/brave_account/brave_account_encryption.h"
#include "brave/components/brave_account/brave_account_service.h"
#include "brave/components/brave_account/features.h"
#include "brave/components/brave_account/key_wrapping.h"
#include "brave/components/brave_account/mojom/brave_account.mojom.h"
#include "brave/components/brave_account/prefs.h"
#include "brave/components/endpoint_client/test_support.h"
#include "components/os_crypt/async/browser/test_utils.h"
#include "components/prefs/testing_pref_service.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "net/http/http_status_code.h"
#include "services/network/public/cpp/url_loader_completion_status.h"
#include "services/network/public/cpp/weak_wrapper_shared_url_loader_factory.h"
#include "services/network/test/test_url_loader_factory.h"
#include "services/network/test/test_utils.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace brave_account {

inline constexpr char kAuthenticationToken[] = "authentication_token";
inline constexpr char kEmailAddress[] = "email@address.com";
inline constexpr char kLoginToken[] = "login_token";
inline constexpr char kVerificationToken[] = "verification_token";

inline const std::string& EncryptedAuthenticationToken() {
  static const base::NoDestructor<std::string> kEncryptedAuthenticationToken(
      base::Base64Encode(kAuthenticationToken));
  return *kEncryptedAuthenticationToken;
}

inline const std::string& EncryptedLoginToken() {
  static const base::NoDestructor<std::string> kEncryptedLoginToken(
      base::Base64Encode(kLoginToken));
  return *kEncryptedLoginToken;
}

inline const std::string& EncryptedVerificationToken() {
  static const base::NoDestructor<std::string> kEncryptedVerificationToken(
      base::Base64Encode(kVerificationToken));
  return *kEncryptedVerificationToken;
}

inline std::array<uint8_t, kExportKeySize> ExportKey() {
  std::array<uint8_t, kExportKeySize> export_key;
  std::iota(export_key.begin(), export_key.end(), 0);
  return export_key;
}

inline const std::string& EncryptedKeyEncryptionKey() {
  static const base::NoDestructor<std::string> kEncryptedKeyEncryptionKey([] {
    const Key key_encryption_key = DeriveKeyFromExportKey(ExportKey());
    return base::Base64Encode(key_encryption_key);
  }());
  return *kEncryptedKeyEncryptionKey;
}

inline Key WrappingKey() {
  Key wrapping_key;
  wrapping_key.fill(0x42);
  return wrapping_key;
}

inline const std::string& EncryptedWrappingKey() {
  static const base::NoDestructor<std::string> kEncryptedWrappingKey(
      base::Base64Encode(WrappingKey()));
  return *kEncryptedWrappingKey;
}

struct AuthenticationObserverTestCase;
struct CancelVerificationTestCase;
struct ChangePasswordStep1TestCase;
struct ChangePasswordStep2TestCase;
struct ChangePasswordStep3TestCase;
struct ChangePasswordStep4TestCase;
struct DeleteAccountTestCase;
struct GetServiceTokenTestCase;
struct LoginStep1TestCase;
struct LoginStep2TestCase;
struct LogOutTestCase;
struct RegisterStep1TestCase;
struct RegisterStep2TestCase;
struct RegisterStep3TestCase;
struct ResendVerificationEmailTestCase;
struct ResetPasswordStep1TestCase;
struct ResetPasswordStep2TestCase;
struct ResetPasswordStep3TestCase;
struct ResetPasswordStep4TestCase;
struct UpdateEmailTestCase;

template <typename TestCase>
class BraveAccountServiceTest : public testing::TestWithParam<const TestCase*> {
 public:
  static constexpr auto kNameGenerator = [](const auto& info) {
    return CHECK_DEREF(info.param).test_name;
  };

 protected:
  void SetUp() override {
    prefs::RegisterPrefs(pref_service_.registry());
    BraveAccountEncryption::SetOSCryptCallbacksForTesting(
        base::BindRepeating(&BraveAccountServiceTest::Encrypt,
                            base::Unretained(this)),
        base::BindRepeating(&BraveAccountServiceTest::Decrypt,
                            base::Unretained(this)));
    os_crypt_async_ = os_crypt_async::GetTestOSCryptAsyncForTesting(
        /*is_sync_for_unittests=*/true);
    brave_account_service_ = std::make_unique<BraveAccountService>(
        &pref_service_, test_url_loader_factory_.GetSafeWeakWrapper(),
        os_crypt_async_.get());
    brave_account_service_->BindInterface(
        authentication_.BindNewPipeAndPassReceiver());
  }

  void TearDown() override {
    BraveAccountEncryption::SetOSCryptCallbacksForTesting(base::NullCallback(),
                                                          base::NullCallback());
  }

  void RunTestCase() {
    const auto& test_case = CHECK_DEREF(this->GetParam());

    if constexpr (requires { typename TestCase::Endpoint; }) {
      if (test_case.endpoint_response) {
        endpoint_client::MockResponseFor<typename TestCase::Endpoint>(
            test_url_loader_factory_, *test_case.endpoint_response);
      }
    }

    if constexpr (requires {
                    TestCase::MockAdditionalResponses(test_case,
                                                      test_url_loader_factory_);
                  }) {
      TestCase::MockAdditionalResponses(test_case, test_url_loader_factory_);
    }

    if constexpr (std::is_same_v<TestCase, ChangePasswordStep1TestCase> ||
                  std::is_same_v<TestCase, ChangePasswordStep2TestCase> ||
                  std::is_same_v<TestCase, ChangePasswordStep3TestCase> ||
                  std::is_same_v<TestCase, ChangePasswordStep4TestCase> ||
                  std::is_same_v<TestCase, DeleteAccountTestCase> ||
                  std::is_same_v<TestCase, GetServiceTokenTestCase> ||
                  std::is_same_v<TestCase, LoginStep1TestCase> ||
                  std::is_same_v<TestCase, LoginStep2TestCase> ||
                  std::is_same_v<TestCase, RegisterStep1TestCase> ||
                  std::is_same_v<TestCase, RegisterStep2TestCase> ||
                  std::is_same_v<TestCase, RegisterStep3TestCase> ||
                  std::is_same_v<TestCase, ResendVerificationEmailTestCase> ||
                  std::is_same_v<TestCase, ResetPasswordStep1TestCase> ||
                  std::is_same_v<TestCase, ResetPasswordStep2TestCase> ||
                  std::is_same_v<TestCase, ResetPasswordStep3TestCase> ||
                  std::is_same_v<TestCase, ResetPasswordStep4TestCase>) {
      base::test::TestFuture<typename TestCase::MojoExpected> future;
      TestCase::Run(test_case, pref_service_, task_environment_,
                    authentication_, future.GetCallback());
      EXPECT_EQ(future.Take(), test_case.mojo_expected);
    } else if constexpr (std::is_same_v<TestCase, UpdateEmailTestCase>) {
      TestCase::Run(test_case, pref_service_, task_environment_,
                    CHECK_DEREF(brave_account_service_.get()));
    } else if constexpr (std::is_same_v<TestCase,
                                        AuthenticationObserverTestCase> ||
                         std::is_same_v<TestCase, CancelVerificationTestCase> ||
                         std::is_same_v<TestCase, LogOutTestCase>) {
      TestCase::Run(test_case, pref_service_, authentication_);
    } else {
      static_assert(false);
    }
  }

  bool Encrypt(const std::string& in, std::string* out) {
    *out = in;
    if constexpr (requires(TestCase test_case) { test_case.fail_encryption; }) {
      return !CHECK_DEREF(this->GetParam()).fail_encryption;
    }
    return true;
  }

  bool Decrypt(const std::string& in, std::string* out) {
    *out = in;
    if constexpr (requires(TestCase test_case) { test_case.fail_decryption; }) {
      return !CHECK_DEREF(this->GetParam()).fail_decryption;
    }
    return true;
  }

  base::test::TaskEnvironment task_environment_{
      base::test::TaskEnvironment::TimeSource::MOCK_TIME};
  base::test::ScopedFeatureList scoped_feature_list_{
      features::BraveAccountFeatureForTesting()};
  TestingPrefServiceSimple pref_service_;
  network::TestURLLoaderFactory test_url_loader_factory_;
  std::unique_ptr<os_crypt_async::OSCryptAsync> os_crypt_async_;
  std::unique_ptr<BraveAccountService> brave_account_service_;
  mojo::Remote<mojom::Authentication> authentication_;
};

}  // namespace brave_account

#endif  // BRAVE_COMPONENTS_BRAVE_ACCOUNT_BRAVE_ACCOUNT_SERVICE_TEST_H_
