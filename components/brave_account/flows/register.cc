/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

#include "brave/components/brave_account/flows/register.h"

#include <utility>

#include "base/check.h"
#include "base/check_deref.h"
#include "base/functional/bind.h"
#include "base/types/expected.h"
#include "base/types/expected_macros.h"
#include "brave/components/brave_account/flows/make_error.h"
#include "brave/components/brave_account/flows/make_request.h"
#include "brave/components/brave_account/mojom/register.mojom.h"
#include "brave/components/endpoint_client/with_headers.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"

namespace brave_account {

using Error = mojom::RegisterError;
using enum internal::ClientErrorCodeOf<Error>;
using internal::ServerErrorCodeOf<Error>::kInvalidResponse;

using endpoint_client::SetBearerToken;
using endpoint_client::WithHeaders;
using internal::MakeClientError;
using internal::MakeRequest;
using internal::MakeServerError;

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
      std::move(request), &Register::OnStep1, std::move(callback));
}

void Register::Step2(const std::string& encrypted_verification_token,
                     const std::string& serialized_record,
                     mojom::Authentication::RegisterStep2Callback callback) {
  CHECK(!encrypted_verification_token.empty());
  CHECK(!serialized_record.empty());

  const std::string verification_token = Decrypt(encrypted_verification_token);
  if (verification_token.empty()) {
    return std::move(callback).Run(
        MakeClientError<Error>(kVerificationTokenDecryptionFailed));
  }

  auto request =
      MakeRequest<WithHeaders<endpoints::PasswordFinalize::Request>>();
  SetBearerToken(request, verification_token);
  request.body.serialized_record = serialized_record;

  SendFlowOwnedRequest<endpoints::PasswordFinalize>(
      std::move(request), &Register::OnStep2, std::move(callback),
      encrypted_verification_token);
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

  auto request = MakeRequest<WithHeaders<endpoints::VerifyComplete::Request>>();
  SetBearerToken(request, *verification_token);
  request.body.code = code;

  SendFlowOwnedRequest<endpoints::VerifyComplete>(
      std::move(request), &Register::OnStep3, std::move(callback));
}

void Register::OnStep1(mojom::Authentication::RegisterStep1Callback callback,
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

  if (!success_body.verification_token ||
      success_body.verification_token->empty() ||
      success_body.serialized_response.empty()) {
    return std::move(callback).Run(
        MakeServerError<Error>(status_code, kInvalidResponse));
  }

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

void Register::OnStep2(mojom::Authentication::RegisterStep2Callback callback,
                       const std::string& encrypted_verification_token,
                       endpoints::PasswordFinalize::Response response) {
  if (!response.body) {
    return std::move(callback).Run(MakeServerError<Error>(
        response.status_code.value_or(response.net_error), kInvalidResponse));
  }

  const auto status_code = CHECK_DEREF(response.status_code);

  RETURN_IF_ERROR(std::move(*response.body), [&](const auto& error_body) {
    std::move(callback).Run(MakeServerError<Error>(status_code, error_body));
  });

  // See `FlowBase`'s class comment on ordering.
  // LoggedOut ==> LoggedOutWithVerification (no state swap).
  std::move(callback).Run(mojom::RegisterStep2Result::New());
  account_state_prefs_->AddVerification(
      encrypted_verification_token,
      mojom::VerificationIntent::NewLoggedOutIntent(
          mojom::LoggedOutVerificationIntent::kRegistration));
}

void Register::OnStep3(mojom::Authentication::RegisterStep3Callback callback,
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

  if (!success_body.auth_token.is_string() ||
      success_body.auth_token.GetString().empty() ||
      success_body.email.empty()) {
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
  std::move(callback).Run(mojom::RegisterStep3Result::New());
  account_state_prefs_->SetLoggedIn(success_body.email,
                                    encrypted_authentication_token);
}

}  // namespace brave_account
