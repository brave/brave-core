/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_account/flows/reset_password.h"

#include <array>
#include <cstdint>
#include <utility>

#include "base/check.h"
#include "base/check_deref.h"
#include "base/functional/bind.h"
#include "base/strings/string_number_conversions.h"
#include "base/types/expected.h"
#include "brave/components/brave_account/brave_account_utils.h"
#include "brave/components/brave_account/flows/make_request.h"
#include "brave/components/brave_account/key_wrapping.h"
#include "brave/components/brave_account/mojom/reset_password.mojom.h"
#include "brave/components/brave_account/state_internal.h"
#include "brave/components/endpoint_client/with_headers.h"
#include "crypto/random.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"

namespace brave_account {

using endpoint_client::SetBearerToken;
using endpoint_client::WithHeaders;
using internal::MakeClientError;
using internal::MakeRequest;
using internal::MakeServerError;

ResetPassword::ResetPassword(
    AccountStatePrefs& account_state_prefs,
    scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory,
    const os_crypt_async::Encryptor& encryptor)
    : FlowBase(account_state_prefs, std::move(url_loader_factory), encryptor) {}

ResetPassword::~ResetPassword() = default;

void ResetPassword::Step1(
    const std::string& email,
    mojom::Authentication::ResetPasswordStep1Callback callback) {
  CHECK(!email.empty());

  auto request = MakeRequest<endpoints::VerifyInit::Request>();
  request.body.email = email;
  request.body.intent = "reset_password";
  // Server side will determine locale based on the Accept-Language request
  // header (which is included automatically by upstream).
  request.body.locale = "";
  request.body.service = kServiceToString.at(mojom::Service::kAccounts);

  SendFlowOwnedRequest<endpoints::VerifyInit>(
      std::move(request),
      base::BindOnce(&ResetPassword::OnStep1, weak_factory_.GetWeakPtr(),
                     std::move(callback)));
}

void ResetPassword::Step2(
    const std::string& code,
    mojom::Authentication::ResetPasswordStep2Callback callback) {
  CHECK(!code.empty());

  auto verification_token =
      GetDecryptedVerificationToken<mojom::ResetPasswordError>(
          mojom::VerificationIntent::NewLoggedOutIntent(
              mojom::LoggedOutVerificationIntent::kResetPassword));
  if (!verification_token.has_value()) {
    return std::move(callback).Run(
        base::unexpected(std::move(verification_token).error()));
  }

  auto request = MakeRequest<WithHeaders<endpoints::VerifyComplete::Request>>();
  SetBearerToken(request, *verification_token);
  request.body.code = code;

  SendFlowOwnedRequest<endpoints::VerifyComplete>(
      std::move(request),
      base::BindOnce(&ResetPassword::OnStep2, weak_factory_.GetWeakPtr(),
                     std::move(callback)));
}

void ResetPassword::Step3(
    const std::string& blinded_message,
    mojom::Authentication::ResetPasswordStep3Callback callback) {
  CHECK(!blinded_message.empty());

  auto verification_token =
      GetDecryptedVerificationToken<mojom::ResetPasswordError>(
          mojom::VerificationIntent::NewLoggedOutIntent(
              mojom::LoggedOutVerificationIntent::kResetPassword));
  if (!verification_token.has_value()) {
    return std::move(callback).Run(
        base::unexpected(std::move(verification_token).error()));
  }

  auto request = MakeRequest<WithHeaders<endpoints::PasswordInit::Request>>();
  SetBearerToken(request, *verification_token);
  request.body.blinded_message = blinded_message;
  request.body.serialize_response = true;

  SendFlowOwnedRequest<endpoints::PasswordInit>(
      std::move(request),
      base::BindOnce(&ResetPassword::OnStep3, weak_factory_.GetWeakPtr(),
                     std::move(callback)));
}

void ResetPassword::Step4(
    const std::string& serialized_record,
    const std::string& email,
    const std::string& export_key,
    mojom::Authentication::ResetPasswordStep4Callback callback) {
  CHECK(!serialized_record.empty());
  CHECK(!email.empty());

  std::array<uint8_t, kExportKeySize> export_key_bytes;
  CHECK(base::HexStringToSpan(export_key, export_key_bytes));

  auto verification_token =
      GetDecryptedVerificationToken<mojom::ResetPasswordError>(
          mojom::VerificationIntent::NewLoggedOutIntent(
              mojom::LoggedOutVerificationIntent::kResetPassword));
  if (!verification_token.has_value()) {
    return std::move(callback).Run(
        base::unexpected(std::move(verification_token).error()));
  }

  auto request =
      MakeRequest<WithHeaders<endpoints::PasswordFinalize::Request>>();
  SetBearerToken(request, *verification_token);
  request.body.serialized_record = serialized_record;

  SendFlowOwnedRequest<endpoints::PasswordFinalize>(
      std::move(request),
      base::BindOnce(&ResetPassword::OnStep4, weak_factory_.GetWeakPtr(),
                     std::move(callback), email,
                     DeriveKeyFromExportKey(export_key_bytes)));
}

void ResetPassword::OnStep1(
    mojom::Authentication::ResetPasswordStep1Callback callback,
    endpoints::VerifyInit::Response response) {
  if (!response.body) {
    return std::move(callback).Run(
        base::unexpected(MakeServerError<mojom::ResetPasswordError>(
            response.status_code.value_or(response.net_error),
            mojom::ResetPasswordServerErrorCode::kInvalidResponse)));
  }

  const auto status_code = CHECK_DEREF(response.status_code);

  std::string encrypted_verification_token;

  auto result =
      std::move(*response.body)
          // expected<SuccessBody, [ErrorBody            ]> ==>
          // expected<SuccessBody, [ResetPasswordErrorPtr]>
          .transform_error([&](auto error_body) {
            return MakeServerError<mojom::ResetPasswordError>(
                status_code, std::move(error_body));
          })
          // expected<[SuccessBody                ], ResetPasswordErrorPtr> ==>
          // expected<[ResetPasswordStep1ResultPtr], ResetPasswordErrorPtr>
          .and_then([&](auto success_body)
                        -> base::expected<mojom::ResetPasswordStep1ResultPtr,
                                          mojom::ResetPasswordErrorPtr> {
            if (success_body.verification_token.empty()) {
              return base::unexpected(
                  MakeServerError<mojom::ResetPasswordError>(
                      status_code,
                      mojom::ResetPasswordServerErrorCode::kInvalidResponse));
            }

            if (encrypted_verification_token =
                    Encrypt(success_body.verification_token);
                encrypted_verification_token.empty()) {
              return base::unexpected(
                  MakeClientError<mojom::ResetPasswordError>(
                      mojom::ResetPasswordClientErrorCode::
                          kVerificationTokenEncryptionFailed));
            }

            return mojom::ResetPasswordStep1Result::New();
          });

  // See `FlowBase`'s class comment on ordering.
  // LoggedOut ==> LoggedOutWithVerification (no state swap).
  const bool success = result.has_value();
  std::move(callback).Run(std::move(result));

  if (success) {
    CHECK(!encrypted_verification_token.empty());
    account_state_prefs_->AddVerification(
        encrypted_verification_token,
        mojom::VerificationIntent::NewLoggedOutIntent(
            mojom::LoggedOutVerificationIntent::kResetPassword));
  }
}

void ResetPassword::OnStep2(
    mojom::Authentication::ResetPasswordStep2Callback callback,
    endpoints::VerifyComplete::Response response) {
  if (!response.body) {
    return std::move(callback).Run(
        base::unexpected(MakeServerError<mojom::ResetPasswordError>(
            response.status_code.value_or(response.net_error),
            mojom::ResetPasswordServerErrorCode::kInvalidResponse)));
  }

  const auto status_code = CHECK_DEREF(response.status_code);

  std::string email;

  auto result =
      std::move(*response.body)
          // expected<SuccessBody, [ErrorBody         ]> ==>
          // expected<SuccessBody, [ResetPasswordError]>
          .transform_error([&](auto error_body) {
            return MakeServerError<mojom::ResetPasswordError>(
                status_code, std::move(error_body));
          })
          // expected<[SuccessBody                ], ResetPasswordErrorPtr> ==>
          // expected<[ResetPasswordStep2ResultPtr], ResetPasswordErrorPtr>
          .and_then([&](auto success_body)
                        -> base::expected<mojom::ResetPasswordStep2ResultPtr,
                                          mojom::ResetPasswordErrorPtr> {
            if (success_body.email.empty()) {
              return base::unexpected(
                  MakeServerError<mojom::ResetPasswordError>(
                      status_code,
                      mojom::ResetPasswordServerErrorCode::kInvalidResponse));
            }

            email = std::move(success_body.email);

            return mojom::ResetPasswordStep2Result::New();
          });

  // See `FlowBase`'s class comment on ordering.
  // LoggedOutWithVerification ==> LoggedOutWithVerification (no state swap):
  // records the verified email.
  const bool success = result.has_value();
  std::move(callback).Run(std::move(result));

  if (success) {
    CHECK(!email.empty());
    account_state_prefs_->SetVerificationVerifiedEmail(email);
  }
}

void ResetPassword::OnStep3(
    mojom::Authentication::ResetPasswordStep3Callback callback,
    endpoints::PasswordInit::Response response) {
  if (!response.body) {
    return std::move(callback).Run(
        base::unexpected(MakeServerError<mojom::ResetPasswordError>(
            response.status_code.value_or(response.net_error),
            mojom::ResetPasswordServerErrorCode::kInvalidResponse)));
  }

  const auto status_code = CHECK_DEREF(response.status_code);

  auto result =
      std::move(*response.body)
          // expected<SuccessBody, [ErrorBody       ]> ==>
          // expected<SuccessBody, [ResetPasswordErrorPtr]>
          .transform_error([&](auto error_body) {
            return MakeServerError<mojom::ResetPasswordError>(
                status_code, std::move(error_body));
          })
          // expected<[SuccessBody                ], ResetPasswordErrorPtr> ==>
          // expected<[ResetPasswordStep3ResultPtr], ResetPasswordErrorPtr>
          .and_then([&](auto success_body)
                        -> base::expected<mojom::ResetPasswordStep3ResultPtr,
                                          mojom::ResetPasswordErrorPtr> {
            if (success_body.serialized_response.empty()) {
              return base::unexpected(
                  MakeServerError<mojom::ResetPasswordError>(
                      status_code,
                      mojom::ResetPasswordServerErrorCode::kInvalidResponse));
            }

            return mojom::ResetPasswordStep3Result::New(
                std::move(success_body.serialized_response));
          });

  std::move(callback).Run(std::move(result));
}

void ResetPassword::OnStep4(
    mojom::Authentication::ResetPasswordStep4Callback callback,
    const std::string& email,
    const Key& key_encryption_key,
    endpoints::PasswordFinalize::Response response) {
  if (!response.body) {
    return std::move(callback).Run(
        base::unexpected(MakeServerError<mojom::ResetPasswordError>(
            response.status_code.value_or(response.net_error),
            mojom::ResetPasswordServerErrorCode::kInvalidResponse)));
  }

  const auto status_code = CHECK_DEREF(response.status_code);

  std::string authentication_token;
  std::string encrypted_authentication_token;

  auto result =
      std::move(*response.body)
          // expected<SuccessBody, [ErrorBody            ]> ==>
          // expected<SuccessBody, [ResetPasswordErrorPtr]>
          .transform_error([&](auto error_body) {
            return MakeServerError<mojom::ResetPasswordError>(
                status_code, std::move(error_body));
          })
          // expected<[SuccessBody], ResetPasswordErrorPtr> ==>
          // expected<[void       ], ResetPasswordErrorPtr>
          .and_then([&](auto success_body)
                        -> base::expected<void, mojom::ResetPasswordErrorPtr> {
            if (!success_body.auth_token.is_string() ||
                success_body.auth_token.GetString().empty()) {
              return base::unexpected(
                  MakeServerError<mojom::ResetPasswordError>(
                      status_code,
                      mojom::ResetPasswordServerErrorCode::kInvalidResponse));
            }

            if (encrypted_authentication_token =
                    Encrypt(success_body.auth_token.GetString());
                encrypted_authentication_token.empty()) {
              return base::unexpected(
                  MakeClientError<mojom::ResetPasswordError>(
                      mojom::ResetPasswordClientErrorCode::
                          kAuthenticationTokenEncryptionFailed));
            }

            authentication_token =
                std::move(success_body.auth_token).TakeString();

            return base::ok();
          });

  if (!result.has_value()) {
    return std::move(callback).Run(base::unexpected(std::move(result).error()));
  }

  PostWrappingKey<mojom::ResetPasswordError>(
      authentication_token, key_encryption_key,
      crypto::RandBytesAsArray<kKeySize>(),
      base::BindOnce(&ResetPassword::OnWrappingKey, weak_factory_.GetWeakPtr(),
                     std::move(callback), email,
                     std::move(encrypted_authentication_token)));
}

void ResetPassword::OnWrappingKey(
    mojom::Authentication::ResetPasswordStep4Callback callback,
    const std::string& email,
    const std::string& encrypted_authentication_token,
    base::expected<std::string, mojom::ResetPasswordErrorPtr>
        encrypted_wrapping_key) {
  if (!encrypted_wrapping_key.has_value()) {
    std::move(callback).Run(
        base::unexpected(std::move(encrypted_wrapping_key).error()));

    // See `FlowBase`'s class comment on ordering.
    // LoggedOutWithVerification ==> LoggedOut (no state swap).
    account_state_prefs_->ClearVerification();
    return;
  }

  // See `FlowBase`'s class comment on ordering.
  // LoggedOutWithVerification ==> LoggedIn (state swap).
  std::move(callback).Run(mojom::ResetPasswordStep4Result::New());

  CHECK(!encrypted_authentication_token.empty());
  account_state_prefs_->SetLoggedIn(email, encrypted_authentication_token,
                                    *encrypted_wrapping_key);
}

}  // namespace brave_account
