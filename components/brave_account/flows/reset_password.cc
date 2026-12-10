/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_account/flows/reset_password.h"

#include <utility>

#include "base/check.h"
#include "base/functional/bind.h"
#include "base/types/expected.h"
#include "base/values.h"
#include "brave/components/brave_account/brave_account_utils.h"
#include "brave/components/brave_account/flows/make_error.h"
#include "brave/components/brave_account/flows/make_request.h"
#include "brave/components/brave_account/key_wrapping.h"
#include "brave/components/brave_account/mojom/reset_password.mojom.h"
#include "brave/components/endpoint_client/with_headers.h"
#include "crypto/random.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"

namespace brave_account {

using Error = mojom::ResetPasswordError;
using enum internal::ClientErrorCodeOf<Error>;

using endpoint_client::SetBearerToken;
using endpoint_client::WithHeaders;
using endpoints::PasswordFinalize;
using endpoints::PasswordInit;
using endpoints::VerifyComplete;
using endpoints::VerifyInit;
using internal::MakeClientError;
using internal::MakeRequest;

void ResetPassword::Step1(
    const std::string& email,
    mojom::Authentication::ResetPasswordStep1Callback callback) {
  CHECK(!email.empty());

  auto request = MakeRequest<VerifyInit::Request>();
  request.body.email = email;
  request.body.intent = "reset_password";
  // Server side will determine locale based on the Accept-Language request
  // header (which is included automatically by upstream).
  request.body.locale = "";
  request.body.service = kServiceToString.at(mojom::Service::kAccounts);

  SendFlowOwnedRequest<VerifyInit>(std::move(request), &ResetPassword::OnStep1,
                                   std::move(callback));
}

void ResetPassword::Step2(
    const std::string& code,
    mojom::Authentication::ResetPasswordStep2Callback callback) {
  CHECK(!code.empty());

  auto verification_token = GetDecryptedVerificationToken<Error>(
      mojom::VerificationIntent::NewLoggedOutIntent(
          mojom::LoggedOutVerificationIntent::kResetPassword));
  if (!verification_token.has_value()) {
    return std::move(callback).Run(
        base::unexpected(std::move(verification_token).error()));
  }

  auto request = MakeRequest<WithHeaders<VerifyComplete::Request>>();
  SetBearerToken(request, *verification_token);
  request.body.code = code;

  SendFlowOwnedRequest<VerifyComplete>(
      std::move(request), &ResetPassword::OnStep2, std::move(callback));
}

void ResetPassword::Step3(
    const std::string& blinded_message,
    mojom::Authentication::ResetPasswordStep3Callback callback) {
  CHECK(!blinded_message.empty());

  auto verification_token = GetDecryptedVerificationToken<Error>(
      mojom::VerificationIntent::NewLoggedOutIntent(
          mojom::LoggedOutVerificationIntent::kResetPassword));
  if (!verification_token.has_value()) {
    return std::move(callback).Run(
        base::unexpected(std::move(verification_token).error()));
  }

  auto request = MakeRequest<WithHeaders<PasswordInit::Request>>();
  SetBearerToken(request, *verification_token);
  request.body.blinded_message = blinded_message;
  request.body.serialize_response = true;

  SendFlowOwnedRequest<PasswordInit>(
      std::move(request), &ResetPassword::OnStep3, std::move(callback));
}

void ResetPassword::Step4(
    const std::string& serialized_record,
    const std::string& email,
    const std::string& export_key,
    mojom::Authentication::ResetPasswordStep4Callback callback) {
  CHECK(!serialized_record.empty());
  CHECK(!email.empty());

  auto verification_token = GetDecryptedVerificationToken<Error>(
      mojom::VerificationIntent::NewLoggedOutIntent(
          mojom::LoggedOutVerificationIntent::kResetPassword));
  if (!verification_token.has_value()) {
    return std::move(callback).Run(
        base::unexpected(std::move(verification_token).error()));
  }

  auto request = MakeRequest<WithHeaders<PasswordFinalize::Request>>();
  SetBearerToken(request, *verification_token);
  request.body.serialized_record = serialized_record;

  SendFlowOwnedRequest<PasswordFinalize>(
      std::move(request), &ResetPassword::OnStep4, std::move(callback), email,
      DeriveKeyEncryptionKey(export_key));
}

// static
bool ResetPassword::IsValidSuccessBody(const Step1SuccessBody& success_body) {
  return !success_body.verification_token.empty();
}

// static
bool ResetPassword::IsValidSuccessBody(const Step2SuccessBody& success_body) {
  return !success_body.email.empty();
}

// static
bool ResetPassword::IsValidSuccessBody(const Step3SuccessBody& success_body) {
  return !success_body.serialized_response.empty();
}

// static
bool ResetPassword::IsValidSuccessBody(const Step4SuccessBody& success_body) {
  const auto auth_token = success_body.auth_token.GetIfStr();
  return auth_token && !auth_token->empty();
}

void ResetPassword::OnStep1(
    mojom::Authentication::ResetPasswordStep1Callback callback,
    Step1SuccessBody success_body) {
  const std::string encrypted_verification_token =
      Encrypt(success_body.verification_token);
  if (encrypted_verification_token.empty()) {
    return std::move(callback).Run(
        MakeClientError<Error>(kVerificationTokenEncryptionFailed));
  }

  // See `FlowBase`'s class comment on ordering.
  // LoggedOut ==> LoggedOutWithVerification (no state swap).
  std::move(callback).Run(mojom::ResetPasswordStep1Result::New());
  account_state_prefs_->AddVerification(
      encrypted_verification_token,
      mojom::VerificationIntent::NewLoggedOutIntent(
          mojom::LoggedOutVerificationIntent::kResetPassword));
}

void ResetPassword::OnStep2(
    mojom::Authentication::ResetPasswordStep2Callback callback,
    Step2SuccessBody success_body) {
  // See `FlowBase`'s class comment on ordering.
  // LoggedOutWithVerification ==> LoggedOutWithVerification (no state swap):
  // records the verified email.
  std::move(callback).Run(mojom::ResetPasswordStep2Result::New());
  account_state_prefs_->SetVerificationVerifiedEmail(success_body.email);
}

void ResetPassword::OnStep3(
    mojom::Authentication::ResetPasswordStep3Callback callback,
    Step3SuccessBody success_body) {
  std::move(callback).Run(mojom::ResetPasswordStep3Result::New(
      std::move(success_body.serialized_response)));
}

void ResetPassword::OnStep4(
    mojom::Authentication::ResetPasswordStep4Callback callback,
    const std::string& email,
    const Key& key_encryption_key,
    Step4SuccessBody success_body) {
  std::string encrypted_authentication_token =
      Encrypt(success_body.auth_token.GetString());
  if (encrypted_authentication_token.empty()) {
    return std::move(callback).Run(
        MakeClientError<Error>(kAuthenticationTokenEncryptionFailed));
  }

  PostWrappingKey<Error>(
      success_body.auth_token.GetString(), key_encryption_key,
      crypto::RandBytesAsArray<kKeySize>(), &ResetPassword::OnWrappingKey,
      std::move(callback), email, std::move(encrypted_authentication_token));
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
    return account_state_prefs_->ClearVerification();
  }

  // See `FlowBase`'s class comment on ordering.
  // LoggedOutWithVerification ==> LoggedIn (state swap).
  std::move(callback).Run(mojom::ResetPasswordStep4Result::New());

  CHECK(!encrypted_authentication_token.empty());
  account_state_prefs_->SetLoggedIn(email, encrypted_authentication_token,
                                    *encrypted_wrapping_key);
}

}  // namespace brave_account
