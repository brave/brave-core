/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_account/flows/register.h"

#include <utility>

#include "base/check.h"
#include "base/functional/bind.h"
#include "base/types/expected.h"
#include "base/values.h"
#include "brave/components/brave_account/flows/make_error.h"
#include "brave/components/brave_account/flows/make_request.h"
#include "brave/components/brave_account/key_wrapping.h"
#include "brave/components/brave_account/mojom/register.mojom.h"
#include "brave/components/endpoint_client/with_headers.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"

namespace brave_account {

using Error = mojom::RegisterError;
using enum internal::ClientErrorCodeOf<Error>;

using endpoint_client::SetBearerToken;
using endpoint_client::WithHeaders;
using endpoints::PasswordFinalize;
using endpoints::PasswordInit;
using endpoints::VerifyComplete;
using internal::MakeClientError;
using internal::MakeRequest;

void Register::Step1(const std::string& email,
                     const std::string& blinded_message,
                     mojom::Authentication::RegisterStep1Callback callback) {
  CHECK(!email.empty());
  CHECK(!blinded_message.empty());

  auto request = MakeRequest<PasswordInit::Request>();
  request.body.blinded_message = blinded_message;
  request.body.new_account_email = email;
  request.body.serialize_response = true;

  SendFlowOwnedRequest<PasswordInit>(std::move(request), &Register::OnStep1,
                                     std::move(callback));
}

void Register::Step2(const std::string& encrypted_verification_token,
                     const std::string& serialized_record,
                     const std::string& export_key,
                     mojom::Authentication::RegisterStep2Callback callback) {
  CHECK(!encrypted_verification_token.empty());
  CHECK(!serialized_record.empty());

  const std::string verification_token = Decrypt(encrypted_verification_token);
  if (verification_token.empty()) {
    return std::move(callback).Run(
        MakeClientError<Error>(kVerificationTokenDecryptionFailed));
  }

  std::string encrypted_key_encryption_key =
      EncryptKey(DeriveKeyEncryptionKey(export_key));
  if (encrypted_key_encryption_key.empty()) {
    return std::move(callback).Run(
        MakeClientError<Error>(kKeyEncryptionKeyEncryptionFailed));
  }

  auto request = MakeRequest<WithHeaders<PasswordFinalize::Request>>();
  SetBearerToken(request, verification_token);
  request.body.serialized_record = serialized_record;

  SendFlowOwnedRequest<PasswordFinalize>(
      std::move(request), &Register::OnStep2, std::move(callback),
      encrypted_verification_token, std::move(encrypted_key_encryption_key));
}

void Register::Step3(const std::string& code,
                     mojom::Authentication::RegisterStep3Callback callback) {
  CHECK(!code.empty());

  auto verification_token = GetDecryptedVerificationToken<Error>(
      mojom::VerificationIntent::NewLoggedOutIntent(
          mojom::LoggedOutVerificationIntent::kRegistration));
  if (!verification_token.has_value()) {
    return std::move(callback).Run(
        base::unexpected(std::move(verification_token).error()));
  }

  const auto key_encryption_key =
      DecryptKey(account_state_prefs_->GetVerificationKeyEncryptionKey(
          mojom::VerificationIntent::NewLoggedOutIntent(
              mojom::LoggedOutVerificationIntent::kRegistration)));
  if (!key_encryption_key) {
    return std::move(callback).Run(
        MakeClientError<Error>(kKeyEncryptionKeyDecryptionFailed));
  }

  auto request = MakeRequest<WithHeaders<VerifyComplete::Request>>();
  SetBearerToken(request, *verification_token);
  request.body.code = code;

  SendFlowOwnedRequest<VerifyComplete>(std::move(request), &Register::OnStep3,
                                       std::move(callback),
                                       *key_encryption_key);
}

// static
bool Register::IsValidSuccessBody(const Step1SuccessBody& success_body) {
  return success_body.verification_token &&
         !success_body.verification_token->empty() &&
         !success_body.serialized_response.empty();
}

void Register::OnStep1(mojom::Authentication::RegisterStep1Callback callback,
                       Step1SuccessBody success_body) {
  std::string encrypted_verification_token =
      Encrypt(*success_body.verification_token);
  if (encrypted_verification_token.empty()) {
    return std::move(callback).Run(
        MakeClientError<Error>(kVerificationTokenEncryptionFailed));
  }

  std::move(callback).Run(mojom::RegisterStep1Result::New(
      std::move(encrypted_verification_token),
      std::move(success_body.serialized_response)));
}

// static
bool Register::IsValidSuccessBody(const Step2SuccessBody&) {
  return true;
}

void Register::OnStep2(mojom::Authentication::RegisterStep2Callback callback,
                       const std::string& encrypted_verification_token,
                       const std::string& encrypted_key_encryption_key,
                       Step2SuccessBody) {
  // See `FlowBase`'s class comment on ordering.
  // LoggedOut ==> LoggedOutWithVerification (no state swap).
  std::move(callback).Run(mojom::RegisterStep2Result::New());
  account_state_prefs_->AddVerification(
      encrypted_verification_token,
      mojom::VerificationIntent::NewLoggedOutIntent(
          mojom::LoggedOutVerificationIntent::kRegistration),
      encrypted_key_encryption_key);
}

// static
bool Register::IsValidSuccessBody(const Step3SuccessBody& success_body) {
  return !success_body.auth_token.GetIfStr().value_or("").empty() &&
         !success_body.email.empty();
}

void Register::OnStep3(mojom::Authentication::RegisterStep3Callback callback,
                       const Key& key_encryption_key,
                       Step3SuccessBody success_body) {
  std::string encrypted_authentication_token =
      Encrypt(success_body.auth_token.GetString());
  if (encrypted_authentication_token.empty()) {
    return std::move(callback).Run(
        MakeClientError<Error>(kAuthenticationTokenEncryptionFailed));
  }

  GetOrCreateWrappingKey(success_body.auth_token.GetString(),
                         key_encryption_key, &Register::OnWrappingKey,
                         std::move(callback), std::move(success_body.email),
                         std::move(encrypted_authentication_token));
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
    return account_state_prefs_->ClearVerification();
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
