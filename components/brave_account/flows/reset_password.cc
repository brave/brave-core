/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_account/flows/reset_password.h"

#include <utility>

#include "base/check.h"
#include "base/check_deref.h"
#include "base/functional/bind.h"
#include "base/types/expected.h"
#include "base/types/expected_macros.h"
#include "brave/components/brave_account/brave_account_utils.h"
#include "brave/components/brave_account/flows/make_error.h"
#include "brave/components/brave_account/flows/make_request.h"
#include "brave/components/brave_account/mojom/reset_password.mojom.h"
#include "brave/components/endpoint_client/with_headers.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"

namespace brave_account {

using Error = mojom::ResetPasswordError;
using enum internal::ClientErrorCodeOf<Error>;
using internal::ServerErrorCodeOf<Error>::kInvalidResponse;

using endpoint_client::SetBearerToken;
using endpoint_client::WithHeaders;
using internal::MakeClientError;
using internal::MakeRequest;
using internal::MakeServerError;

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
      std::move(request), &ResetPassword::OnStep1, std::move(callback));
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

  auto request = MakeRequest<WithHeaders<endpoints::VerifyComplete::Request>>();
  SetBearerToken(request, *verification_token);
  request.body.code = code;

  SendFlowOwnedRequest<endpoints::VerifyComplete>(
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

  auto request = MakeRequest<WithHeaders<endpoints::PasswordInit::Request>>();
  SetBearerToken(request, *verification_token);
  request.body.blinded_message = blinded_message;
  request.body.serialize_response = true;

  SendFlowOwnedRequest<endpoints::PasswordInit>(
      std::move(request), &ResetPassword::OnStep3, std::move(callback));
}

void ResetPassword::Step4(
    const std::string& serialized_record,
    const std::string& email,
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

  auto request =
      MakeRequest<WithHeaders<endpoints::PasswordFinalize::Request>>();
  SetBearerToken(request, *verification_token);
  request.body.serialized_record = serialized_record;

  SendFlowOwnedRequest<endpoints::PasswordFinalize>(
      std::move(request), &ResetPassword::OnStep4, std::move(callback), email);
}

void ResetPassword::OnStep1(
    mojom::Authentication::ResetPasswordStep1Callback callback,
    endpoints::VerifyInit::Response response) {
  if (!response.body) {
    return std::move(callback).Run(MakeServerError<Error>(
        response.status_code.value_or(response.net_error), kInvalidResponse));
  }

  const auto status_code = CHECK_DEREF(response.status_code);

  ASSIGN_OR_RETURN(auto success_body, std::move(*response.body),
                   [&](const auto& error_body) {
                     std::move(callback).Run(
                         MakeServerError<Error>(status_code, error_body));
                   });

  if (success_body.verification_token.empty()) {
    return std::move(callback).Run(
        MakeServerError<Error>(status_code, kInvalidResponse));
  }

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
    endpoints::VerifyComplete::Response response) {
  if (!response.body) {
    return std::move(callback).Run(MakeServerError<Error>(
        response.status_code.value_or(response.net_error), kInvalidResponse));
  }

  const auto status_code = CHECK_DEREF(response.status_code);

  ASSIGN_OR_RETURN(auto success_body, std::move(*response.body),
                   [&](const auto& error_body) {
                     std::move(callback).Run(
                         MakeServerError<Error>(status_code, error_body));
                   });

  if (success_body.email.empty()) {
    return std::move(callback).Run(
        MakeServerError<Error>(status_code, kInvalidResponse));
  }

  // See `FlowBase`'s class comment on ordering.
  // LoggedOutWithVerification ==> LoggedOutWithVerification (no state swap):
  // records the verified email.
  std::move(callback).Run(mojom::ResetPasswordStep2Result::New());
  account_state_prefs_->SetVerificationVerifiedEmail(success_body.email);
}

void ResetPassword::OnStep3(
    mojom::Authentication::ResetPasswordStep3Callback callback,
    endpoints::PasswordInit::Response response) {
  if (!response.body) {
    return std::move(callback).Run(MakeServerError<Error>(
        response.status_code.value_or(response.net_error), kInvalidResponse));
  }

  const auto status_code = CHECK_DEREF(response.status_code);

  ASSIGN_OR_RETURN(auto success_body, std::move(*response.body),
                   [&](const auto& error_body) {
                     std::move(callback).Run(
                         MakeServerError<Error>(status_code, error_body));
                   });

  if (success_body.serialized_response.empty()) {
    return std::move(callback).Run(
        MakeServerError<Error>(status_code, kInvalidResponse));
  }

  std::move(callback).Run(mojom::ResetPasswordStep3Result::New(
      std::move(success_body.serialized_response)));
}

void ResetPassword::OnStep4(
    mojom::Authentication::ResetPasswordStep4Callback callback,
    const std::string& email,
    endpoints::PasswordFinalize::Response response) {
  if (!response.body) {
    return std::move(callback).Run(MakeServerError<Error>(
        response.status_code.value_or(response.net_error), kInvalidResponse));
  }

  const auto status_code = CHECK_DEREF(response.status_code);

  ASSIGN_OR_RETURN(auto success_body, std::move(*response.body),
                   [&](const auto& error_body) {
                     std::move(callback).Run(
                         MakeServerError<Error>(status_code, error_body));
                   });

  if (!success_body.auth_token.is_string() ||
      success_body.auth_token.GetString().empty()) {
    return std::move(callback).Run(
        MakeServerError<Error>(status_code, kInvalidResponse));
  }

  const std::string encrypted_authentication_token =
      Encrypt(success_body.auth_token.GetString());
  if (encrypted_authentication_token.empty()) {
    return std::move(callback).Run(
        MakeClientError<Error>(kAuthenticationTokenEncryptionFailed));
  }

  // See `FlowBase`'s class comment on ordering.
  // LoggedOutWithVerification ==> LoggedIn (state swap).
  std::move(callback).Run(mojom::ResetPasswordStep4Result::New());
  account_state_prefs_->SetLoggedIn(email, encrypted_authentication_token);
}

}  // namespace brave_account
