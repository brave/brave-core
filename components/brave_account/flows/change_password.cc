/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_account/flows/change_password.h"

#include <array>
#include <cstdint>
#include <utility>

#include "base/check.h"
#include "base/check_deref.h"
#include "base/containers/span.h"
#include "base/functional/bind.h"
#include "base/strings/string_number_conversions.h"
#include "base/types/expected.h"
#include "brave/components/brave_account/brave_account_utils.h"
#include "brave/components/brave_account/flows/make_request.h"
#include "brave/components/brave_account/key_wrapping.h"
#include "brave/components/brave_account/mojom/change_password.mojom.h"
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

ChangePassword::ChangePassword(
    AccountStatePrefs& account_state_prefs,
    scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory,
    const os_crypt_async::Encryptor& encryptor)
    : FlowBase(account_state_prefs, std::move(url_loader_factory), encryptor) {}

ChangePassword::~ChangePassword() = default;

void ChangePassword::Step1(
    const std::string& email,
    mojom::Authentication::ChangePasswordStep1Callback callback) {
  CHECK(!email.empty());

  auto authentication_token =
      GetDecryptedAuthenticationToken<mojom::ChangePasswordError>();
  if (!authentication_token.has_value()) {
    return std::move(callback).Run(
        base::unexpected(std::move(authentication_token).error()));
  }

  auto request = MakeRequest<WithHeaders<endpoints::VerifyInit::Request>>();
  SetBearerToken(request, *authentication_token);
  request.body.email = email;
  request.body.intent = "change_password";
  // Server side will determine locale based on the Accept-Language request
  // header (which is included automatically by upstream).
  request.body.locale = "";
  request.body.service = kServiceToString.at(mojom::Service::kAccounts);

  SendFlowOwnedRequest<endpoints::VerifyInit>(
      std::move(request),
      base::BindOnce(&ChangePassword::OnStep1, weak_factory_.GetWeakPtr(),
                     std::move(callback)));
}

void ChangePassword::Step2(
    const std::string& code,
    mojom::Authentication::ChangePasswordStep2Callback callback) {
  CHECK(!code.empty());

  auto verification_token =
      GetDecryptedVerificationToken<mojom::ChangePasswordError>(
          mojom::VerificationIntent::NewLoggedInIntent(
              mojom::LoggedInVerificationIntent::kChangePassword));
  if (!verification_token.has_value()) {
    return std::move(callback).Run(
        base::unexpected(std::move(verification_token).error()));
  }

  auto request = MakeRequest<WithHeaders<endpoints::VerifyComplete::Request>>();
  SetBearerToken(request, *verification_token);
  request.body.code = code;

  SendFlowOwnedRequest<endpoints::VerifyComplete>(
      std::move(request),
      base::BindOnce(&ChangePassword::OnStep2, weak_factory_.GetWeakPtr(),
                     std::move(callback)));
}

void ChangePassword::Step3(
    const std::string& blinded_message,
    mojom::Authentication::ChangePasswordStep3Callback callback) {
  CHECK(!blinded_message.empty());

  auto verification_token =
      GetDecryptedVerificationToken<mojom::ChangePasswordError>(
          mojom::VerificationIntent::NewLoggedInIntent(
              mojom::LoggedInVerificationIntent::kChangePassword));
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
      base::BindOnce(&ChangePassword::OnStep3, weak_factory_.GetWeakPtr(),
                     std::move(callback)));
}

void ChangePassword::Step4(
    const std::string& serialized_record,
    const std::string& export_key,
    mojom::Authentication::ChangePasswordStep4Callback callback) {
  CHECK(!serialized_record.empty());

  std::array<uint8_t, kExportKeySize> export_key_bytes;
  CHECK(base::HexStringToSpan(export_key, export_key_bytes));

  auto verification_token =
      GetDecryptedVerificationToken<mojom::ChangePasswordError>(
          mojom::VerificationIntent::NewLoggedInIntent(
              mojom::LoggedInVerificationIntent::kChangePassword));
  if (!verification_token.has_value()) {
    return std::move(callback).Run(
        base::unexpected(std::move(verification_token).error()));
  }

  auto authentication_token =
      GetDecryptedAuthenticationToken<mojom::ChangePasswordError>();
  if (!authentication_token.has_value()) {
    return std::move(callback).Run(
        base::unexpected(std::move(authentication_token).error()));
  }

  Key wrapping_key = crypto::RandBytesAsArray<kKeySize>();
  if (const auto encrypted_wrapping_key =
          account_state_prefs_->GetWrappingKey();
      !encrypted_wrapping_key.empty()) {
    const std::string decrypted_wrapping_key = Decrypt(encrypted_wrapping_key);
    if (decrypted_wrapping_key.size() != kKeySize) {
      return std::move(callback).Run(
          base::unexpected(MakeClientError<mojom::ChangePasswordError>(
              mojom::ChangePasswordClientErrorCode::
                  kWrappingKeyDecryptionFailed)));
    }

    base::span(wrapping_key)
        .copy_from(base::as_byte_span(decrypted_wrapping_key));
  }

  auto request =
      MakeRequest<WithHeaders<endpoints::PasswordFinalize::Request>>();
  SetBearerToken(request, *verification_token);
  request.body.serialized_record = serialized_record;

  SendFlowOwnedRequest<endpoints::PasswordFinalize>(
      std::move(request),
      base::BindOnce(&ChangePassword::OnStep4, weak_factory_.GetWeakPtr(),
                     std::move(callback), std::move(*authentication_token),
                     DeriveKeyFromExportKey(export_key_bytes), wrapping_key));
}

void ChangePassword::OnStep1(
    mojom::Authentication::ChangePasswordStep1Callback callback,
    endpoints::VerifyInit::Response response) {
  if (!response.body) {
    return std::move(callback).Run(
        base::unexpected(MakeServerError<mojom::ChangePasswordError>(
            response.status_code.value_or(response.net_error),
            mojom::ChangePasswordServerErrorCode::kInvalidResponse)));
  }

  const auto status_code = CHECK_DEREF(response.status_code);

  std::string encrypted_verification_token;

  auto result =
      std::move(*response.body)
          // expected<SuccessBody, [ErrorBody             ]> ==>
          // expected<SuccessBody, [ChangePasswordErrorPtr]>
          .transform_error([&](auto error_body) {
            return MakeServerError<mojom::ChangePasswordError>(
                status_code, std::move(error_body));
          })
          // expected<[SuccessBody                 ],
          //           ChangePasswordErrorPtr> ==>
          // expected<[ChangePasswordStep1ResultPtr],
          //           ChangePasswordErrorPtr>
          .and_then([&](auto success_body)
                        -> base::expected<mojom::ChangePasswordStep1ResultPtr,
                                          mojom::ChangePasswordErrorPtr> {
            if (success_body.verification_token.empty()) {
              return base::unexpected(
                  MakeServerError<mojom::ChangePasswordError>(
                      status_code,
                      mojom::ChangePasswordServerErrorCode::kInvalidResponse));
            }

            if (encrypted_verification_token =
                    Encrypt(success_body.verification_token);
                encrypted_verification_token.empty()) {
              return base::unexpected(
                  MakeClientError<mojom::ChangePasswordError>(
                      mojom::ChangePasswordClientErrorCode::
                          kVerificationTokenEncryptionFailed));
            }

            return mojom::ChangePasswordStep1Result::New();
          });

  // See `FlowBase`'s class comment on ordering.
  // LoggedIn ==> LoggedInWithVerification (no state swap): attaches a
  // verification slot to the existing logged-in state.
  const bool success = result.has_value();
  std::move(callback).Run(std::move(result));

  if (success) {
    CHECK(!encrypted_verification_token.empty());
    account_state_prefs_->AddVerification(
        encrypted_verification_token,
        mojom::VerificationIntent::NewLoggedInIntent(
            mojom::LoggedInVerificationIntent::kChangePassword));
  }
}

void ChangePassword::OnStep2(
    mojom::Authentication::ChangePasswordStep2Callback callback,
    endpoints::VerifyComplete::Response response) {
  if (!response.body) {
    return std::move(callback).Run(
        base::unexpected(MakeServerError<mojom::ChangePasswordError>(
            response.status_code.value_or(response.net_error),
            mojom::ChangePasswordServerErrorCode::kInvalidResponse)));
  }

  const auto status_code = CHECK_DEREF(response.status_code);

  std::string email;

  auto result =
      std::move(*response.body)
          // expected<SuccessBody, [ErrorBody             ]> ==>
          // expected<SuccessBody, [ChangePasswordError   ]>
          .transform_error([&](auto error_body) {
            return MakeServerError<mojom::ChangePasswordError>(
                status_code, std::move(error_body));
          })
          // expected<[SuccessBody                 ],
          //           ChangePasswordErrorPtr> ==>
          // expected<[ChangePasswordStep2ResultPtr],
          //           ChangePasswordErrorPtr>
          .and_then([&](auto success_body)
                        -> base::expected<mojom::ChangePasswordStep2ResultPtr,
                                          mojom::ChangePasswordErrorPtr> {
            if (success_body.email.empty()) {
              return base::unexpected(
                  MakeServerError<mojom::ChangePasswordError>(
                      status_code,
                      mojom::ChangePasswordServerErrorCode::kInvalidResponse));
            }

            email = std::move(success_body.email);

            return mojom::ChangePasswordStep2Result::New();
          });

  // See `FlowBase`'s class comment on ordering.
  // LoggedInWithVerification ==> LoggedInWithVerification (no state swap):
  // records the verified email.
  const bool success = result.has_value();
  std::move(callback).Run(std::move(result));

  if (success) {
    CHECK(!email.empty());
    account_state_prefs_->SetVerificationVerifiedEmail(email);
  }
}

void ChangePassword::OnStep3(
    mojom::Authentication::ChangePasswordStep3Callback callback,
    endpoints::PasswordInit::Response response) {
  if (!response.body) {
    return std::move(callback).Run(
        base::unexpected(MakeServerError<mojom::ChangePasswordError>(
            response.status_code.value_or(response.net_error),
            mojom::ChangePasswordServerErrorCode::kInvalidResponse)));
  }

  const auto status_code = CHECK_DEREF(response.status_code);

  auto result =
      std::move(*response.body)
          // expected<SuccessBody, [ErrorBody             ]> ==>
          // expected<SuccessBody, [ChangePasswordErrorPtr]>
          .transform_error([&](auto error_body) {
            return MakeServerError<mojom::ChangePasswordError>(
                status_code, std::move(error_body));
          })
          // expected<[SuccessBody                 ],
          //           ChangePasswordErrorPtr> ==>
          // expected<[ChangePasswordStep3ResultPtr],
          //           ChangePasswordErrorPtr>
          .and_then([&](auto success_body)
                        -> base::expected<mojom::ChangePasswordStep3ResultPtr,
                                          mojom::ChangePasswordErrorPtr> {
            if (success_body.serialized_response.empty()) {
              return base::unexpected(
                  MakeServerError<mojom::ChangePasswordError>(
                      status_code,
                      mojom::ChangePasswordServerErrorCode::kInvalidResponse));
            }

            return mojom::ChangePasswordStep3Result::New(
                std::move(success_body.serialized_response));
          });

  std::move(callback).Run(std::move(result));
}

void ChangePassword::OnStep4(
    mojom::Authentication::ChangePasswordStep4Callback callback,
    const std::string& authentication_token,
    const Key& key_encryption_key,
    const Key& wrapping_key,
    endpoints::PasswordFinalize::Response response) {
  if (!response.body) {
    return std::move(callback).Run(
        base::unexpected(MakeServerError<mojom::ChangePasswordError>(
            response.status_code.value_or(response.net_error),
            mojom::ChangePasswordServerErrorCode::kInvalidResponse)));
  }

  const auto status_code = CHECK_DEREF(response.status_code);

  if (!response.body->has_value()) {
    return std::move(callback).Run(
        base::unexpected(MakeServerError<mojom::ChangePasswordError>(
            status_code, std::move(response.body->error()))));
  }

  PostWrappingKey<mojom::ChangePasswordError>(
      authentication_token, key_encryption_key, wrapping_key,
      base::BindOnce(&ChangePassword::OnWrappingKey, weak_factory_.GetWeakPtr(),
                     std::move(callback)));
}

void ChangePassword::OnWrappingKey(
    mojom::Authentication::ChangePasswordStep4Callback callback,
    base::expected<std::string, mojom::ChangePasswordErrorPtr>
        encrypted_wrapping_key) {
  if (!encrypted_wrapping_key.has_value()) {
    std::move(callback).Run(
        base::unexpected(std::move(encrypted_wrapping_key).error()));

    // See `FlowBase`'s class comment on ordering.
    // LoggedInWithVerification ==> LoggedIn (no state swap): drops the
    // verification slot.
    account_state_prefs_->ClearVerification();
    return;
  }

  // See `FlowBase`'s class comment on ordering.
  // LoggedInWithVerification ==> LoggedIn (no state swap): drops the
  // verification slot.
  std::move(callback).Run(mojom::ChangePasswordStep4Result::New());

  account_state_prefs_->SetWrappingKey(*encrypted_wrapping_key);
  account_state_prefs_->ClearVerification();
}

}  // namespace brave_account
