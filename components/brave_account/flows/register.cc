/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_account/flows/register.h"

#include <array>
#include <cstdint>
#include <utility>

#include "base/check.h"
#include "base/check_deref.h"
#include "base/containers/span.h"
#include "base/functional/bind.h"
#include "base/strings/string_number_conversions.h"
#include "base/types/expected.h"
#include "brave/components/brave_account/flows/make_request.h"
#include "brave/components/brave_account/key_wrapping.h"
#include "brave/components/brave_account/mojom/register.mojom.h"
#include "brave/components/brave_account/state_internal.h"
#include "brave/components/endpoint_client/with_headers.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"

namespace brave_account {

using endpoint_client::SetBearerToken;
using endpoint_client::WithHeaders;
using internal::MakeClientError;
using internal::MakeRequest;
using internal::MakeServerError;

Register::Register(
    AccountStatePrefs& account_state_prefs,
    scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory,
    const os_crypt_async::Encryptor& encryptor)
    : FlowBase(account_state_prefs, std::move(url_loader_factory), encryptor) {}

Register::~Register() = default;

void Register::Step1(const std::string& email,
                     const std::string& blinded_message,
                     mojom::Authentication::RegisterStep1Callback callback) {
  CHECK(!email.empty());
  CHECK(!blinded_message.empty());

  auto request = MakeRequest<endpoints::PasswordInit::Request>();
  request.body.blinded_message = blinded_message;
  request.body.new_account_email = email;
  request.body.serialize_response = true;

  SendFlowOwnedRequest<endpoints::PasswordInit>(
      std::move(request),
      base::BindOnce(&Register::OnStep1, weak_factory_.GetWeakPtr(),
                     std::move(callback)));
}

void Register::Step2(const std::string& encrypted_verification_token,
                     const std::string& serialized_record,
                     const std::string& export_key,
                     mojom::Authentication::RegisterStep2Callback callback) {
  CHECK(!encrypted_verification_token.empty());
  CHECK(!serialized_record.empty());

  std::array<uint8_t, kExportKeySize> export_key_bytes;
  CHECK(base::HexStringToSpan(export_key, export_key_bytes));

  const std::string verification_token = Decrypt(encrypted_verification_token);
  if (verification_token.empty()) {
    return std::move(callback).Run(base::unexpected(MakeClientError<
                                                    mojom::RegisterError>(
        mojom::RegisterClientErrorCode::kVerificationTokenDecryptionFailed)));
  }

  const Key key_encryption_key = DeriveKeyFromExportKey(export_key_bytes);
  std::string encrypted_key_encryption_key = Encrypt(
      std::string(key_encryption_key.begin(), key_encryption_key.end()));
  if (encrypted_key_encryption_key.empty()) {
    return std::move(callback).Run(base::unexpected(MakeClientError<
                                                    mojom::RegisterError>(
        mojom::RegisterClientErrorCode::kKeyEncryptionKeyEncryptionFailed)));
  }

  auto request =
      MakeRequest<WithHeaders<endpoints::PasswordFinalize::Request>>();
  SetBearerToken(request, verification_token);
  request.body.serialized_record = serialized_record;

  SendFlowOwnedRequest<endpoints::PasswordFinalize>(
      std::move(request),
      base::BindOnce(&Register::OnStep2, weak_factory_.GetWeakPtr(),
                     std::move(callback), encrypted_verification_token,
                     std::move(encrypted_key_encryption_key)));
}

void Register::Step3(const std::string& code,
                     mojom::Authentication::RegisterStep3Callback callback) {
  CHECK(!code.empty());

  auto verification_token = GetDecryptedVerificationToken<mojom::RegisterError>(
      mojom::VerificationIntent::NewLoggedOutIntent(
          mojom::LoggedOutVerificationIntent::kRegistration));
  if (!verification_token.has_value()) {
    return std::move(callback).Run(
        base::unexpected(std::move(verification_token).error()));
  }

  const std::string key_encryption_key =
      Decrypt(account_state_prefs_->GetVerificationKeyEncryptionKey(
          mojom::VerificationIntent::NewLoggedOutIntent(
              mojom::LoggedOutVerificationIntent::kRegistration)));
  if (key_encryption_key.size() != kKeySize) {
    return std::move(callback).Run(base::unexpected(MakeClientError<
                                                    mojom::RegisterError>(
        mojom::RegisterClientErrorCode::kKeyEncryptionKeyDecryptionFailed)));
  }

  Key key_encryption_key_bytes;
  base::span(key_encryption_key_bytes)
      .copy_from(base::as_byte_span(key_encryption_key));

  auto request = MakeRequest<WithHeaders<endpoints::VerifyComplete::Request>>();
  SetBearerToken(request, *verification_token);
  request.body.code = code;

  SendFlowOwnedRequest<endpoints::VerifyComplete>(
      std::move(request),
      base::BindOnce(&Register::OnStep3, weak_factory_.GetWeakPtr(),
                     std::move(callback), key_encryption_key_bytes));
}

void Register::OnStep1(mojom::Authentication::RegisterStep1Callback callback,
                       endpoints::PasswordInit::Response response) {
  if (!response.body) {
    return std::move(callback).Run(
        base::unexpected(MakeServerError<mojom::RegisterError>(
            response.status_code.value_or(response.net_error),
            mojom::RegisterServerErrorCode::kInvalidResponse)));
  }

  const auto status_code = CHECK_DEREF(response.status_code);

  auto result =
      std::move(*response.body)
          // expected<SuccessBody, [ErrorBody       ]> ==>
          // expected<SuccessBody, [RegisterErrorPtr]>
          .transform_error([&](auto error_body) {
            return MakeServerError<mojom::RegisterError>(status_code,
                                                         std::move(error_body));
          })
          // expected<[SuccessBody           ], RegisterErrorPtr> ==>
          // expected<[RegisterStep1ResultPtr], RegisterErrorPtr>
          .and_then([&](auto success_body)
                        -> base::expected<mojom::RegisterStep1ResultPtr,
                                          mojom::RegisterErrorPtr> {
            if (!success_body.verification_token ||
                success_body.verification_token->empty() ||
                success_body.serialized_response.empty()) {
              return base::unexpected(MakeServerError<mojom::RegisterError>(
                  status_code,
                  mojom::RegisterServerErrorCode::kInvalidResponse));
            }

            std::string encrypted_verification_token =
                Encrypt(*success_body.verification_token);
            if (encrypted_verification_token.empty()) {
              return base::unexpected(MakeClientError<mojom::RegisterError>(
                  mojom::RegisterClientErrorCode::
                      kVerificationTokenEncryptionFailed));
            }

            return mojom::RegisterStep1Result::New(
                std::move(encrypted_verification_token),
                std::move(success_body.serialized_response));
          });

  std::move(callback).Run(std::move(result));
}

void Register::OnStep2(mojom::Authentication::RegisterStep2Callback callback,
                       const std::string& encrypted_verification_token,
                       const std::string& encrypted_key_encryption_key,
                       endpoints::PasswordFinalize::Response response) {
  if (!response.body) {
    return std::move(callback).Run(
        base::unexpected(MakeServerError<mojom::RegisterError>(
            response.status_code.value_or(response.net_error),
            mojom::RegisterServerErrorCode::kInvalidResponse)));
  }

  const auto status_code = CHECK_DEREF(response.status_code);

  auto result =
      std::move(*response.body)
          // expected<SuccessBody, [ErrorBody       ]> ==>
          // expected<SuccessBody, [RegisterErrorPtr]>
          .transform_error([&](auto error_body) {
            return MakeServerError<mojom::RegisterError>(status_code,
                                                         std::move(error_body));
          })
          // expected<[SuccessBody           ], RegisterErrorPtr> ==>
          // expected<[RegisterStep2ResultPtr], RegisterErrorPtr>
          .and_then([](auto success_body)
                        -> base::expected<mojom::RegisterStep2ResultPtr,
                                          mojom::RegisterErrorPtr> {
            return mojom::RegisterStep2Result::New();
          });

  // See `FlowBase`'s class comment on ordering.
  // LoggedOut ==> LoggedOutWithVerification (no state swap).
  const bool success = result.has_value();
  std::move(callback).Run(std::move(result));

  if (success) {
    account_state_prefs_->AddVerification(
        encrypted_verification_token,
        mojom::VerificationIntent::NewLoggedOutIntent(
            mojom::LoggedOutVerificationIntent::kRegistration),
        encrypted_key_encryption_key);
  }
}

void Register::OnStep3(mojom::Authentication::RegisterStep3Callback callback,
                       const Key& key_encryption_key,
                       endpoints::VerifyComplete::Response response) {
  if (!response.body) {
    return std::move(callback).Run(
        base::unexpected(MakeServerError<mojom::RegisterError>(
            response.status_code.value_or(response.net_error),
            mojom::RegisterServerErrorCode::kInvalidResponse)));
  }

  const auto status_code = CHECK_DEREF(response.status_code);

  std::string email;
  std::string authentication_token;
  std::string encrypted_authentication_token;

  auto result =
      std::move(*response.body)
          // expected<SuccessBody, [ErrorBody       ]> ==>
          // expected<SuccessBody, [RegisterErrorPtr]>
          .transform_error([&](auto error_body) {
            return MakeServerError<mojom::RegisterError>(status_code,
                                                         std::move(error_body));
          })
          // expected<[SuccessBody], RegisterErrorPtr> ==>
          // expected<[void       ], RegisterErrorPtr>
          .and_then([&](auto success_body)
                        -> base::expected<void, mojom::RegisterErrorPtr> {
            if (!success_body.auth_token.is_string() ||
                success_body.auth_token.GetString().empty() ||
                success_body.email.empty()) {
              return base::unexpected(MakeServerError<mojom::RegisterError>(
                  status_code,
                  mojom::RegisterServerErrorCode::kInvalidResponse));
            }

            if (encrypted_authentication_token =
                    Encrypt(success_body.auth_token.GetString());
                encrypted_authentication_token.empty()) {
              return base::unexpected(MakeClientError<mojom::RegisterError>(
                  mojom::RegisterClientErrorCode::
                      kAuthenticationTokenEncryptionFailed));
            }

            email = std::move(success_body.email);
            authentication_token =
                std::move(success_body.auth_token).TakeString();

            return base::ok();
          });

  if (!result.has_value()) {
    return std::move(callback).Run(base::unexpected(std::move(result).error()));
  }

  GetOrCreateWrappingKey<mojom::RegisterError>(
      authentication_token, key_encryption_key,
      base::BindOnce(&Register::OnWrappingKey, weak_factory_.GetWeakPtr(),
                     std::move(callback), std::move(email),
                     std::move(encrypted_authentication_token)));
}

void Register::OnWrappingKey(
    mojom::Authentication::RegisterStep3Callback callback,
    const std::string& email,
    const std::string& encrypted_authentication_token,
    base::expected<std::string, mojom::RegisterErrorPtr>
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
  std::move(callback).Run(mojom::RegisterStep3Result::New());

  CHECK(!email.empty());
  CHECK(!encrypted_authentication_token.empty());
  account_state_prefs_->SetLoggedIn(email, encrypted_authentication_token,
                                    *encrypted_wrapping_key);
}

}  // namespace brave_account
