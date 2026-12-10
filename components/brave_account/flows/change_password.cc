/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_account/flows/change_password.h"

#include <utility>

#include "base/check.h"
#include "base/functional/bind.h"
#include "base/types/expected.h"
#include "brave/components/brave_account/brave_account_utils.h"
#include "brave/components/brave_account/flows/make_error.h"
#include "brave/components/brave_account/flows/make_request.h"
#include "brave/components/brave_account/key_wrapping.h"
#include "brave/components/brave_account/mojom/change_password.mojom.h"
#include "brave/components/endpoint_client/with_headers.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"

namespace brave_account {

using Error = mojom::ChangePasswordError;
using enum internal::ClientErrorCodeOf<Error>;

using endpoint_client::SetBearerToken;
using endpoint_client::WithHeaders;
using endpoints::PasswordFinalize;
using endpoints::PasswordInit;
using endpoints::VerifyComplete;
using endpoints::VerifyInit;
using internal::MakeClientError;
using internal::MakeRequest;

void ChangePassword::Step1(
    const std::string& email,
    mojom::Authentication::ChangePasswordStep1Callback callback) {
  CHECK(!email.empty());

  auto authentication_token = GetDecryptedAuthenticationToken<Error>();
  if (!authentication_token.has_value()) {
    return std::move(callback).Run(
        base::unexpected(std::move(authentication_token).error()));
  }

  auto request = MakeRequest<WithHeaders<VerifyInit::Request>>();
  SetBearerToken(request, *authentication_token);
  request.body.email = email;
  request.body.intent = "change_password";
  // Server side will determine locale based on the Accept-Language request
  // header (which is included automatically by upstream).
  request.body.locale = "";
  request.body.service = kServiceToString.at(mojom::Service::kAccounts);

  SendFlowOwnedRequest<VerifyInit>(std::move(request), &ChangePassword::OnStep1,
                                   std::move(callback));
}

void ChangePassword::Step2(
    const std::string& code,
    mojom::Authentication::ChangePasswordStep2Callback callback) {
  CHECK(!code.empty());

  auto verification_token = GetDecryptedVerificationToken<Error>(
      mojom::VerificationIntent::NewLoggedInIntent(
          mojom::LoggedInVerificationIntent::kChangePassword));
  if (!verification_token.has_value()) {
    return std::move(callback).Run(
        base::unexpected(std::move(verification_token).error()));
  }

  auto request = MakeRequest<WithHeaders<VerifyComplete::Request>>();
  SetBearerToken(request, *verification_token);
  request.body.code = code;

  SendFlowOwnedRequest<VerifyComplete>(
      std::move(request), &ChangePassword::OnStep2, std::move(callback));
}

void ChangePassword::Step3(
    const std::string& blinded_message,
    mojom::Authentication::ChangePasswordStep3Callback callback) {
  CHECK(!blinded_message.empty());

  auto verification_token = GetDecryptedVerificationToken<Error>(
      mojom::VerificationIntent::NewLoggedInIntent(
          mojom::LoggedInVerificationIntent::kChangePassword));
  if (!verification_token.has_value()) {
    return std::move(callback).Run(
        base::unexpected(std::move(verification_token).error()));
  }

  auto request = MakeRequest<WithHeaders<PasswordInit::Request>>();
  SetBearerToken(request, *verification_token);
  request.body.blinded_message = blinded_message;
  request.body.serialize_response = true;

  SendFlowOwnedRequest<PasswordInit>(
      std::move(request), &ChangePassword::OnStep3, std::move(callback));
}

void ChangePassword::Step4(
    const std::string& serialized_record,
    const std::string& export_key,
    mojom::Authentication::ChangePasswordStep4Callback callback) {
  CHECK(!serialized_record.empty());

  auto verification_token = GetDecryptedVerificationToken<Error>(
      mojom::VerificationIntent::NewLoggedInIntent(
          mojom::LoggedInVerificationIntent::kChangePassword));
  if (!verification_token.has_value()) {
    return std::move(callback).Run(
        base::unexpected(std::move(verification_token).error()));
  }

  auto authentication_token = GetDecryptedAuthenticationToken<Error>();
  if (!authentication_token.has_value()) {
    return std::move(callback).Run(
        base::unexpected(std::move(authentication_token).error()));
  }

  const auto wrapping_key = DecryptKey(account_state_prefs_->GetWrappingKey());
  if (!wrapping_key) {
    return std::move(callback).Run(
        MakeClientError<Error>(kWrappingKeyDecryptionFailed));
  }

  auto request = MakeRequest<WithHeaders<PasswordFinalize::Request>>();
  SetBearerToken(request, *verification_token);
  request.body.serialized_record = serialized_record;

  SendFlowOwnedRequest<PasswordFinalize>(
      std::move(request), &ChangePassword::OnStep4, std::move(callback),
      std::move(*authentication_token), DeriveKeyEncryptionKey(export_key),
      *wrapping_key);
}

// static
bool ChangePassword::IsValidSuccessBody(const Step1SuccessBody& success_body) {
  return !success_body.verification_token.empty();
}

// static
bool ChangePassword::IsValidSuccessBody(const Step2SuccessBody& success_body) {
  return !success_body.email.empty();
}

// static
bool ChangePassword::IsValidSuccessBody(const Step3SuccessBody& success_body) {
  return !success_body.serialized_response.empty();
}

// static
bool ChangePassword::IsValidSuccessBody(const Step4SuccessBody&) {
  return true;
}

void ChangePassword::OnStep1(
    mojom::Authentication::ChangePasswordStep1Callback callback,
    Step1SuccessBody success_body) {
  const std::string encrypted_verification_token =
      Encrypt(success_body.verification_token);
  if (encrypted_verification_token.empty()) {
    return std::move(callback).Run(
        MakeClientError<Error>(kVerificationTokenEncryptionFailed));
  }

  // See `FlowBase`'s class comment on ordering.
  // LoggedIn ==> LoggedInWithVerification (no state swap): attaches a
  // verification slot to the existing logged-in state.
  std::move(callback).Run(mojom::ChangePasswordStep1Result::New());
  account_state_prefs_->AddVerification(
      encrypted_verification_token,
      mojom::VerificationIntent::NewLoggedInIntent(
          mojom::LoggedInVerificationIntent::kChangePassword));
}

void ChangePassword::OnStep2(
    mojom::Authentication::ChangePasswordStep2Callback callback,
    Step2SuccessBody success_body) {
  // See `FlowBase`'s class comment on ordering.
  // LoggedInWithVerification ==> LoggedInWithVerification (no state swap):
  // records the verified email.
  std::move(callback).Run(mojom::ChangePasswordStep2Result::New());
  account_state_prefs_->SetVerificationVerifiedEmail(success_body.email);
}

void ChangePassword::OnStep3(
    mojom::Authentication::ChangePasswordStep3Callback callback,
    Step3SuccessBody success_body) {
  std::move(callback).Run(mojom::ChangePasswordStep3Result::New(
      std::move(success_body.serialized_response)));
}

void ChangePassword::OnStep4(
    mojom::Authentication::ChangePasswordStep4Callback callback,
    const std::string& authentication_token,
    const Key& key_encryption_key,
    const Key& wrapping_key,
    Step4SuccessBody) {
  PostWrappingKey<Error>(authentication_token, key_encryption_key, wrapping_key,
                         &ChangePassword::OnWrappingKey, std::move(callback));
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
    return account_state_prefs_->ClearVerification();
  }

  // See `FlowBase`'s class comment on ordering.
  // LoggedInWithVerification ==> LoggedIn (no state swap): drops the
  // verification slot.
  std::move(callback).Run(mojom::ChangePasswordStep4Result::New());

  account_state_prefs_->SetWrappingKey(*encrypted_wrapping_key);
  account_state_prefs_->ClearVerification();
}

}  // namespace brave_account
